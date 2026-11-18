#include "TopBar.h"
#include <thread>
#include <sys/resource.h>
#include <execinfo.h>   // backtrace (crash trail)
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>   // getrusage (audioperf hook)
#if defined (__GNUC__)
 #include <cxxabi.h>
#endif
#include "Arrange.h"
#include "ChannelRack.h"
#include "Panels.h"
#include "ChordPad.h"
#include "QuickFX.h"
#include "Dialogs.h"
#include "ShortcutSheet.h"
#include "PianoRoll.h"
#include "ViewPanels.h"
#include "Tools.h"
#include "Routing.h"
#include "RenderQueue.h"
#include "ActionList.h"
#include "Inspector.h"
#include "MacKeys.h"
#include "Clipboard.h"
#include "ImportProject.h"
#include "RenderDialog.h"
#include "AraPanel.h"
#include "QuickActions.h"
#include "Comping.h"
#include "AudioToMidi.h"
#include "JobProgress.h"
#include "PluginLab.h"
#include "AI.h"
#include "AIGen.h"
#include "Stream.h"
#include "Bridge.h"

bool maxPerfFlag (const char* key, bool def) { return Settings::get().getBoolValue (key, def); }
#include "AudioEditor.h"
#include "AutoFxDialog.h"
#include "SmartInspector.h"
#include "StartupWindow.h"
#include "Splash.h"
#include "UndoHistory.h"
#include "SettingsWindow.h"
#include "MatchReference.h"
#include "PerformanceView.h"
#include "TrackManager.h"
#include "BigClock.h"
#include "UnusedAudio.h"
#include "AudioDevicePanel.h"
#include "BatchFades.h"
#include "AudioQuantize.h"
#include "AiLook.h"
#include "MaxAI.h"
#include "MaxAIListen.h"

//==============================================================================
namespace Cmd
{
    enum
    {
        newProject = 1, openProject, save, saveAs, saveNewVersion, saveTemplate, newFromTemplate, render, about, settings,
        playStop, record, goStart, toggleLoop, toggleClick, tapTempo,
        showMixer, showBrowser, showRack, showArrange, quickFx,
        addTrack, addAudioTrack, addMidiTrack, deleteTracks, prevTrack, nextTrack, muteTrack, soloTrack,
        split, deleteItems, muteItem, duplicate, itemProps, tempoMatch, externalEdit,
        undo, redo, zoomFit, zoomIn, zoomOut, toggleSnap, gridHalf, grid1_4, grid1_8, grid1_16, grid1_32, gridBar,
        toggleTheme, addMarker, selectAll, backupNow, toggleAutoScroll, monoMaster,
        showPiano, toggleInspector, toggleLibrary, toggleQuickHelp, toggleToolbar, toggleSmart, showEditors, toggleAutomation, toggleTempoTrack, showRouting, nextTake, prevTake, explodeTakes, takeVol, takePan, takePitch, takeReset, toggleMonoStereo, loopToMarquee, actionList, toggleSmartTool, nextTransient, prevTransient, toggleChordTrack, detectChords, clipGainUp, clipGainDown, clipGainReset, slipLeft, slipRight, clipPitchUp, clipPitchDown, clipOctaveUp, clipOctaveDown, clipPitchReset, automateLastTouched, trackColour, closePluginWindows, copy, paste, importFromProject, editInMelodyne, removeMelodyne, nextGridLine, prevGridLine, quickActions, openSlot1, openSlot2, openSlot3, openSlot4, openSlot5, openSlot6, openSlot7, openSlot8, openSlot9, openSlot10,
        cut, rippleCycle, toggleArranger, grid1_64, grid1_128, glue, cycleToSelection, waveZoomIn, waveZoomOut, prevClip, nextClip, toggleMaster, undoHistory, zoomVIn, zoomVOut, addStretchMarker, toggleFlex, exportMidi, saveTrackTemplate, findTrack, bounceInPlace, collectMedia, goEnd, rewindBar, forwardBar, prevMarker, nextMarker, cutSection, insertSilence, zoomSelection, unsoloAll, unmuteAll, selectFollowing, toggleGlobal,
        shortcutSheet, chordPads, scrollInPlay, autoFx,
        extendLeft, extendRight, extendUp, extendDown,       // (290) Shift + arrows: the selection grows / shrinks (Finder)
        performanceWin,                                      // (302) Window > Performance
        trackManager,                                        // (302) Track > Track Manager
        bigClock,                                            // (302) Window > Big Clock
        batchFades,                                          // (303) Item > Batch Fades
        audioQuantize,                                       // (308) Item > Audio Quantize
        copyTime, pasteTime, duplicateTime,                  // (309) Edit > Copy / Paste / Duplicate Time (every track)
        mixerWindow,                                         // (309) Window > Mixer in Its Own Window
        mouseActions,                                        // (307) Options > Mouse Actions
        clipTrackUp, clipTrackDown,                          // (user 2026-11-13) Ctrl+Opt+Cmd + Up / Down: clips to the track above / below
        unlinkMelodyne,                                      // (user 2026-11-13) Item > Unlink Melodyne Copy
        maxAI,                                               // (user 2026-11-18) Window > Max AI (Cmd+Shift+K)
        lastCmd
    };
}

//==============================================================================
// Crash report: if the app ever crashes, the place in the code (stack trace) and the last thing done are
// written to crash-<time>.txt in the app-data folder, and to "Crash reports" on the Max Studio drive
namespace CrashTrail
{
    inline char last[512] = {};
    inline void note (const String& s) { s.copyToUTF8 (last, sizeof (last) - 1); }

    // (2026-11-14, review H1) async-signal-safe: everything is prepared at start-up (paths, header); the handler only uses
    // open / write / backtrace (preloaded) - no String, no heap, no JUCE file calls (a crash inside malloc used to hang
    // the app in the handler). Afterwards the signal goes back to the system, so macOS writes its own report (all threads).
    inline char dirA[1024] = {}, dirB[1024] = {}, header[256] = {};
    inline int headerLen = 0;

    inline void put (int fd, const char* s) { if (fd >= 0 && s != nullptr) { auto n = std::strlen (s); if (n > 0) { auto r = ::write (fd, s, n); (void) r; } } }
    inline void putNumber (char* out, long v)
    {
        char tmp[24]; int n = 0;
        if (v <= 0) tmp[n++] = '0';
        while (v > 0 && n < 23) { tmp[n++] = (char) ('0' + v % 10); v /= 10; }
        for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
        out[n] = 0;
    }
    inline void writeTo (const char* dir, long when, int sig, void** frames, int numFrames)
    {
        if (dir[0] == 0) return;
        char path[1200]; char num[24];
        std::strcpy (path, dir); std::strcat (path, "/crash-"); putNumber (num, when); std::strcat (path, num); std::strcat (path, ".txt");
        const int fd = ::open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) return;
        put (fd, header); put (fd, " crashed, signal "); putNumber (num, sig); put (fd, num);
        put (fd, " (seconds since 1970: "); putNumber (num, when); put (fd, num); put (fd, ")\nLast action: "); put (fd, last); put (fd, "\n\n");
        backtrace_symbols_fd (frames, numFrames, fd);
        ::close (fd);
    }

    inline void handler (int sig)
    {
        void* frames[96];
        const int n = backtrace (frames, 96);
        const long when = (long) ::time (nullptr);
        writeTo (dirA, when, sig, frames, n);
        writeTo (dirB, when, sig, frames, n);
        // SA_RESETHAND put the default action back: returning re-runs the faulting instruction (or abort() re-raises),
        // and the system ends the app with its own crash report
    }

    // the main app only (not the plug-in scanner or the Plugin Lab helper)
    inline void install()
    {
        String ("Max Studio " + String (JUCE_APPLICATION_VERSION_STRING)).copyToUTF8 (header, sizeof (header) - 1);
        Settings::appDataDir().getFullPathName().copyToUTF8 (dirA, sizeof (dirA) - 1);
        File drive ("/Volumes/T9/Max Studio");
        if (drive.isDirectory()) { auto d = drive.getChildFile ("Crash reports"); d.createDirectory(); d.getFullPathName().copyToUTF8 (dirB, sizeof (dirB) - 1); }
        { void* f[4]; backtrace (f, 4); }           // loads backtrace's library now, not inside a crash
        struct sigaction sa {};
        sa.sa_handler = handler;
        sigemptyset (&sa.sa_mask);
        sa.sa_flags = SA_RESETHAND;
        for (int s : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP })
            sigaction (s, &sa, nullptr);
    }
}

//==============================================================================
// Stem Splitter: which stems (as in Logic: Vocals, Drums, Bass, Other; and Instrumental = the mix without the
// vocals) and the quality. Remembered. Shows how much has to be downloaded once.
class StemSplitDialog : public Component
{
public:
    // wanted[k]: drums, bass, other, vocals (the model's order); instrumental; best quality
    std::function<void (std::array<bool, 4>, bool, bool)> onSplit;

    StemSplitDialog()
    {
        auto wanted = Settings::get().getValue ("stems.wanted", "1111");
        for (int i = 0; i < 4; ++i)
        {
            auto* t = toggles[i];
            addAndMakeVisible (*t);
            t->setToggleState (wanted[uiToModel[i]] != '0', dontSendNotification);
            t->onClick = [this] { update(); };
        }
        addAndMakeVisible (instrumental);
        instrumental.setToggleState (Settings::get().getBoolValue ("stems.instrumental", false), dontSendNotification);
        instrumental.onClick = [this] { update(); };
        addAndMakeVisible (quality);
        quality.addItem ("Fast - one model for all stems", 1);
        quality.addItem (String (juce::CharPointer_UTF8 ("Best - a fine-tuned model per stem (about 4\xc3\x97 the time)")), 2);
        quality.setSelectedId (Settings::get().getBoolValue ("stems.best", false) ? 2 : 1, dontSendNotification);
        quality.onChange = [this] { update(); };
        addAndMakeVisible (split); addAndMakeVisible (cancel);
        cancel.onClick = [this] { close(); };
        split.onClick = [this]
        {
            auto w = modelWanted();
            String s; for (bool b : w) s << (b ? "1" : "0");
            Settings::get().setValue ("stems.wanted", s);
            Settings::get().setValue ("stems.instrumental", instrumental.getToggleState());
            Settings::get().setValue ("stems.best", quality.getSelectedId() == 2);
            auto cb = onSplit; auto instr = instrumental.getToggleState(); auto best = quality.getSelectedId() == 2;
            close();
            if (cb) cb (w, instr, best);
        };
        setSize (460, 300);
        update();
    }

    std::array<bool, 4> modelWanted() const
    {
        std::array<bool, 4> w { false, false, false, false };
        for (int i = 0; i < 4; ++i) w[(size_t) uiToModel[i]] = toggles[i]->getToggleState();
        return w;
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
        g.drawText ("Separate the selected clip into", 24, 16, 400, 20, Justification::centredLeft);
        g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText ("Quality", 24, 150, 100, 20, Justification::centredLeft);
        g.drawMultiLineText (note, 24, 222, getWidth() - 48);
    }

    void resized() override
    {
        for (int i = 0; i < 4; ++i) toggles[i]->setBounds (24 + (i % 2) * 200, 46 + (i / 2) * 30, 190, 26);
        instrumental.setBounds (24, 108, 400, 26);
        quality.setBounds (24, 172, getWidth() - 48, 26);
        cancel.setBounds (getWidth() - 224, getHeight() - 44, 96, 28);
        split.setBounds (getWidth() - 120, getHeight() - 44, 96, 28);
    }

private:
    // the order on screen (Vocals first, as in Logic) -> the model's order
    static constexpr int uiToModel[4] = { 3, 0, 1, 2 };
    ToggleButton vocals { "Vocals" }, drums { "Drums" }, bass { "Bass" }, other { "Other (the rest)" };
    ToggleButton* toggles[4] = { &vocals, &drums, &bass, &other };
    ToggleButton instrumental { "Instrumental (everything but the vocals)" };
    ComboBox quality;
    UI::FlatButton split { "Split" }, cancel { "Cancel" };
    String note;

    void update()
    {
        auto w = modelWanted();
        const bool any = std::any_of (w.begin(), w.end(), [] (bool b) { return b; }) || instrumental.getToggleState();
        split.setEnabled (any);
        bool need[4] = { w[0], w[1], w[2], w[3] || instrumental.getToggleState() };
        int64 mb = 0;
        for (auto* f : NeuralModels::stemFiles (quality.getSelectedId() == 2, need))
            if (! NeuralModels::have (*f)) mb += f->bytes;
        note = String ("Runs on this computer (no internet needed after the download).");
        if (mb > 0) note << "\nDownloads once from GitHub: " << String ((double) mb / 1.0e6, 0) << " MB, into "
                         << NeuralModels::dir().getFullPathName();
        repaint();
    }

    void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }
};

class MainComponent : public Component,
                      public ApplicationCommandTarget,
                      public MenuBarModel,
                      public DragAndDropContainer,
                      private ChangeListener,
                      private Timer
{
public:
    MainComponent (Project& p) : project (p), top (p), arrange (p), rack (p), mixer (p), browser (p), piano (p), smart (p),
                                 sideStrip (p, ChannelStrip::Style::mixer), masterStrip (p, ChannelStrip::Style::master)
    {
        StartupLog::stage ("  window parts made (control bar, arrange, mixer, browser, piano roll)");
        NeuralModels::neuralEngineWanted() = Prefs::flag ("perf.neuralEngine");
       #if MAXSTUDIO_GPU
        if (Prefs::flag ("perf.gpu"))   // the whole window drawn by the GPU (OpenGL)
        {
            gpu = std::make_unique<OpenGLContext>();
            gpu->setComponentPaintingEnabled (true);
            gpu->setContinuousRepainting (false);
            gpu->attachTo (*this);
        }
       #endif
        // Quick Instrument (Quick FX's second tab): a new instrument track named after the instrument
        QuickFXPalette::newInstrumentTrack = [this] (const String& name) -> te::Track* { return addTrack (true, name, false); };
        // a clip let go on a global lane (Arrange.h GlobalDrop)
        GlobalDrop::dropped = [this] (int lane, te::Clip& c, double at) { globalDrop (lane, c, at); };
        // an Auto FX clip's right-click: another FX in its place
        ClipMenuExtras::add = [this] (PopupMenu& m, te::Clip& c)
        {
            auto* f = c.getTrack() != nullptr ? c.getTrack()->getParentFolderTrack() : nullptr;
            if (f == nullptr || ! f->state.hasProperty ("maxAutoFx") || ! c.state.hasProperty ("maxAfxPhrase")) return;
            te::Clip::Ptr cp (&c);
            m.addItem (String (CharPointer_UTF8 ("Auto FX: another FX here")), [this, cp] { if (cp->getTrack() != nullptr) autoFxAnotherHere (*cp); });
        };
        MediaBrowser::makeInstrumentTrack = QuickFXPalette::newInstrumentTrack;
        // the track menu's actions and keys
        TrackHeader::trackAction = [this] (const String& a, te::Track& t)
        {
            // (user 2026-11-13) plug-in chain / routing: copy from this track, paste onto the selection (or this one)
            if (a.startsWith ("copyFx") || a.startsWith ("pasteFx") || a == "copyRouting" || a == "pasteRouting")
            {
                auto& e = project.getEdit();
                Array<te::Track*> targets;
                if (project.getSelection().isSelected (&t)) for (auto s : project.getSelection().getItemsOfType<te::Track>()) targets.add (s);
                if (targets.isEmpty()) targets.add (&t);
                if (a == "copyFx") { const int n = ChainClipboard::copyPlugins (e, &t); setStatus ("Copied " + String (n) + " plug-in(s) from " + t.getName()); return; }
                if (a.startsWith ("pasteFx")) { const int n = ChainClipboard::pastePlugins (e, targets, a == "pasteFxReplace"); setStatus ("Pasted " + String (n) + " plug-in(s) onto " + String (targets.size()) + " track(s)"); return; }
                if (a == "copyRouting") { if (auto at = dynamic_cast<te::AudioTrack*> (&t)) ChainClipboard::copyRouting (*at); setStatus ("Copied the routing of " + t.getName()); return; }
                Array<te::AudioTrack*> ats; for (auto* x : targets) if (auto at = dynamic_cast<te::AudioTrack*> (x)) ats.add (at);
                const int n = ChainClipboard::pasteRouting (e, ats); setStatus ("Pasted the routing onto " + String (n) + " track(s)"); return;
            }
            project.selectTrack (&t);
            if (a == "freeze") { toggleFreeze(); return; }
            const int id = a == "newBelow" ? (int) Cmd::addTrack : a == "bounce" ? (int) Cmd::bounceInPlace
                         : a == "automation" ? (int) Cmd::toggleAutomation : a == "template" ? (int) Cmd::saveTrackTemplate : 0;
            if (id != 0) commands.invokeDirectly (id, true);
        };
        TrackHeader::shortcutOf = [this] (const String& a) -> String
        {
            const int id = a == "newBelow" ? (int) Cmd::addTrack : a == "bounce" ? (int) Cmd::bounceInPlace : a == "automation" ? (int) Cmd::toggleAutomation
                         : a == "template" ? (int) Cmd::saveTrackTemplate : a == "delete" ? (int) Cmd::deleteTracks : 0;
            if (id == 0 || commands.getKeyMappings() == nullptr) return {};
            auto keys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (id);
            return keys.isEmpty() ? String() : ShortcutSheet::pretty (keys[0]);
        };
        addChildComponent (jobsOverlay);
        project.beginWait = [this] (const String& what, const String& step)
        {
            holdJob = Jobs::start (what, step);
            jobsOverlay.setBounds (getLocalBounds());
            jobsOverlay.refreshNow();
        };
        project.endWait = [this] { Jobs::finish (holdJob); holdJob = 0; };
        addAndMakeVisible (top);
        sideStrip.inspectorStrip = true;
        addAndMakeVisible (sideStrip);
        addAndMakeVisible (regionInspector);
        regionInspector.onLayoutChanged = [this] { resized(); };
        addChildComponent (smartInspector);
        smartInspector.onAction = [this] (const String& a, te::Clip* c, Component* origin) { smartAction (a, c, origin); };
        smartInspector.onHeightChanged = [this] { resized(); };
        addAndMakeVisible (masterStrip);
        addAndMakeVisible (arrange);
        addChildComponent (rack);
        addChildComponent (browser);
        addChildComponent (piano);
        addChildComponent (smart);
        piano.onClose = [this] { if (pianoVisible) togglePiano(); };
        addChildComponent (audioEd);
        audioEd.onClose = [this] { closeAudioEditor(); };
        audioEd.onMelodyne = [this] (te::WaveAudioClip& c) { closeAudioEditor(); project.getSelection().selectOnly (&c); editInMelodyne(); };
        audioEd.getGrid = [this] { return arrange.view.gridBeats; };
        addChildComponent (mixer);

        top.onQuickFx = [this] { showQuickFx(); };
        top.onMaxAI = [this] { toggleMaxAI(); };
        top.onQuickActions = [this] { showQuickActions(); };
        top.onView = [this] (int v)
        {
            const int map[] = { Cmd::toggleLibrary, Cmd::toggleInspector, Cmd::toggleQuickHelp, Cmd::toggleToolbar,
                                Cmd::toggleSmart, Cmd::showMixer, Cmd::showEditors };
            commands.invokeDirectly (map[v], true);
            syncViewButtons();
        };
        top.lcd.onKeyClicked = [this] { showKeyMenu(); };
        top.lcd.getGrid = [this] { return arrange.view.gridBeats; };
        ClipView::itemMenu = [this] { return legacyMenu (4); };
        top.onToggleCycle = [this] { toggleCycle(); };
        ChannelStrip::onStream = [] { StreamWindow::show(); };
        ChannelStrip::isStreaming = [] { return StreamNet::Server::get().isRunning(); };
        ChannelStrip::onBigAnalyzer = [] { HQSpectrumWindow::show(); };
        MasterDash::get().isPlaying = [this] { return project.getEditPtr() != nullptr && project.getEdit().getTransport().isPlaying(); };
        ActionList::onNewCustomAction = [this]
        {
            DialogWindow::LaunchOptions o;
            o.dialogTitle = "New custom action";
            o.dialogBackgroundColour = P().bg2;
            o.useNativeTitleBar = true;
            o.resizable = true;
            o.content.setOwned (new MacroEditor (commands, -1, [this] { commands.registerAllCommandsForTarget (this); }));
            o.launchAsync();
        };
        top.onToggleLowLatency = [this]
        {
            auto& e = project.getEdit();
            auto on = ! TrackHelpers::lowLatencyOn (e);
            const double limits[] = { 1.0, 3.0, 5.0, 10.0, 20.0 };
            auto n = TrackHelpers::setLowLatency (e, on, limits[jlimit (0, 4, Settings::get().getIntValue ("lowLatencyMs", 1))]);
            setStatus (on ? (n > 0 ? "Low Latency: " + String (n) + " plugin(s) that delay the sound are bypassed" : String ("Low Latency on (no plugin delays the sound now)"))
                          : "Low Latency off: " + String (n) + " plugin(s) back");
        };
        arrange.onTrackFromDrop = [this] (te::AudioTrack& t)
        {
            if (! Settings::get().getBoolValue ("ai.nameOnDrop", true)) return;
            auto msg = AI::nameTracks (project.getEdit(), { &t }, false);
            setStatus (msg);
            arrange.repaint();
        };
        top.lcd.setGrid = [this] (double b) { arrange.view.gridBeats = b; arrange.repaint(); setStatus ("Grid " + LCDDisplay::gridName (b)); };
        arrange.onAddTrack = [this] (Component* c) { showAddTrack (c); };
        arrange.onStatus = [this] (const String& m) { setStatus (m); };
        arrange.chordLane.onDetect = [this] { detectChords(); };
        arrange.chordLane.onStatus = [this] (const String& m) { setStatus (m); };
        arrange.onOpenClip = [this] (te::Clip& c) { openClip (c); };
        arrange.onClipProperties = [this] (te::Clip& c) { showClipProps (c); };
        arrange.onAddClipFx = [this] (te::Clip& c) { showClipFxSearch (c); };
        arrange.onCompTakes = [this] (te::Clip& c) { showCompEditor (&c); };
        arrange.onMatchReference = [this] (te::Clip& c) { project.getSelection().selectOnly (&c); matchToReference(); };
        browser.onClose = [this] { toggleBrowser(); };
        browser.onDockChanged = [this] { resized(); };
        auto slotHandler = [this] (te::Track* t, int slot, Component* c) { showSlotSearch (t, slot, c); };
        sideStrip.onEmptySlotClicked = slotHandler;
        masterStrip.onEmptySlotClicked = slotHandler;
        mixer.onEmptySlot = slotHandler;

        project.selectionChanged.addChangeListener (this);
        project.addChangeListener (this);
        ThemeManager::get().addChangeListener (this);
        project.onDevicesChanged = [this] (const String& dev)
        {
            statusDevice = dev; repaint();
            if (faderPort != nullptr && ! faderPort->isConnected() && FaderPortDriver::enabledSetting()) faderPort->reconnect();   // plugged in later
            if (kk != nullptr && ! kk->hasPort() && KompleteKontrolDriver::enabledSetting()) kk->reconnect();
        };
        project.onProjectInUse = [this] (const String& who)
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "This project is open somewhere else",
                "\"" + project.getTitle() + "\" is also open in " + who + ".\n\nSaving here and there writes over each other's work. "
                "Close it there first, or use File > Save As here to keep a separate copy.");
        };
        project.onEditAboutToChange = [this]
        {
            lastTouched.detach();
            regionInspector.releaseEdit();
            arrange.detach();
            mixer.releaseEdit();
            rack.releaseEdit();
            sideStrip.setTrack (nullptr, false);
            sideFolder.reset();
            if (kk != nullptr) kk->releaseEdit();
            masterStrip.setTrack (nullptr, false);
            piano.setClip (nullptr);
            audioEd.setClip (nullptr);          // (it kept the old project's clip alive: crash on New Project)
            closeAllDialogs();                  // clip properties, comp editor... (they hold clips too)
            ClipProperties::ExternalEditWatcher::stopAll();
            araPanel.release();
            smart.releaseEdit();
            smartInspector.releaseEdit();
            UndoHistoryWindow::close();
            // (2026-11-14, review C1) the AUTO FX preview and its jobs held the old project's tracks (Track::Ptr): released
            // after that project was gone = crash on New Project / Open
            autoFxStopListening (false);
            autoFxMutedFolder = nullptr;
            autoFxJobs.clear();
        };

        buildExtras();
        commands.registerAllCommandsForTarget (this);
        // every command goes to the project window, whichever window has the keyboard: without this, Space / Cmd+S /
        // Cmd+Z sent from a plugin's window found no target and did nothing
        commands.setFirstCommandTarget (this);
        commands.getKeyMappings()->resetToDefaultMappings();
        if (auto xml = Settings::get().getXmlValue ("keyMappings"))
            commands.getKeyMappings()->restoreFromXml (*xml);
        commands.getKeyMappings()->addChangeListener (this);
        addKeyListener (commands.getKeyMappings());
        // (307) place-only shortcuts: asked before the app-wide map (listeners added later are asked first)
        ContextKeys::load();
        contextKeys.commands = &commands;
        ContextKeys::contextOf = [] (Component* c) -> int
        {
            for (auto* p = c; p != nullptr; p = p->getParentComponent())
            {
                if (dynamic_cast<PianoRoll*> (p) != nullptr)   return ContextKeys::piano;
                if (dynamic_cast<AudioEditor*> (p) != nullptr) return ContextKeys::audio;
                if (dynamic_cast<MixerView*> (p) != nullptr)   return ContextKeys::mixer;
            }
            return ContextKeys::arrange;
        };
        addKeyListener (&contextKeys);
        // keys pressed inside a plugin's own window never reach us: catch Esc and
        // Alt + top-row number there too (macOS)
        maxInstallKeyMonitor ([this] (const MacKeyEvent& k)
        {
            // Space = play / stop from every window (plugin windows whose own view holds the keyboard
            // are not even seen as "active" by JUCE), except while typing into a text field
            if (k.keyCode == 49 && ! k.alt && ! k.cmd && ! k.ctrl && ! k.shift)
            {
                auto* f = Component::getCurrentlyFocusedComponent();
                bool typing = dynamic_cast<TextEditor*> (f) != nullptr;
                auto* active = TopLevelWindow::getActiveTopLevelWindow();
                bool mainActive = active != nullptr && active == getTopLevelComponent();
                if (! k.repeat)
                    spaceLog ("key event: active window " + (active == nullptr ? String ("none") : active->getName().quoted())
                              + (mainActive ? " (main)" : "") + (typing ? ", typing" : ""));
                if (! typing && mainActive && k.repeat) return true;    // holding Space down: no play / stop stutter
                if (! typing && ! mainActive && ! araPanel.isParentOf (f) && f != &araPanel)
                {
                    if (! k.repeat) spacePressed (k.time);        // (holding Space: one play / stop, not a stutter)
                    return true;
                }
            }
            // Cmd+S / Shift+Cmd+S from a plugin window saves the project (as in Logic)
            if (k.keyCode == 1 && k.cmd && ! k.alt && ! k.ctrl)
            {
                auto* active = TopLevelWindow::getActiveTopLevelWindow();
                if ((active == nullptr || active != getTopLevelComponent())
                     && dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) == nullptr)
                {
                    commands.invokeDirectly (k.shift ? Cmd::saveAs : Cmd::save, true);
                    return true;
                }
            }
            // Cmd+Z / Shift+Cmd+Z from a plugin window: the project's undo (plugin knob moves included)
            if (k.keyCode == 6 && k.cmd && ! k.alt && ! k.ctrl)
            {
                auto* active = TopLevelWindow::getActiveTopLevelWindow();
                if (active == nullptr || active != getTopLevelComponent())
                    if (dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) == nullptr)
                    {
                        commands.invokeDirectly (k.shift ? Cmd::redo : Cmd::undo, true);
                        return true;
                    }
            }
            // (2026-11-13 crash: F7 pressed for Melodyne's tool opened our Piano Roll) Melodyne docked at the bottom, the
            // mouse over it or the keyboard in it: F1..F12 are Melodyne's (its tools), not our shortcuts
            if (araVisible && macIsFunctionKey (k.keyCode) && ! k.cmd)
            {
                auto* f = Component::getCurrentlyFocusedComponent();
                if (araPanel.isMouseOver (true) || f == &araPanel || araPanel.isParentOf (f))
                {
                    maxSendKeyToPluginViewUnderMouse (k.nsEvent);
                    return true;                      // never our F-key command while working in Melodyne
                }
            }
            if (dynamic_cast<PluginWindow*> (TopLevelWindow::getActiveTopLevelWindow()) == nullptr)
            {
                // Melodyne docked at the bottom has the keyboard: Space still plays / stops
                auto* f = Component::getCurrentlyFocusedComponent();
                if (araVisible && k.keyCode == 49 && ! k.alt && ! k.cmd && ! k.ctrl && ! k.shift
                     && (f == nullptr || f == &araPanel || araPanel.isParentOf (f)))
                {
                    if (! k.repeat) spacePressed (k.time);
                    return true;
                }
                return false;
            }
            if (k.keyCode == 53 && ! k.alt && ! k.cmd) return closeTopPluginWindow();           // Esc
            if (k.keyCode == 49 && ! k.alt && ! k.cmd && ! k.ctrl && ! k.shift)                  // Space: play / stop from any plugin window (Melodyne too)
            {
                if (! k.repeat) spacePressed (k.time);
                return true;
            }
            if (k.alt && ! k.cmd && ! k.ctrl && ! k.numpad)
                if (auto d = macTopRowDigit (k.keyCode); d >= 0)
                {
                    toggleSlotWindow (d == 0 ? 10 : d);
                    return true;
                }
            return false;
        });
        BridgeSupport::onHostKey = [this] (int key, double at) { if (key == 49) { spaceLog ("from an Intel plugin window"); spacePressed (at > 0 ? at : maxUptime()); } };
        // Space while a plugin holds the mouse in its own window (holding an EQ band's "listen" button): no key event
        // reaches the app then, so the key is read from the window server
        // (a thread reads the key; the press is handed to the main thread inside the plugin's own run-loop mode,
        // because a plugin holding the mouse may run a loop in which no timer of ours would fire)
        maxStartSpaceWatcher ([this] (double at)
        {
            auto* active = TopLevelWindow::getActiveTopLevelWindow();
            bool typing = dynamic_cast<TextEditor*> (Component::getCurrentlyFocusedComponent()) != nullptr;
            bool front = maxFrontIsUs();
            spaceLog ("watcher press: front " + String (front ? "us" : "OTHER APP") + ", active window "
                      + (active == nullptr ? String ("none") : active->getName().quoted()) + (typing ? ", typing" : ""));
            if (front && (active == nullptr || active != getTopLevelComponent()) && ! typing)
                spacePressed (at);
        }, [this] (const char* line) { spaceLog (line); });
        PluginWindow::onKey = [this] (const KeyPress& kp)
        {
            // Linux / JUCE-drawn editors: the same keys arrive here
            if (kp == KeyPress::escapeKey) return closeTopPluginWindow();
            if (kp == KeyPress::spaceKey) { commands.invokeDirectly (Cmd::playStop, true); return true; }
            auto mods = kp.getModifiers();
            auto c = kp.getKeyCode();
            if (mods.isAltDown() && ! mods.isCommandDown() && c >= '0' && c <= '9') { toggleSlotWindow (c == '0' ? 10 : c - '0'); return true; }
            return false;
        };
        toolbar = std::make_unique<ToolbarRow> (commands, Array<CommandID> {
            Cmd::split, Cmd::muteItem, Cmd::duplicate, Cmd::deleteItems, 0,
            Cmd::itemProps, Cmd::tempoMatch, Cmd::externalEdit, 0,
            Cmd::takeVol, Cmd::takePan, Cmd::takePitch, Cmd::takeReset, 0,
            Cmd::toggleSnap, Cmd::toggleSmartTool, Cmd::zoomFit, Cmd::addMarker, 0,
            Cmd::quickFx, Cmd::addTrack, Cmd::showRack, Cmd::render });
        // the plugin window's Automate button: the same lane as "Automate Last Touched Parameter"
        PluginFrame::lastTouchedParam = [this] { return lastTouched.get(); };
        PluginFrame::automateParam = [this] (te::AutomatableParameter::Ptr p)
        {
            auto* t = p != nullptr ? p->getTrack() : nullptr;
            if (t == nullptr) return;
            t->state.setProperty (Automation::paramID, Automation::keyFor (*p), nullptr);
            Automation::setShown (*t, true);
            project.selectTrack (t);
            arrange.view.changed();
            setStatus ("Automation lane: " + t->getName() + String (juce::CharPointer_UTF8 (" \xe2\x80\xba ")) + Automation::displayName (*p));
        };
        toolbar->dynamicLabel = [] (CommandID id) { return id == Cmd::externalEdit && ExternalEditors::shortName (0).isNotEmpty() ? ExternalEditors::shortName (0) : String(); };
        toolbar->dynamicName  = [] (CommandID id) { return id == Cmd::externalEdit && ExternalEditors::name (0).isNotEmpty() ? "Open in " + ExternalEditors::name (0) : String(); };
        toolbar->setItems (toolbar->load());
        addChildComponent (*toolbar);
        setWantsKeyboardFocus (true);

        connectSettings();
        project.snapshotForPreview = [this] { return arrangementPicture(); };   // (user 2026-11-12 23:49) the Startup cards' picture

        // Intel-only plugins (VST3, AU, VST2): through Max Bridge (an x86-64 helper under Rosetta)
        BridgeSupport::registerFormats (project.engine.getPluginManager().pluginFormatManager);
        // Intel plugins in the list: start one helper now, so the first one opens without the Rosetta start-up wait
        for (auto& d : project.engine.getPluginManager().knownPluginList.getTypes())
            if (d.pluginFormatName.contains ("(Intel)")) { BridgeSupport::SparePool::get().warmUp(); break; }

        // FaderPort v2: our own driver (buttons, motor fader, knob, LEDs)
        // (288) the performance log: screen stops, dropped buffers while playing, how long saves hold the screen
        perfMonitor = std::make_unique<PerfLog::Monitor> (project.engine);
        perfMonitor->edit = [this] { return &project.getEdit(); };
        faderPort = std::make_unique<FaderPortDriver> (project);
        faderPort->action = [this] (const char* a)
        {
            static const std::map<String, int> map {
                { "playStop", Cmd::playStop }, { "record", Cmd::record }, { "goStart", Cmd::goStart }, { "toggleLoop", Cmd::toggleLoop },
                { "toggleClick", Cmd::toggleClick }, { "prevTrack", Cmd::prevTrack }, { "nextTrack", Cmd::nextTrack },
                { "addMarker", Cmd::addMarker }, { "undo", Cmd::undo }, { "redo", Cmd::redo }, { "zoomIn", Cmd::zoomIn }, { "zoomOut", Cmd::zoomOut } };
            auto it = map.find (a);
            if (it != map.end()) commands.invokeDirectly (it->second, false);
        };
        Timer::callAfterDelay (1200, [sp = Component::SafePointer<MainComponent> (this)] { if (sp != nullptr) sp->faderPort->reconnect(); });

        // Komplete Kontrol S MK2 / A / M keyboards: transport, 4D encoder, the Mixer view, track names, meters, and the
        // knobs on the Komplete Kontrol plugin of the selected track (KompleteKontrol.h)
        kk = std::make_unique<KompleteKontrolDriver> (project);
        kk->action = [this] (const char* a)
        {
            static const std::map<String, int> map {
                { "playStop", Cmd::playStop }, { "record", Cmd::record }, { "goStart", Cmd::goStart }, { "toggleLoop", Cmd::toggleLoop },
                { "toggleClick", Cmd::toggleClick }, { "tapTempo", Cmd::tapTempo }, { "undo", Cmd::undo }, { "redo", Cmd::redo },
                { "prevMarker", Cmd::prevMarker }, { "nextMarker", Cmd::nextMarker }, { "deleteItems", Cmd::deleteItems } };
            const String what (a);
            if (what == "quantize") { quantizeSelection(); return; }
            if (what == "selectTrack") { arrange.repaint(); return; }
            auto it = map.find (what);
            if (it != map.end()) commands.invokeDirectly (it->second, false);
        };
        kk->notify = [this] (const String& m) { setStatus (m); };
        Timer::callAfterDelay (1400, [sp = Component::SafePointer<MainComponent> (this)] { if (sp != nullptr && sp->kk != nullptr) sp->kk->reconnect(); });

        rebindStrips();
        setupSplitters();
        startTimerHz (2);
        setSize (1600, 1000);

        TrackLane::onPaste = [this] { pasteClipboard(); };
        // test hooks (used for automated screenshots)
        auto shot = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {});
        if (shot.isNotEmpty())
            Timer::callAfterDelay (1500, [this, shot]
            {
                if (shot.contains ("rack")) toggleRack();
                if (shot.contains ("renderwin")) renderDialog();
                if (shot.contains ("rendertest"))
                {
                    if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_RENDER_SEND", {}).isNotEmpty())
                    {
                        // (test) the Synth sends to the Reverb Bus at -6 dB, so the bus stem has something to play
                        auto& e = project.getEdit();
                        for (auto t : te::getAudioTracks (e))
                            if (t->getName() == "Synth")
                                if (auto sp = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                                { t->pluginList.insertPlugin (*sp, -1, nullptr); sp->busNumber = 0; sp->setGainDb ((float) SystemStats::getEnvironmentVariable ("MAXSTUDIO_RENDER_SEND", {}).getDoubleValue()); std::cout << "RENDERTEST send Synth -> bus 0" << std::endl; }
                    }
                    auto* rd = new RenderDialog (project, [] (const String& m) { std::cout << "RENDERTEST " << m << std::endl; }, {});
                    showInWindow ("Render", rd, this, true);
                    Timer::callAfterDelay (2500, [rd]
                    {
                        MessageManager::callAsync ([rd] { rd->debugRun ("My Song Final"); });
                    });
                }
                if (shot.contains ("qa"))
                {
                    Array<QuickMacros::Macro> ms;
                    ms.add ({ "Clean clip", StringArray { "Strip Silence", "Normalize Clip (peak -1 dB)" } });
                    ms.add ({ "Bounce & reveal", StringArray { "Render to File..." } });
                    QuickMacros::save (ms);
                    commands.registerAllCommandsForTarget (this);
                    showQuickActions();
                }
                if (shot.contains ("bdock")) Settings::get().setValue ("browserDock", "bottom");
                if (shot.contains ("browser")) toggleBrowser();
                if (shot.contains ("trackmenu")) Timer::callAfterDelay (900, [this] { arrange.debugTrackMenu (2); });
                if (shot.contains ("scrollplay")) Timer::callAfterDelay (1500, [this]
                {
                    // (no audio device here) what Scroll in Play does every frame: the view a little further, everything now
                    arrange.view.pxPerSec = 120; arrange.view.changed();
                    const auto t0 = Time::getMillisecondCounterHiRes();
                    double worst = 0;
                    for (int f = 0; f < 240; ++f)
                    {
                        const auto a = Time::getMillisecondCounterHiRes();
                        arrange.view.startSec = f / 60.0;
                        arrange.scrollNow();
                        { Image img (Image::ARGB, jmax (1, arrange.getWidth()), jmax (1, arrange.getHeight()), true); Graphics g (img); arrange.paintEntireComponent (g, true); }   // (the whole arrange painted again)
                        worst = jmax (worst, Time::getMillisecondCounterHiRes() - a);
                    }
                    std::cout << "SCROLLPLAY 240 frames in " << (Time::getMillisecondCounterHiRes() - t0) << " ms, scroll (layout) " << arrange.scrollCost << " ms a frame, worst frame " << worst << " ms" << std::endl;
                    JUCEApplication::getInstance()->systemRequestedQuit();
                });
                if (shot.contains ("chordpad")) Timer::callAfterDelay (800, [this] { commands.invokeDirectly (Cmd::chordPads, false); });
                if (shot.contains ("keysheet")) Timer::callAfterDelay (800, [this] { commands.invokeDirectly (Cmd::shortcutSheet, false); });
                if (shot.contains ("bsearch")) Timer::callAfterDelay (2500, [this, v = shot.contains ("bverb")] { browser.debugSearch (v ? "vocal" : "kick"); });
                if (shot.contains ("brmenu")) Timer::callAfterDelay (3500, [this] { browser.debugItemMenu(); });
                if (shot.contains ("savealert")) Timer::callAfterDelay (1500, [this]
                {
                    AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Save changes?",
                        "Do you want to save the changes to \"" + project.getTitle() + "\"?", "Save", "Don't Save", "Cancel", this, nullptr);
                });
                if (shot.contains ("balert")) Timer::callAfterDelay (3500, [this] { browser.debugTrash(); });
                if (shot.contains ("bfile")) browser.debugOpen (File::getSpecialLocation (File::userMusicDirectory).getChildFile ("Loops"), 0);
                if (shot.contains ("mixer")) toggleMixer();
                if (shot.contains ("play")) top.togglePlay();
                if (shot.contains ("aidrop")) Timer::callAfterDelay (600, [this]
                {
                    auto fs = File ("/tmp/mshome/ai").findChildFiles (File::findFiles, false, "*.wav"); fs.sort();
                    for (auto f : fs) arrange.dropFiles ({ f.getFullPathName() }, 300, 5000);
                    Timer::callAfterDelay (1500, [this] { for (auto t : te::getAudioTracks (project.getEdit())) std::cout << "AIDROP " << t->getName() << std::endl; });
                });
                if (shot.contains ("aigen")) Timer::callAfterDelay (700, [this]
                {
                    aiBeat (0); std::cout << "AIGEN " << statusMessage << std::endl;
                    for (auto t : te::getAudioTracks (project.getEdit())) if (t->getName() == "Synth") project.selectTrack (t);
                    aiChords(); std::cout << "AIGEN " << statusMessage << std::endl;
                    for (auto t : te::getAudioTracks (project.getEdit())) if (t->getName() == "808") project.selectTrack (t);
                    aiBass (0); std::cout << "AIGEN " << statusMessage << std::endl;
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        if (t->getName() == "808" || t->getName() == "Synth")
                            for (auto c : t->getClips()) if (auto m = dynamic_cast<te::MidiClip*> (c))
                            {
                                String ns; int k = 0;
                                for (auto n : m->getSequence().getNotes()) if (k++ < 10) ns << n->getNoteNumber() << "@" << String (n->getStartBeat().inBeats(), 2) << " ";
                                std::cout << "AIGEN clip " << t->getName() << " " << m->getName() << " notes " << m->getSequence().getNumNotes() << " : " << ns << std::endl;
                            }
                });
                if (shot.contains ("aisong")) Timer::callAfterDelay (700, [this]
                {
                    // (once: the render's progress window runs a message loop, and the hooks came round again inside it -
                    // render after render, nested, never finishing)
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    // build: intro (synth) 4, verse (kick hat snare synth) 8, chorus (all) 8, verse 8, chorus 8, outro (synth) 4
                    std::map<String, te::MidiList*> src;
                    std::vector<std::unique_ptr<te::MidiList>> keep;
                    for (auto t : te::getAudioTracks (e))
                    {
                        for (auto c : t->getClips())
                            if (auto m = dynamic_cast<te::MidiClip*> (c); m != nullptr && ! src.count (t->getName()))
                            {
                                keep.push_back (std::make_unique<te::MidiList>()); keep.back()->copyFrom (m->getSequence(), nullptr);
                                src[t->getName()] = keep.back().get();
                            }
                        for (int i = t->getClips().size(); --i >= 0;) t->getClips()[i]->removeFromParent();
                    }
                    struct P { int at, len; StringArray who; };
                    StringArray verse { "Kick", "Hat Closed", "Snare", "Synth" }, all { "Kick", "Hat Closed", "Hat Open", "Snare", "Clap", "Perc", "Synth" };
                    std::vector<P> parts { { 0, 4, { "Synth" } }, { 4, 8, verse }, { 12, 8, all }, { 20, 8, verse }, { 28, 8, all }, { 36, 4, { "Synth" } } };
                    auto& ts = e.tempoSequence;
                    for (auto& p : parts)
                        for (auto t : te::getAudioTracks (e))
                            if (p.who.contains (t->getName()) && src.count (t->getName()))
                                for (int bar = p.at; bar < p.at + p.len; bar += 4)
                                    if (auto mc = t->insertMIDIClip ({ ts.toTime (te::BeatPosition::fromBeats (bar * 4.0)), ts.toTime (te::BeatPosition::fromBeats ((bar + 4) * 4.0)) }, nullptr))
                                        mc->getSequence().copyFrom (*src[t->getName()], nullptr);
                    Component::SafePointer<MainComponent> self (this);
                    aiSong (-1);
                    if (self != nullptr) std::cout << "AISONG " << statusMessage << std::endl;
                    else { std::cout << "AISONG the window was closed while it listened" << std::endl; return; }
                    arrange.zoomToFit();
                });
                // Word Stretch by mouse, six words one after another, then Undo step by step (each step = one word back)
                if (shot.contains ("fxundo")) Timer::callAfterDelay (2500, [this]
                {
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_fu.wav");
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                        AudioBuffer<float> b (1, 44100 * 8); b.clear();
                        for (int w = 0; w < 7; ++w)
                            for (int i = (int) ((0.5 + w) * 44100); i < (int) ((0.85 + w) * 44100); ++i)
                                b.setSample (0, i, 0.5f * (float) std::sin (i * 0.031));
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->insertWaveClip ("fu", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (8.0) }, {} }, false);
                    std::cout << "FLEXUNDO start" << std::endl;
                    Prefs::S().set ("flexView", true);
                    arrange.zoomToRange (0.0, 8.0);
                    std::cout << "FLEXUNDO zoomed" << std::endl;
                    Timer::callAfterDelay (800, [this, f]
                    {
                        auto& e = project.getEdit();
                        auto& um = e.getUndoManager();
                        um.clearUndoHistory();
                        ClipView* cv = nullptr;
                        std::function<void (Component&)> find = [&] (Component& c)
                        {
                            for (auto* ch : c.getChildren())
                            {
                                if (auto* v = dynamic_cast<ClipView*> (ch); v != nullptr && v->getClip().getName() == "fu") cv = v;
                                find (*ch);
                            }
                        };
                        find (arrange);
                        if (cv == nullptr) { std::cout << "FLEXUNDO no clip view" << std::endl; return; }
                        auto src = Desktop::getInstance().getMainMouseSource();
                        auto ev = [&] (Point<float> p, Point<float> down, bool dragged)
                        {
                            return MouseEvent (src, p, ModifierKeys (ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0, cv, cv,
                                               Time::getCurrentTime(), down, Time::getCurrentTime(), 1, dragged);
                        };
                        auto w = dynamic_cast<te::WaveAudioClip*> (&cv->getClip());
                        auto moved = [w]
                        {
                            int n = 0;
                            if (w->getWarpTime()) for (auto* m : w->getWarpTimeManager().getMarkers()) if (StretchMarkers::isMoved (*m)) ++n;
                            return n;
                        };
                        const float y = cv->getHeight() * 0.6f;
                        const float pps = (float) cv->getWidth() / 8.0f;
                        for (int k = 0; k < 6; ++k)
                        {
                            Point<float> d ((float) (0.5 + k) * pps + 1.0f, y);
                            cv->mouseDown (ev (d, d, false));
                            for (int st = 1; st <= 5; ++st) cv->mouseDrag (ev (d.translated (4.0f * st, 0), d, true));
                            cv->mouseUp (ev (d.translated (20.0f, 0), d, true));
                            std::cout << "FLEXUNDO word " << k << ": moved markers " << moved() << ", undo steps " << um.getUndoDescriptions().size() << std::endl;
                        }
                        std::cout << "FLEXUNDO history: " << um.getUndoDescriptions().joinIntoString (" | ") << std::endl;
                        for (int k = 0; k < 7; ++k)
                        {
                            auto t0 = Time::getMillisecondCounterHiRes();
                            auto ok = um.undo();
                            std::cout << "FLEXUNDO undo " << k << (ok ? "" : " (nothing)") << ": moved markers " << moved()
                                      << " in " << String (Time::getMillisecondCounterHiRes() - t0, 1) << " ms" << std::endl;
                        }
                        ignoreUnused (f);
                    });
                });
                // New Project while the audio editor and a clip's properties are open (crashed on the Mac)
                if (shot.contains ("newproj")) Timer::callAfterDelay (2500, [this]
                {
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_np.wav");
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                        AudioBuffer<float> b (1, 44100); b.clear();
                        for (int i = 0; i < 44100; ++i) b.setSample (0, i, 0.3f * (float) std::sin (i * 0.05));
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("np", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (1.0) }, {} }, false).get()))
                    {
                        std::cout << "NEWPROJ clip" << std::endl;
                        openAudioEditor (w);
                        std::cout << "NEWPROJ ed" << std::endl;
                        showClipProps (*w);
                        std::cout << "NEWPROJ props" << std::endl;
                        ClipProperties::ExternalEditWatcher::open (project, *w, File ("/bin/true"));
                        std::cout << "NEWPROJ opened" << std::endl;
                        Timer::callAfterDelay (800, [this]
                        {
                            std::cout << "NEWPROJ new" << std::endl;
                            project.newProject();
                            std::cout << "NEWPROJ done" << std::endl;
                            Timer::callAfterDelay (1500, [] { std::cout << "NEWPROJ survived" << std::endl; });
                        });
                    }
                });
                if (shot.contains ("aimix")) Timer::callAfterDelay (3500, [this] { aiMix(); std::cout << "AIMIX " << statusMessage << std::endl; });
                if (shot.contains ("cyclep")) Timer::callAfterDelay (700, [this]
                {
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        if (t->getName() == "Synth") for (auto c : t->getClips()) project.getSelection().selectOnly (c);
                    commands.invokeDirectly (Cmd::cycleToSelection, false);
                    std::cout << "CYCLE " << statusMessage << std::endl;
                });
                if (shot.contains ("multidlg")) Timer::callAfterDelay (700, [this]
                {
                    arrange.dropFiles ({ "/tmp/mshome/ai/a4.wav", "/tmp/mshome/ai/a5.wav", "/tmp/mshome/ai/a6.wav" }, 400, 5000);
                });
                if (shot.contains ("multimodes")) Timer::callAfterDelay (700, [this]
                {
                    auto& e = project.getEdit();
                    StringArray fs { "/tmp/mshome/ai/a4.wav", "/tmp/mshome/ai/a5.wav", "/tmp/mshome/ai/a6.wav" };
                    for (int m = 0; m < 3; ++m)
                    {
                        auto before = te::getAudioTracks (e).size();
                        arrange.forcedDropMode = m;
                        arrange.dropFiles (fs, 400, 5000);
                        auto after = te::getAudioTracks (e);
                        String o;
                        for (int i = before; i < after.size(); ++i)
                            for (auto c : after[i]->getClips())
                            {
                                o << after[i]->getName() << "[" << String (c->getPosition().getStart().inSeconds(), 2) << "-" << String (c->getPosition().getEnd().inSeconds(), 2) << "]";
                                if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) o << " takes " << w->getNumTakes (false);
                                o << "  ";
                            }
                        std::cout << "MULTI mode " << m << " newTracks " << (after.size() - before) << " : " << o << std::endl;
                    }
                    arrange.forcedDropMode = -1;
                });
                if (shot.contains ("mastertest")) Timer::callAfterDelay (700, [this]
                {
                    auto& e = project.getEdit();
                    auto all = PluginChoice::all (project.engine, false);
                    std::optional<PluginChoice> eq;
                    for (auto& c : all) if (c.name == "MS EQ") eq = c;
                    for (int slot = 1; slot <= 6; ++slot)
                    {
                        auto p = TrackHelpers::addPluginToTrack (e, nullptr, *eq, slot, false);
                        String o;
                        for (auto pl : e.getMasterPluginList().getPlugins())
                            o << pl->getName() << "(" << (int) pl->state.getProperty (TrackHelpers::maxSlot, -1) << ") ";
                        std::cout << "MASTER after slot " << slot << " ok=" << (p != nullptr) << " : " << o << std::endl;
                    }
                });
                // CI self-test (GitHub Actions on a Mac runs this after every build):
                // a few real actions on the demo project, then quits with 0 = all passed
                if (shot.contains ("selftest")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] { runSelfTest(); }); });
                if (shot.contains ("audioed")) Timer::callAfterDelay (2500, [this]
                {
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        for (auto c : t->getClips())
                            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                            {
                                w->setWarpTime (true);
                                auto& wtm = w->getWarpTimeManager();
                                auto i = wtm.insertMarker (te::WarpMarker (te::TimePosition::fromSeconds (4.0), te::TimePosition::fromSeconds (4.0)));
                                wtm.moveMarker (i, te::TimePosition::fromSeconds (5.0));
                                openClip (*w);
                                return;
                            }
                });
                if (shot.contains ("streamtest")) Timer::callAfterDelay (600, [] { StreamWindow::show(); std::cout << "STREAM url " << StreamNet::Server::get().url (false) << std::endl; });
                if (shot.contains ("specdemo2"))
                {
                    struct Gen : public Timer
                    {
                        double ph[3] {}; Random r; float lp = 0;
                        void timerCallback() override
                        {
                            float l[480], rr[480];
                            const double f[] = { 55.0, 440.0, 2500.0 }; const float a[] = { 0.4f, 0.2f, 0.05f };
                            for (int i = 0; i < 480; ++i)
                            {
                                float v = 0;
                                for (int k = 0; k < 3; ++k) { v += a[k] * (float) std::sin (ph[k]); ph[k] += MathConstants<double>::twoPi * f[k] / 48000.0; }
                                lp = 0.98f * lp + 0.02f * (r.nextFloat() * 2 - 1);
                                v += lp * 0.3f;
                                l[i] = v; rr[i] = 0.8f * v + 0.2f * lp;
                            }
                            for (int i = 0; i < 480; ++i) rr[i] = 0.8f * l[i] + 0.1f * (r.nextFloat() * 2 - 1) * 0.1f;     // a little width
                            HQSpectrum::get().push (l, rr, 480);
                            AudioTap::get().push (l, rr, 480);
                            LoudnessMeter::get().prepare (48000.0);
                            LoudnessMeter::get().process (l, rr, 480);
                            PhaseScope::get().push (l, rr, 480);
                            SpectrumAnalyzer::get().push (l, rr, 480);
                            LevelTap::get().push (l, rr, 480);
                            LevelTap::get().push (l, rr, 480);
                            PhaseScope::get().push (l, rr, 480);
                            LoudnessMeter::get().process (l, rr, 480);
                        }
                    };
                    static Gen gen; HQSpectrum::get().prepare (48000.0); LoudnessMeter::get().prepare (48000.0); gen.startTimer (10);
                }
                if (shot.contains ("bigspec")) Timer::callAfterDelay (600, [] { HQSpectrumWindow::show(); });
                if (shot.contains ("stretchshot")) Timer::callAfterDelay (900, [this, shot]
                {
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_syll.wav"); f.deleteFile();
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                        AudioBuffer<float> b (1, 44100 * 4); b.clear();
                        for (double on : { 0.55, 1.12, 1.62, 2.30, 2.86 })          // syllables, some late / early
                            for (int i = 0; i < 15000; ++i)
                            {
                                auto env = std::sin (MathConstants<double>::pi * i / 15000.0);
                                b.addSample (0, (int) (on * 44100) + i, (float) (0.7 * env * std::sin (MathConstants<double>::twoPi * 220.0 * i / 44100.0)));
                            }
                        if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    for (auto tr : te::getAllTracks (e)) if (! tr->isMasterTrack() && ! tr->isTempoTrack() && ! tr->isMarkerTrack() && ! tr->isChordTrack() && ! tr->isArrangerTrack()) e.deleteTrack (tr);
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    if (auto c = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("Vocal", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false).get()))
                    {
                        auto beat = e.tempoSequence.toTime (te::BeatPosition::fromBeats (1.0)).inSeconds();
                        if (shot.contains ("flexshot"))
                        {
                            Settings::get().setValue ("flexView", true);
                            arrange.syncFlexButton();
                            t->setName ("Lead Vocal");
                            for (double on : { 1.12, 2.30 })
                            {
                                auto hits = Tools::sourceTransients (*c);
                                double at = on; for (auto h : hits) if (std::abs (h - on) < 0.05) at = h;
                                auto idx = StretchMarkers::flexInsert (*c, at, hits);
                                c->getWarpTimeManager().moveMarker (idx, te::TimePosition::fromSeconds (std::round (at / beat) * beat));
                            }
                        }
                        else
                            for (double on : { 1.12, 2.30 }) StretchMarkers::placeAndPull (*c, on, std::round (on / beat) * beat);
                    }
                    arrange.view.pxPerSec = 300; arrange.view.defaultTrackH = 160; arrange.view.gridBeats = 1.0; arrange.view.scrollY = 0; arrange.view.changed();
                });
                if (shot.contains ("nocache")) Settings::get().setValue ("perf.clipCache", false);
                if (shot.contains ("mp3test")) Timer::callAfterDelay (500, []
                {
                    // the built-in MP3 encoder: a 3 s stereo tone (440 / 660 Hz) -> WAV -> MP3
                    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("mp3test");
                    dir.createDirectory();
                    auto wav = dir.getChildFile ("tone.wav"), mp3 = dir.getChildFile ("tone.mp3");
                    {
                        WavAudioFormat fmt;
                        std::unique_ptr<OutputStream> os (wav.createOutputStream());
                        if (auto* fos = dynamic_cast<FileOutputStream*> (os.get())) { fos->setPosition (0); fos->truncate(); }
                        std::unique_ptr<AudioFormatWriter> w (fmt.createWriterFor (os.get(), 48000.0, 2, 32, {}, 0));
                        os.release();
                        AudioBuffer<float> b (2, 48000 * 3);
                        for (int i = 0; i < b.getNumSamples(); ++i)
                        { b.setSample (0, i, 0.5f * std::sin (6.2831853f * 440.0f * (float) i / 48000.0f)); b.setSample (1, i, 0.5f * std::sin (6.2831853f * 660.0f * (float) i / 48000.0f)); }
                        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    String err;
                    const bool ok = encodeMp3 (wav, mp3, 320, err);
                    std::printf ("MP3TEST ok=%d size=%lld file=%s err='%s'\n", ok ? 1 : 0, (long long) mp3.getSize(), mp3.getFullPathName().toRawUTF8(), err.toRawUTF8());
                    std::fflush (stdout);
                });
                if (shot.contains ("farzoom")) Timer::callAfterDelay (1500, [this]
                {
                    // zoomed far out, the playhead past 10 minutes (the grid, ruler and display at that zoom)
                    arrange.view.pxPerSec = 1.6; arrange.view.startSec = 0; arrange.view.changed();
                    project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (628.25));
                });
                if (shot.contains ("tipshot")) Timer::callAfterDelay (2500, [this, shot]
                {
                    auto* tw = new MaxTooltipWindow (100);          // (deleted again before the app quits)
                    Timer::callAfterDelay (4000, [tw] { delete tw; });
                    auto at = getScreenBounds().getCentre();
                    tw->displayTip (at, shot.contains ("tiplong") ? "Stream the master to phones / tablets on your network (listen, or a detailed analyzer) with a QR code"
                                     : shot.contains ("tipbar") ? "Item Properties: right-click to remove it or customize the toolbar (F1)"
                                     : shot.contains ("tipkey") ? "Show / hide automation (Ctrl+A)" : "Scroll in Play: while playing, the playhead stays in the middle and the song glides under it");
                });
                if (shot.contains ("emptyproj")) Timer::callAfterDelay (1200, [this]
                {
                    project.selectTrack (nullptr);
                    for (auto* t : te::getAudioTracks (project.getEdit())) project.getEdit().deleteTrack (t);
                });
                if (shot.contains ("renderview")) Timer::callAfterDelay (500, []
                {
                    // the render window's picture with a mix two thirds written (for screenshots)
                    static RenderView::Wave w;
                    w.reset (2, 44100.0, 44100 * 180);
                    Random rnd (3);
                    const int upto = RenderView::Wave::bins * 2 / 3;
                    for (int i = 0; i < upto; ++i)
                        for (int ch = 0; ch < 2; ++ch)
                        {
                            auto env = 0.35f + 0.45f * (float) std::abs (std::sin (i * 0.013 + ch)) * (i > 300 ? 1.0f : 0.6f);
                            auto pk = jmin (0.98f, env * (0.75f + 0.25f * rnd.nextFloat()));
                            w.hi[ch][i] = pk; w.lo[ch][i] = -pk * (0.9f + 0.1f * rnd.nextFloat());
                            w.rmsSq[ch][i] = (pk * 0.42f) * (pk * 0.42f);
                        }
                    w.written = (int64) (44100.0 * 180 * 2 / 3);
                    w.peak = 0.94f; w.sumSq = 0.06; w.counted = 1000; w.now[0] = 0.6f; w.now[1] = 0.5f; w.mono = false;
                    RenderView::View v (w, "Summer Nights (Master).wav", "44.1 kHz  24-bit  3:00");
                    v.setSize (1240, 640);
                    auto img = v.createComponentSnapshot (v.getLocalBounds());
                    auto f = File (SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOTFILE", "/tmp/renderview.png"));
                    f.deleteFile();
                    FileOutputStream o (f); PNGImageFormat png; png.writeImageToStream (img, o);
                });
                if (shot.contains ("rendershot")) Timer::callAfterDelay (1200, [this, shot]
                {
                    auto& e = project.getEdit();
                    te::Renderer::Parameters p (e);
                    p.destFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_rendershot.wav");
                    p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                    p.bitDepth = 24; p.sampleRateForAudio = 44100;
                    p.time = { te::TimePosition(), te::TimePosition::fromSeconds (14.0) };
                    p.tracksToDo = te::toBitSet (te::getAllTracks (e));
                    String err;
                    auto out = RenderView::render (p, err, shot.contains ("keep"));
                    std::cout << "RENDERSHOT " << out.getFullPathName() << " kept " << (RenderView::Window::kept() != nullptr ? 1 : 0) << " " << err << std::endl;
                });
                if (shot.contains ("prefswin")) Timer::callAfterDelay (900, [this, shot]
                {
                    if (shot.contains ("prefsMixing")) Settings::get().setValue ("prefsWin.section", "Mixing");
                    if (shot.contains ("prefsGeneral")) Settings::get().setValue ("prefsWin.section", "General");
                    if (shot.contains ("prefsPlayback")) Settings::get().setValue ("prefsWin.section", "Playback & Playhead");
                    if (shot.contains ("prefsAudio")) Settings::get().setValue ("prefsWin.section", "Audio & Performance");
                    if (shot.contains ("prefsMidi")) Settings::get().setValue ("prefsWin.section", "MIDI & Controllers");
                    if (shot.contains ("prefsLook")) Settings::get().setValue ("prefsWin.section", "Appearance");
                    commands.invokeDirectly (Cmd::settings, false);
                });
                if (shot.contains ("playtest")) Timer::callAfterDelay (1500, [this]
                {
                    arrange.view.pxPerSec = 120; arrange.view.changed();
                    // no audio device here: move the playhead like playback does (60 times a second)
                    struct Mover : public Timer { std::function<void()> f; void timerCallback() override { f(); } };
                    static Mover mover;
                    mover.f = [this] { auto& tr = project.getEdit().getTransport(); tr.setPosition (tr.getPosition() + te::TimeDuration::fromSeconds (1.0 / 60.0)); };
                    mover.startTimerHz (60);
                });
                // a few sends, to look at the send rows / knobs
                if (shot.contains ("addsends"))
                {
                    auto& e = project.getEdit();
                    int k = 0;
                    for (auto t : te::getAudioTracks (e))
                    {
                        if (k++ >= 4) break;
                        for (int bus : { 0, 1 })
                            if (auto snd = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                            {
                                snd->busNumber = bus;
                                t->pluginList.insertPlugin (*snd, t->pluginList.indexOf (t->getVolumePlugin()) + 1, nullptr);
                                snd->setGainDb (bus == 0 ? -12.0f - 6.0f * k : -3.0f * k);
                            }
                    }
                }
                // splitting a clip keeps the other clips' views (their waveforms do not blink)
                // (2026-11-14, review Q1) one rule for tempo edits: recorded audio keeps its time; MIDI, automation and
                // the loop keep their bars - by every path (tempo point drag / remove, time signature, the tempo field)
                // (2026-11-14) Max Voice: A / B keeps two settings; Learn whole song reads the clips and measures them
                if (shot.contains ("mvsong")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    const double sr = 48000; const int len = (int) (sr * 24);
                    AudioBuffer<float> b (1, len); b.clear();
                    // a sung line in C minor: C Eb G Bb G F Eb D C (1.2 s notes, vibrato, a short breath of noise between)
                    const int notes[] = { 60, 63, 67, 70, 67, 65, 63, 62, 60, 63, 67, 72, 70, 67, 65, 63, 62, 60 };
                    Random rnd (7); double ph = 0;
                    for (int k = 0; k < 18; ++k)
                    {
                        const int s0 = (int) (k * 1.3 * sr), n = (int) (1.2 * sr);
                        const double f = 440.0 * std::pow (2.0, (notes[k] - 69) / 12.0);
                        for (int i = 0; i < n && s0 + i < len; ++i)
                        {
                            const double t = i / sr, env = std::min (1.0, t * 20.0) * std::min (1.0, (1.2 - t) * 20.0);
                            ph += MathConstants<double>::twoPi * f * (1.0 + 0.004 * std::sin (MathConstants<double>::twoPi * 5.5 * t)) / sr;
                            double v = 0; for (int h = 1; h <= 8; ++h) v += std::sin (h * ph) / h;
                            b.setSample (0, s0 + i, (float) (0.25 * env * v));
                        }
                        for (int i = n; i < (int) (1.3 * sr) && s0 + i < len; ++i) b.setSample (0, s0 + i, (rnd.nextFloat() - 0.5f) * 0.01f);
                    }
                    File f ("/tmp/mshome/mvsong.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, len); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); t->setName ("Lead Vox");
                    t->insertWaveClip ("Lead Vox", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (24.0) }, {} }, false);
                    auto pl = e.getPluginCache().createNewPlugin (MaxVoicePlugin::xmlTypeName, {});
                    t->pluginList.insertPlugin (pl, 0, nullptr);
                    auto* mvp = dynamic_cast<MaxVoicePlugin*> (pl.get());
                    if (mvp == nullptr) { std::cout << "MVSONG FAILED no plug-in" << std::endl; JUCEApplication::getInstance()->quit(); return; }
                    int failed = 0;
                    auto check = [&failed] (bool ok, const String& what) { std::cout << "MVSONG " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    mvp->set ("intensity", 80.0, "A");
                    mvp->switchAB (1); mvp->set ("intensity", 30.0, "B");
                    mvp->switchAB (0);
                    check (std::abs (mvp->intensity() - 80.0) < 0.01, "A / B: A is back at 80 (" + String (mvp->intensity()) + ")");
                    mvp->switchAB (1);
                    check (std::abs (mvp->intensity() - 30.0) < 0.01, "A / B: B is back at 30 (" + String (mvp->intensity()) + ")");
                    mvp->learnWholeSong ([mvp, pl, failedAB = failed] (const String& msg)
                    {
                        int failed = failedAB;
                        auto check = [&failed] (bool ok, const String& what) { std::cout << "MVSONG " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                        std::cout << "MVSONG message '" << msg << "'" << std::endl;
                        for (auto k : { "Voice", "Level", "Sibilance", "Mud", "Breaths", "Key" }) std::cout << "MVSONG heard " << k << ": " << mvp->heard (k) << std::endl;
                        check (msg.isEmpty() && mvp->matchEq().learnt(), "the Match EQ learnt from the clip");
                        check (mvp->heard ("Key") == "C minor" || mvp->heard ("Key") == "Eb major", "key " + mvp->heard ("Key") + " (the line is in C minor; Eb major is its relative)");
                        check (mvp->heard ("Voice").contains ("Eb4") || mvp->heard ("Voice").contains ("F4"), "median pitch (the line's middle: Eb4 / F4) " + mvp->heard ("Voice"));
                        check (mvp->heard ("Level").contains ("LUFS"), "level " + mvp->heard ("Level"));
                        std::cout << "MVSONG " << (failed == 0 ? "ALL PASSED" : String (failed) + " FAILED") << std::endl;
                        JUCEApplication::getInstance()->quit();
                    });
                });
                // (2026-11-14 16:10, the user's screenshot: the send knobs beside "A PARALLEL" / "B REV" drew wrong) two sends on the
                // selected track, the side strip and the mixer shown
                if (shot.contains ("sendshot")) Timer::callAfterDelay (1200, [this]
                {
                    auto& e = project.getEdit();
                    if (auto* at = project.selectedAudioTrack())
                        for (int bus : { 0, 1 })
                            if (auto s = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                            {
                                s->busNumber = bus;
                                auto idx = at->pluginList.indexOf (at->getVolumePlugin());
                                at->pluginList.insertPlugin (*s, idx < 0 ? -1 : idx + 1, nullptr);
                                s->setGainDb (bus == 0 ? -12.0f : 0.0f);
                            }
                    resized(); repaint();
                });
                if (shot.contains ("temporule")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit(); auto& ts = e.tempoSequence;
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "TEMPORULE " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    TempoEdit::rawBpm (*ts.getTempo (0), 120.0);
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_tr.wav");
                    {
                        WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                        AudioBuffer<float> b (1, 44100 * 4); b.clear(); if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto vocal = t->insertWaveClip ("vocal", f, { { te::TimePosition::fromSeconds (30.0), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                    if (auto* w = dynamic_cast<te::WaveAudioClip*> (vocal.get())) w->setAutoTempo (false);
                    auto mc = t->insertMIDIClip ({ ts.toTime (te::BeatPosition::fromBeats (64.0)), ts.toTime (te::BeatPosition::fromBeats (68.0)) }, nullptr);
                    auto* vp = t->getVolumePlugin();
                    if (vp != nullptr) vp->volParam->getCurve().addPoint (ts.toTime (te::BeatPosition::fromBeats (64.0)), 0.5f, 0.0f, nullptr);
                    e.getTransport().setLoopRange ({ ts.toTime (te::BeatPosition::fromBeats (64.0)), ts.toTime (te::BeatPosition::fromBeats (80.0)) });
                    auto expectBeat64 = [&] (const String& step)
                    {
                        const double t64 = ts.toTime (te::BeatPosition::fromBeats (64.0)).inSeconds();
                        check (std::abs (vocal->getPosition().getStart().inSeconds() - 30.0) < 1.0e-6, step + ": recorded audio still at 30 s");
                        check (mc != nullptr && std::abs (mc->getPosition().getStart().inSeconds() - t64) < 1.0e-6, step + ": MIDI at beat 64 (" + String (t64, 3) + " s)");
                        check (vp == nullptr || std::abs (vp->volParam->getCurve().getPointTime (0).inSeconds() - t64) < 1.0e-6, step + ": automation at beat 64");
                        check (std::abs (e.getTransport().getLoopRange().getStart().inSeconds() - t64) < 1.0e-6, step + ": loop at beat 64");
                    };
                    TempoEdit::setBpm (e, *ts.getTempo (0), 100.0);
                    expectBeat64 ("tempo 120 -> 100");
                    TempoEdit::change (e, [&] { ts.insertTempo (te::BeatPosition::fromBeats (32.0), 140.0, 1.0f); });
                    expectBeat64 ("tempo point at beat 32");
                    TempoEdit::change (e, [&] { ts.removeTempo (1, false); });
                    expectBeat64 ("tempo point removed");
                    TempoEdit::change (e, [&] { if (auto s = ts.insertTimeSig (te::BeatPosition::fromBeats (32.0))) s->setStringTimeSig ("6/8"); });
                    expectBeat64 ("6/8 from beat 32");
                    std::cout << "TEMPORULE " << (failed == 0 ? "ALL PASSED" : String (failed) + " FAILED") << std::endl;
                    JUCEApplication::getInstance()->quit();
                });
                if (shot.contains ("splitkeep")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_sk.wav");
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                        AudioBuffer<float> b (1, 44100 * 4);
                        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.4f * (float) std::sin (i * 0.02));
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->insertWaveClip ("a", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                    t->insertWaveClip ("b", f, { { te::TimePosition::fromSeconds (5.0), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                    Timer::callAfterDelay (1500, [this, t]
                    {
                        auto findView = [this] (const String& name) -> Component*
                        {
                            Component* found = nullptr;
                            std::function<void (Component&)> walk = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (auto* v = dynamic_cast<ClipView*> (ch); v != nullptr && v->getClip().getName() == name) found = v; walk (*ch); } };
                            walk (arrange);
                            return found;
                        };
                        auto* before = findView ("b");
                        if (auto c = t->getClips()[0]) t->splitClip (*c, te::TimePosition::fromSeconds (2.0));
                        Timer::callAfterDelay (500, [findView, before]
                        {
                            auto* now = findView ("b");
                            std::cout << "SPLITKEEP other clip's view kept " << (now == before && before != nullptr ? 1 : 0)
                                      << " (lane kept " << (now != nullptr && before != nullptr && now->getParentComponent() == before->getParentComponent() ? 1 : 0) << ")" << std::endl;
                        });
                    });
                });
                // solo takes the sends along: solo a track with a send, the bus it feeds stays audible
                // sendlevel: how loud a send really arrives on its bus. A 1 kHz tone (-12 dBFS) on a new track, post-fader send
                // at -12 dB to a new bus (only the return on it). Rendered twice, the second time with the send's polarity
                // flipped: (A + B) / 2 = the dry track, (A - B) / 2 = what came through the send. Mono and stereo sources.
                static bool sendLevelDone = false; if (shot.contains ("sendlevel") && ! sendLevelDone && (sendLevelDone = true)) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto dir = File ("/tmp/sendlevel"); dir.createDirectory();
                    auto rmsDb = [] (const AudioBuffer<float>& b, int ch, int from) { double s2 = 0; int n = b.getNumSamples() - from; for (int i = from; i < b.getNumSamples(); ++i) s2 += (double) b.getSample (ch, i) * b.getSample (ch, i); return Decibels::gainToDecibels ((float) std::sqrt (s2 / jmax (1, n)), -150.0f); };
                    std::cout << "SENDLEVEL panLaw default=" << (int) te::getDefaultPanLaw() << std::endl;
                    int busNo = 9;
                    for (int chans : { 1 })
                    {
                        auto wav = dir.getChildFile ("tone" + String (chans) + ".wav"); wav.deleteFile();
                        {
                            WavAudioFormat wf; std::unique_ptr<OutputStream> os (wav.createOutputStream());
                            std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (os.get(), 44100.0, (unsigned) chans, 24, {}, 0));
                            if (w != nullptr) os.release();
                            AudioBuffer<float> b (chans, 44100 * 4);
                            for (int c = 0; c < chans; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, 0.2512f * std::sqrt (2.0f) * std::sin (MathConstants<float>::twoPi * 1000.0f * i / 44100.0f));
                            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                        }
                        auto src = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        src->setName ("SL src " + String (chans));
                        src->insertWaveClip ("tone", wav, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                        auto bus = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        bus->setName ("SL bus " + String (chans));
                        auto ret = dynamic_cast<te::AuxReturnPlugin*> (e.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get());
                        ret->busNumber = busNo; bus->pluginList.insertPlugin (*ret, 0, nullptr);
                        auto snd = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get());
                        snd->busNumber = busNo;
                        auto vi = src->pluginList.indexOf (src->getVolumePlugin());
                        src->pluginList.insertPlugin (*snd, vi < 0 ? -1 : vi + 1, nullptr);      // post-fader, as the strip makes it
                        snd->setGainDb (-12.0f);
                        AudioBuffer<float> got[2];
                        for (int inv : { 0, 1 })
                        {
                            snd->invertPhase = inv == 1;
                            te::Renderer::Parameters p (e);
                            auto f = dir.getChildFile ("out" + String (chans) + "_" + String (inv) + ".wav"); f.deleteFile();
                            p.destFile = f; p.audioFormat = e.engine.getAudioFileFormatManager().getWavFormat();
                            p.bitDepth = 32; p.sampleRateForAudio = 44100; p.blockSizeForAudio = 512;
                            p.time = { te::TimePosition(), te::TimePosition::fromSeconds (3.0) };
                            juce::BigInteger bits; auto all = te::getAllTracks (e);
                            bits.setBit (all.indexOf (src.get())); bits.setBit (all.indexOf (bus.get()));
                            p.tracksToDo = bits; p.usePlugins = true; p.useMasterPlugins = false;
                            te::Renderer::renderToFile ("t", p);
                            AudioFormatManager afm; afm.registerBasicFormats();
                            if (auto r = std::unique_ptr<AudioFormatReader> (afm.createReaderFor (f)))
                            { got[inv].setSize (2, (int) r->lengthInSamples); got[inv].clear(); r->read (&got[inv], 0, got[inv].getNumSamples(), 0, true, true); }
                        }
                        const int n = jmin (got[0].getNumSamples(), got[1].getNumSamples());
                        if (n < 44100) { std::cout << "SENDLEVEL chans=" << chans << " no render" << std::endl; ++busNo; continue; }
                        AudioBuffer<float> dry (2, n), sent (2, n);
                        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
                        {
                            const float a = got[0].getSample (jmin (c, got[0].getNumChannels() - 1), i), b = got[1].getSample (jmin (c, got[1].getNumChannels() - 1), i);
                            dry.setSample (c, i, 0.5f * (a + b)); sent.setSample (c, i, 0.5f * (a - b));
                        }
                        std::cout << "SENDLEVEL chans=" << chans << " source=-12.0 dB rms per channel"
                                  << " | dry L " << String (rmsDb (dry, 0, 22050), 2) << " R " << String (rmsDb (dry, 1, 22050), 2)
                                  << " | through the -12 dB send L " << String (rmsDb (sent, 0, 22050), 2) << " R " << String (rmsDb (sent, 1, 22050), 2) << std::endl;
                        ++busNo;
                    }
                    // Max Verb at 100 % wet: its level against the input (white noise, -18 dBFS, 4 s; the last 2 s measured)
                    for (int m = 0; m < MaxVerb::numModes; ++m)
                    {
                        MaxVerb::Core core; core.prepare (44100.0, 512);
                        MaxVerb::Settings st; st.mode = m; st.mix = 1.0f; core.set (st);
                        Random rnd (7); double inE = 0, outE = 0; int cnt = 0;
                        AudioBuffer<float> b (2, 512);
                        for (int blk = 0; blk < 44100 * 4 / 512; ++blk)
                        {
                            for (int i = 0; i < 512; ++i) { auto v = (rnd.nextFloat() * 2.0f - 1.0f) * 0.2172f; b.setSample (0, i, v); b.setSample (1, i, v); }
                            const bool meas = blk >= 44100 * 2 / 512;
                            if (meas) for (int i = 0; i < 512; ++i) inE += (double) b.getSample (0, i) * b.getSample (0, i);
                            core.process (b.getArrayOfWritePointers(), 2, 512);
                            if (meas) { for (int i = 0; i < 512; ++i) outE += 0.5 * ((double) b.getSample (0, i) * b.getSample (0, i) + (double) b.getSample (1, i) * b.getSample (1, i)); cnt += 512; }
                        }
                        std::cout << "SENDLEVEL maxverb " << MaxVerb::modeName (m) << " wet/in " << String (10.0 * std::log10 (outE / jmax (1e-20, inE)), 2) << " dB" << std::endl;
                    }
                    std::cout << "SENDLEVEL DONE" << std::endl;
                });
                if (shot.contains ("solosend")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto src = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto other = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto folder = e.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr, true);
                    auto bus = e.insertNewAudioTrack (te::TrackInsertPoint (folder.get(), nullptr), nullptr);
                    auto ret = dynamic_cast<te::AuxReturnPlugin*> (e.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get());
                    ret->busNumber = 5; bus->pluginList.insertPlugin (*ret, 0, nullptr);
                    auto snd = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get());
                    snd->busNumber = 5; src->pluginList.insertPlugin (*snd, 0, nullptr);
                    src->setSolo (true);
                    Timer::callAfterDelay (300, [this, src, other, folder, bus]
                    {
                        std::cout << "SOLOSEND soloed: bus " << bus->shouldBePlayed() << " folder " << folder->shouldBePlayed() << " other " << other->shouldBePlayed() << std::endl;
                        src->setSolo (false);
                        Timer::callAfterDelay (300, [bus, folder] { std::cout << "SOLOSEND unsoloed: bus isolate " << bus->isSoloIsolate (false) << " folder isolate " << folder->isSoloIsolate (false) << std::endl; });
                    });
                });
                // the progress panels: a job with a length (Cancel) and one without
                if (shot.contains ("jobs"))
                {
                    auto a = Jobs::start ("Stem Splitter: Seninle  (3:32)", "Separating vocals and instrumental on the Neural Engine", true);
                    Jobs::update (a, 0.42f);
                    Jobs::start ("Reading chords", "Splitting off the vocals, then listening to the harmony");
                }
                // paint cost at the deepest zoom with a 3-minute audio clip (froze before)
                // selperf (290): 16 tracks x 8 MIDI clips with notes; clicks on clips and track headers through their own
                // mouse handlers; the time of the click, of the messages it sends, and of the repaint it causes
                static bool selDone = false; if (shot.contains ("selperf") && ! selDone && (selDone = true)) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto& ts = e.tempoSequence;
                    for (int ti = 0; ti < 16; ++ti)
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        if (t == nullptr) continue;
                        t->setName ("Lane " + String (ti + 1));
                        for (int ci = 0; ci < 8; ++ci)
                            if (auto mc = t->insertMIDIClip ({ ts.toTime (te::BeatPosition::fromBeats (ci * 8.0)), ts.toTime (te::BeatPosition::fromBeats (ci * 8.0 + 7.0)) }, nullptr))
                                for (int n = 0; n < 24; ++n)
                                    mc->getSequence().addNote (48 + (n * 7 + ti) % 24, te::BeatPosition::fromBeats (n * 0.25), te::BeatDuration::fromBeats (0.25), 100, 0, nullptr);
                    }
                    Timer::callAfterDelay (1500, [this]
                    {
                        std::vector<Component*> clipViews, headersV;
                        std::function<void (Component&)> walk = [&] (Component& c)
                        {
                            for (auto* ch : c.getChildren())
                            {
                                if (dynamic_cast<ClipView*> (ch) != nullptr && ch->isShowing()) clipViews.push_back (ch);
                                else if (dynamic_cast<TrackHeader*> (ch) != nullptr && ch->isShowing()) headersV.push_back (ch);
                                walk (*ch);
                            }
                        };
                        walk (*this);
                        std::cout << "SELPERF " << clipViews.size() << " clips, " << headersV.size() << " headers on screen" << std::endl;
                        struct St { double click = 0, msgs = 0, paint = 0; int n = 0; };
                        auto st = std::make_shared<std::array<St, 2>>();
                        auto click = [] (Component* c, ModifierKeys mods)
                        {
                            auto src = Desktop::getInstance().getMainMouseSource();
                            // a clip: its name strip; a track header: its empty top right (not the colour tag or a control)
                            auto pos = dynamic_cast<TrackHeader*> (c) != nullptr ? Point<float> ((float) c->getWidth() - 70.0f, 5.0f) : Point<float> (20.0f, 6.0f);
                            auto now = Time::getCurrentTime();
                            MouseEvent d (src, pos, mods.withFlags (ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0, c, c, now, pos, now, 1, false);
                            c->mouseDown (d);
                            MouseEvent u (src, pos, mods, 1.0f, 0, 0, 0, 0, c, c, now, pos, now, 1, false);
                            c->mouseUp (u);
                        };
                        auto step = std::make_shared<std::function<void (int)>>();
                        auto cv = clipViews, hv = headersV;
                        *step = [this, st, step, cv, hv, click] (int i) mutable
                        {
                            if (i >= 60)
                            {
                                for (int k = 0; k < 2; ++k)
                                {
                                    auto& s = (*st)[(size_t) k];
                                    std::cout << "SELPERF " << (k == 0 ? "clip click" : "track click") << ": the click " << String (s.click / s.n, 2) << " ms, its messages "
                                              << String (s.msgs / s.n, 2) << " ms, the repaint " << String (s.paint / s.n, 2) << " ms (mean of " << s.n << ")" << std::endl;
                                }
                                // the Finder rules (290), through the clip / header mouse handlers and the commands
                                auto& ed = project.getEdit();
                                auto trk = [&ed] (int n) -> te::Track* { for (auto t : te::getAudioTracks (ed)) if (t->getName() == "Lane " + String (n)) return t; return nullptr; };
                                auto clipAt = [&] (int tn, int ci) -> te::Clip* { auto l = FinderSel::clipsOn (trk (tn)); return isPositiveAndBelow (ci, l.size()) ? l[ci] : nullptr; };
                                auto viewOf = [this] (te::Clip* c) -> Component* { std::function<Component* (Component&)> f = [&] (Component& p) -> Component* { for (auto* ch : p.getChildren()) { if (auto* v = dynamic_cast<ClipView*> (ch)) if (&v->getClipRef() == c) return v; if (auto* r = f (*ch)) return r; } return nullptr; }; return f (*this); };
                                auto headOf = [this] (te::Track* t) -> Component* { std::function<Component* (Component&)> f = [&] (Component& p) -> Component* { for (auto* ch : p.getChildren()) { if (auto* h = dynamic_cast<TrackHeader*> (ch)) if (h->getTrack() == t) return h; if (auto* r = f (*ch)) return r; } return nullptr; }; return f (*this); };
                                auto& sel = project.getSelection();
                                auto nClips = [&sel] { return (int) sel.getItemsOfType<te::Clip>().size(); };
                                auto nTracks = [&sel] { return (int) sel.getItemsOfType<te::Track>().size(); };
                                auto has = [&sel] (te::Selectable* x) { return x != nullptr && sel.isSelected (x); };
                                int fails = 0;
                                auto expect = [&fails] (bool ok, const String& what) { std::cout << "FINDER " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++fails; };
                                auto press = [&] (Component* c, ModifierKeys m) { if (c != nullptr) click (c, m); };
                                auto cmdK = ModifierKeys (ModifierKeys::commandModifier), shK = ModifierKeys (ModifierKeys::shiftModifier);
                                press (viewOf (clipAt (3, 2)), {});
                                expect (nClips() == 1 && has (clipAt (3, 2)), "click: only that clip (" + String (nClips()) + ")");
                                press (viewOf (clipAt (5, 4)), shK);
                                expect (nClips() == 9 && has (clipAt (4, 3)) && ! has (clipAt (4, 5)), "Shift + click: tracks 3-5 x clips 2-4 = 9 (" + String (nClips()) + ")");
                                press (viewOf (clipAt (10, 0)), cmdK);
                                expect (nClips() == 10 && has (clipAt (10, 0)), "Cmd + click: one more, the rest stays = 10 (" + String (nClips()) + ")");
                                press (viewOf (clipAt (10, 2)), shK);
                                expect (nClips() == 12 && has (clipAt (10, 1)) && has (clipAt (4, 3)), "Shift + click after Cmd: the kept 9 + clips 0-2 = 12 (" + String (nClips()) + ")");
                                press (viewOf (clipAt (10, 1)), cmdK);
                                expect (nClips() == 11 && ! has (clipAt (10, 1)), "Cmd + click on a selected clip: out = 11 (" + String (nClips()) + ")");
                                press (viewOf (clipAt (3, 2)), {});
                                commands.invokeDirectly (Cmd::nextClip, false);
                                expect (nClips() == 1 && has (clipAt (3, 3)), "Right: the next clip, only it");
                                commands.invokeDirectly (Cmd::extendRight, false); commands.invokeDirectly (Cmd::extendRight, false);
                                expect (nClips() == 3 && has (clipAt (3, 5)), "Shift + Right twice: 3 clips (" + String (nClips()) + ")");
                                commands.invokeDirectly (Cmd::extendLeft, false);
                                expect (nClips() == 2 && ! has (clipAt (3, 5)), "Shift + Left: back to 2 (" + String (nClips()) + ")");
                                commands.invokeDirectly (Cmd::extendDown, false);
                                expect (nClips() == 4 && has (clipAt (4, 4)), "Shift + Down: the track below joins the range = 4 (" + String (nClips()) + ")");
                                commands.invokeDirectly (Cmd::prevClip, false);
                                expect (nClips() == 1, "Left after a range: one clip (" + String (nClips()) + ")");
                                commands.invokeDirectly (Cmd::nextTrack, false);
                                expect (nClips() == 1 && project.selectedTrack.get() == trk (5), "Down: the nearest clip on the track below");
                                press (headOf (trk (2)), {});
                                expect (nTracks() == 1 && nClips() == 0 && project.selectedTrack.get() == trk (2), "track click: only it, no clips");
                                press (headOf (trk (6)), shK);
                                expect (nTracks() == 5 && has (trk (4)), "Shift + click on tracks: 2-6 = 5 (" + String (nTracks()) + ")");
                                press (headOf (trk (9)), cmdK);
                                expect (nTracks() == 6 && has (trk (9)) && ! has (trk (8)), "Cmd + click on a track: 6 (" + String (nTracks()) + ")");
                                press (headOf (trk (9)), cmdK);
                                expect (nTracks() == 5 && ! has (trk (9)), "Cmd + click again: out (" + String (nTracks()) + ")");
                                press (headOf (trk (10)), {});
                                commands.invokeDirectly (Cmd::nextTrack, false);
                                expect (nTracks() == 1 && project.selectedTrack.get() == trk (11), "Down on tracks: the next, only it");
                                commands.invokeDirectly (Cmd::extendDown, false); commands.invokeDirectly (Cmd::extendDown, false);
                                expect (nTracks() == 3 && has (trk (13)), "Shift + Down twice: 3 tracks (" + String (nTracks()) + ")");
                                commands.invokeDirectly (Cmd::extendUp, false);
                                expect (nTracks() == 2 && ! has (trk (13)) && project.selectedTrack.get() == trk (12), "Shift + Up: back to 2 (" + String (nTracks()) + ")");
                                // notes in the piano roll: Shift + Right / Left grow and shrink the selection note by note
                                if (auto* mc = dynamic_cast<te::MidiClip*> (clipAt (3, 0)))
                                {
                                    piano.setClip (mc);
                                    auto key = [this] (int code) { piano.keyPressed (KeyPress (code, ModifierKeys::shiftModifier, 0)); };
                                    key (KeyPress::rightKey);
                                    expect (piano.numSelectedNotes() == 1, "notes: Shift + Right with none selected - the first note");
                                    key (KeyPress::rightKey); key (KeyPress::rightKey);
                                    expect (piano.numSelectedNotes() == 3, "notes: Shift + Right twice more = 3 (" + String (piano.numSelectedNotes()) + ")");
                                    key (KeyPress::leftKey);
                                    expect (piano.numSelectedNotes() == 2, "notes: Shift + Left = 2 (" + String (piano.numSelectedNotes()) + ")");
                                    expect (mc->getSequence().getNotes().size() == 24, "notes: none moved or lost");
                                }
                                std::cout << "FINDER failed=" << fails << std::endl;
                                std::cout << "SELPERF DONE" << std::endl;
                                return;
                            }
                            const int k = i % 2;
                            auto& list = k == 0 ? cv : hv;
                            if (list.empty()) { (*step) (i + 1); return; }
                            auto* c = list[(size_t) ((i * 7) % (int) list.size())];
                            auto t0 = Time::getMillisecondCounterHiRes();
                            click (c, {});
                            auto t1 = Time::getMillisecondCounterHiRes();
                            MessageManager::callAsync ([this, st, step, i, k, t0, t1]
                            {
                                auto t2 = Time::getMillisecondCounterHiRes();
                                if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
                                auto t3 = Time::getMillisecondCounterHiRes();
                                if (i >= 4) { auto& s = (*st)[(size_t) k]; s.click += t1 - t0; s.msgs += t2 - t1; s.paint += t3 - t2; ++s.n; }
                                // what is drawn = what is selected, on every clip and header in the window's view
                                int wrong = 0, lit = 0;
                                std::function<void (Component&)> chk = [&] (Component& c)
                                {
                                    for (auto* ch : c.getChildren())
                                    {
                                        const bool onScreen = ch->isShowing() && getScreenBounds().contains (ch->getScreenBounds().getCentre())
                                                              && ch->getParentComponent() != nullptr && ch->getParentComponent()->getScreenBounds().contains (ch->getScreenBounds().getCentre());
                                        if (auto* cvw = dynamic_cast<ClipView*> (ch)) { if (onScreen) { if (cvw->shownSel != cvw->wantSel()) { ++wrong; std::cout << "SELPERF   clip " << cvw->getClipRef().getName() << " on " << (cvw->getClipRef().getTrack() ? cvw->getClipRef().getTrack()->getName() : String()) << " shown " << (int) cvw->shownSel << " cached " << (int) (cvw->getCachedComponentImage() != nullptr) << std::endl; } if (cvw->shownSel) ++lit; } }
                                        else if (auto* h = dynamic_cast<TrackHeader*> (ch)) { if (onScreen) { if (h->shownSel != h->wantSel()) { ++wrong; std::cout << "SELPERF   header " << h->getTrack()->getName() << " shown " << (int) h->shownSel << std::endl; } if (h->shownSel) ++lit; } }
                                        chk (*ch);
                                    }
                                };
                                chk (*this);
                                if (wrong > 0) std::cout << "SELPERF WRONG after click " << i << ": " << wrong << " drawn differently from the selection" << std::endl;
                                if (wrong > 0) Timer::callAfterDelay (40, [this, chk, i]
                                {
                                    if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
                                    int w2 = 0;
                                    std::function<void (Component&)> c2 = [&] (Component& c)
                                    {
                                        for (auto* ch : c.getChildren())
                                        {
                                            if (auto* cvw = dynamic_cast<ClipView*> (ch)) { if (ch->isShowing() && cvw->shownSel != cvw->wantSel() && getScreenBounds().contains (ch->getScreenBounds().getCentre())) ++w2; }
                                            else if (auto* h = dynamic_cast<TrackHeader*> (ch)) { if (ch->isShowing() && h->shownSel != h->wantSel() && getScreenBounds().contains (ch->getScreenBounds().getCentre())) ++w2; }
                                            c2 (*ch);
                                        }
                                    };
                                    c2 (*this);
                                    std::cout << "SELPERF   40 ms later: " << w2 << " still different" << std::endl;
                                });
                                if (i == 59) std::cout << "SELPERF last click: " << lit << " lit on screen" << std::endl;
                                Timer::callAfterDelay (60, [step, i] { (*step) (i + 1); });
                            });
                        };
                        (*step) (0);
                    });
                });
                if (shot.contains ("zoomperf")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_long.wav");
                    if (! f.existsAsFile())
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 2, 16, {}, 0));
                        AudioBuffer<float> b (2, 44100 * 180);
                        for (int i = 0; i < b.getNumSamples(); ++i) { auto v = 0.4f * (float) std::sin (i * 0.02) * (float) std::sin (i * 0.00003); b.setSample (0, i, v); b.setSample (1, i, v); }
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                    t->insertWaveClip ("long", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (180.0) }, {} }, false);
                    Timer::callAfterDelay (3000, [this]
                    {
                        for (double pps : { 50.0, 500.0, 2000.0, 20000.0, 80000.0, 8.0 })
                        {
                            arrange.view.pxPerSec = pps; arrange.view.startSec = 60.0; arrange.view.changed();
                            arrange.resized();
                            auto t0 = Time::getMillisecondCounterHiRes();
                            for (int i = 0; i < 5; ++i) arrange.createComponentSnapshot (arrange.getLocalBounds());
                            std::cout << "ZOOMPERF " << pps << " px/s: " << String ((Time::getMillisecondCounterHiRes() - t0) / 5.0, 1) << " ms per frame" << std::endl;
                        }
                    });
                });
                // big-session timings: 60 tracks (audio, MIDI, automation), the arrange at four zooms, the mixer,
                // scrolling, idle CPU of the UI
                if (shot.contains ("bigperf")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false;      // (nested message loops below must not start it again)
                    if (ran) return;
                    ran = true;
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_long.wav");
                    if (! f.existsAsFile())
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 2, 16, {}, 0));
                        AudioBuffer<float> b (2, 44100 * 180);
                        for (int i = 0; i < b.getNumSamples(); ++i) { auto v = 0.4f * (float) std::sin (i * 0.02) * (float) std::sin (i * 0.00003); b.setSample (0, i, v); b.setSample (1, i, v); }
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    for (int k = 0; k < 60; ++k)
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        t->setName ("Track " + String (k + 1));
                        if (k % 2 == 0)
                            for (int c = 0; c < 6; ++c)
                                t->insertWaveClip ("a", f, { { te::TimePosition::fromSeconds (c * 30.0), te::TimeDuration::fromSeconds (28.0) }, te::TimeDuration::fromSeconds (c * 2.0) }, false);
                        else if (auto mc = t->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (180.0) }, nullptr))
                            for (int n = 0; n < 1200; ++n) mc->getSequence().addNote (40 + (n * 7) % 40, te::BeatPosition::fromBeats (n * 0.25), te::BeatDuration::fromBeats (0.2), 90, 0, nullptr);
                        if (k % 5 == 0)
                            if (auto vp = t->getVolumePlugin())
                            {
                                auto& curve = vp->volParam->getCurve();
                                for (int pt = 0; pt < 200; ++pt) curve.addPoint (te::TimePosition::fromSeconds (pt * 0.9), (float) (0.5 + 0.3 * std::sin (pt * 0.3)), 0.0f, nullptr);
                                t->state.setProperty ("maxAutoShown", true, nullptr);
                            }
                    }
                    Timer::callAfterDelay (4000, [this]
                    {
                        static bool ran2 = false;
                        if (ran2) return;
                        ran2 = true;
                        if (SystemStats::getEnvironmentVariable ("BIGPERF_ADDLOOP", {}).isNotEmpty())
                        {
                            // for a profiler: add / remove a track over and over
                            auto& ed = project.getEdit();
                            for (int i = 0; i < 40; ++i)
                            {
                                auto t = ed.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (ed), nullptr);
                                MessageManager::getInstance()->runDispatchLoopUntil (5);
                                ed.deleteTrack (t.get());
                                MessageManager::getInstance()->runDispatchLoopUntil (5);
                            }
                            std::cout << "ADDLOOP done" << std::endl;
                            JUCEApplication::getInstance()->quit();
                            return;
                        }
                        auto timeIt = [] (const char* what, std::function<void()> fn, int n = 5)
                        {
                            fn();   // warm
                            auto t0 = Time::getMillisecondCounterHiRes();
                            for (int i = 0; i < n; ++i) fn();
                            std::cout << "BIGPERF " << what << ": " << String ((Time::getMillisecondCounterHiRes() - t0) / n, 1) << " ms" << std::endl;
                        };
                        for (double pps : { 2.0, 20.0, 200.0, 2000.0 })
                        {
                            arrange.view.pxPerSec = pps; arrange.view.startSec = 40.0; arrange.view.changed();
                            arrange.resized();
                            timeIt (("arrange frame at " + String (pps) + " px/s").toRawUTF8(), [this] { arrange.createComponentSnapshot (arrange.getLocalBounds()); });
                        }
                        arrange.view.pxPerSec = 40.0; arrange.view.changed(); arrange.resized();
                        timeIt ("scroll step (move + frame)", [this] { arrange.view.startSec += 0.5; arrange.view.changed(); arrange.createComponentSnapshot (arrange.getLocalBounds()); }, 20);
                        timeIt ("mixer frame", [this] { mixer.setBounds (0, 0, 1600, 900); mixer.createComponentSnapshot (mixer.getLocalBounds()); });
                        timeIt ("add a track (all views follow)", [this]
                        {
                            auto& ed = project.getEdit();
                            auto t = ed.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (ed), nullptr);
                            MessageManager::getInstance()->runDispatchLoopUntil (30);
                            ed.deleteTrack (t.get());
                            MessageManager::getInstance()->runDispatchLoopUntil (30);
                        }, 3);
                        // a plugin on one track while the mixer is open: only that strip should change
                        {
                            std::optional<PluginChoice> eq;
                            for (auto& c : PluginChoice::all (project.engine, false)) if (c.name == "MS EQ") eq = c;
                            auto tracks = te::getAudioTracks (project.getEdit());
                            if (eq && tracks.size() > 3)
                            {
                                if (! mixer.isVisible()) toggleMixer();
                                MessageManager::getInstance()->runDispatchLoopUntil (300);
                                timeIt ("add + remove a plugin, mixer open", [this, &eq, &tracks]
                                {
                                    auto& ed = project.getEdit();
                                    auto t0 = Time::getMillisecondCounterHiRes();
                                    TrackHelpers::addPluginToTrack (ed, tracks[3], *eq, 1, false);
                                    MessageManager::getInstance()->runDispatchLoopUntil (40);
                                    for (auto* p : tracks[3]->pluginList) if (p->getName().contains ("Equaliser")) { p->deleteFromParent(); break; }
                                    MessageManager::getInstance()->runDispatchLoopUntil (40);
                                    std::cout << "  (" << String (Time::getMillisecondCounterHiRes() - t0 - 80.0, 1) << " ms of work)" << std::endl;
                                }, 3);
                            }
                        }
                        timeIt ("save the project", [this] { project.save(); }, 3);
                        // idle: what the UI thread does with nothing happening (timers, meters)
                        auto cpu0 = std::clock();
                        auto w0 = Time::getMillisecondCounterHiRes();
                        MessageManager::getInstance()->runDispatchLoopUntil (1000 * jmax (3, SystemStats::getEnvironmentVariable ("BIGPERF_IDLE", "3").getIntValue()));
                        auto cpuMs = (double) (std::clock() - cpu0) * 1000.0 / CLOCKS_PER_SEC, wallMs = Time::getMillisecondCounterHiRes() - w0;
                        std::cout << "BIGPERF idle process CPU: " << String (100.0 * cpuMs / wallMs, 1) << " % of one core" << std::endl;
                        JUCEApplication::getInstance()->quit();
                    });
                });
                // (300, 2026-11-11) the same test as the reference DAW study (docs/daw_study/reaper.md A13): 64 tracks,
                // each a mono noise clip (-20 dBFS rms, 120 s) and 4 plug-ins (our EQ and compressor, the built-in
                // delay and compressor), master at -60 dB; 6 s stopped, then 12 s playing; the audio callback load
                // (device CPU meter) and the process CPU (all threads; % of one core and of all cores) - to stdout
                // and perf.log ("AUDIOPERF ..."), then quit. AUDIOPERF_TRACKS changes the track count.
                // (302) Window > Performance open (for a screenshot of it)
                if (shot.contains ("perfwin")) Timer::callAfterDelay (2000, [this] { commands.invokeDirectly (Cmd::performanceWin, false); });
                if (shot.contains ("audioperf")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false;
                    if (ran) return;
                    ran = true;
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_noise120.wav");
                    if (! f.existsAsFile())
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 48000, 1, 24, {}, 0));
                        AudioBuffer<float> b (1, 48000 * 120);
                        Random rnd (1);
                        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.1f * 1.7320508f * (2.0f * rnd.nextFloat() - 1.0f)); // uniform, -20 dBFS rms
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    const int nTracks = jmax (1, SystemStats::getEnvironmentVariable ("AUDIOPERF_TRACKS", "64").getIntValue());
                    // (0.1.3) AUDIOPERF_FOLLOW=0: the view does not scroll with the playhead (not saved) - drops came
                    // 8-9 s into playback in every run that had them; this tells whether the arrange scrolling (64
                    // waveforms drawn again, reading the same audio file) is behind them
                    if (SystemStats::getEnvironmentVariable ("AUDIOPERF_FOLLOW", "1") == "0") arrange.view.autoScroll = false;
                    int nPlugins = 0;
                    for (int k = 0; k < nTracks; ++k)
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        t->setName ("h" + String (k + 1).paddedLeft ('0', 2));
                        t->insertWaveClip ("noise", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (120.0) }, te::TimeDuration() }, false);
                        for (auto& ty : StringArray { ChannelEQPlugin::xmlTypeName, MaxCompPlugin::xmlTypeName, te::DelayPlugin::xmlTypeName, te::CompressorPlugin::xmlTypeName })
                            if (auto pl = e.getPluginCache().createNewPlugin (ty, {}))
                            { t->pluginList.insertPlugin (pl, -1, nullptr); ++nPlugins; }
                    }
                    if (auto vp = e.getMasterVolumePlugin()) vp->setVolumeDb (-60.0f);
                    Timer::callAfterDelay (4000, [this, nTracks, nPlugins] { MessageManager::callAsync ([this, nTracks, nPlugins]
                    {
                        auto& e = project.getEdit();
                        auto& dm = project.engine.getDeviceManager();
                        auto procMs = [] { rusage ru {}; getrusage (RUSAGE_SELF, &ru);
                                           return (ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000.0 + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000.0; };
                        const int cores = jmax (1, SystemStats::getNumCpus());
                        auto measure = [&] (const char* what, double secs)
                        {
                            const double c0 = procMs(), w0 = Time::getMillisecondCounterHiRes();
                            const int gated0 = Project::pluginsGatedSoFar();
                            double loadSum = 0, loadMax = 0; int n = 0;
                            const double end = w0 + secs * 1000.0;
                            while (Time::getMillisecondCounterHiRes() < end)
                            {
                                MessageManager::getInstance()->runDispatchLoopUntil (100);
                                const double l = dm.getCpuUsage(); loadSum += l; loadMax = jmax (loadMax, l); ++n;
                            }
                            const double cpu = procMs() - c0, wall = Time::getMillisecondCounterHiRes() - w0;
                            auto* dev = dm.deviceManager.getCurrentAudioDevice();
                            String line = String ("AUDIOPERF ") + what + ": " + String (nTracks) + " tracks, " + String (nPlugins) + " plug-ins; audio callback load avg "
                                          + String (100.0 * loadSum / jmax (1, n), 1) + " %, max " + String (100.0 * loadMax, 1) + " %; process CPU "
                                          + String (100.0 * cpu / wall, 1) + " % of one core = " + String (100.0 * cpu / wall / cores, 1) + " % of " + String (cores)
                                          + " cores; " + (dev != nullptr ? String ((int) dev->getCurrentSampleRate()) + " Hz, buffer " + String (dev->getCurrentBufferSizeSamples()) : String ("no device"))
                                          + ", xruns " + String (dev != nullptr ? dev->getXRunCount() : -1);
                            line << ", workgroup " << SystemStats::getEnvironmentVariable ("AUDIOPERF_WORKGROUP", "1")
                                 << ", follow playhead " << (arrange.view.autoScroll ? "on" : "off")
                                 << ", audio threads " << project.engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio()
                                 << ", plug-in calls rested per block " << String ((double) (Project::pluginsGatedSoFar() - gated0) / jmax (1.0, wall / 1000.0 * (dev != nullptr ? dev->getCurrentSampleRate() / jmax (1, dev->getCurrentBufferSizeSamples()) : 1.0)), 1);
                            std::cout << line << std::endl;
                            PerfLog::write (line);
                        };
                        measure ("stopped", 6.0);
                        e.getTransport().setPosition (te::TimePosition());
                        project.wakeForPlay();
                        e.getTransport().play (false);
                        // (2026-11-14) wait until it really plays (the graph is rebuilt after the wake) and 1 s more, then
                        // measure; the 2026-11-13 23:51 run measured "playing" while the transport had not started
                        // (audio threads 2, plug-ins resting, no PLAY start in perf.log)
                        {
                            const double until = Time::getMillisecondCounterHiRes() + 5000.0;
                            while (! e.getTransport().isPlaying() && Time::getMillisecondCounterHiRes() < until)
                            {
                                if (! e.getTransport().isPlaying()) e.getTransport().play (false);
                                MessageManager::getInstance()->runDispatchLoopUntil (100);
                            }
                            MessageManager::getInstance()->runDispatchLoopUntil (1000);
                            PerfLog::write (String ("AUDIOPERF transport ") + (e.getTransport().isPlaying() ? "playing" : "NOT PLAYING - the playing figures are not valid")
                                            + "  audio threads " + String (e.engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio())
                                            + "  rt-workers " + String (tracktion::graph::realtimeWorkersUpgraded.load())
                                            + " ok / " + String (tracktion::graph::realtimeWorkersFailed.load()) + " failed");
                        }
                        measure ("playing", 12.0);
                        e.getTransport().stop (false, false);
                        JUCEApplication::getInstance()->quit();
                    }); });
                });
                // UI thread cost (291): a session of UIPERF_TRACKS tracks (default 24), then UIPERF_SECS seconds (default 8)
                // in each state - idle, a clip selected, the playhead moving 60 times a second, the mixer open - and
                // the main thread's own CPU time (clock_gettime THREAD_CPUTIME) and the process CPU time in each
                if (shot.contains ("uiperf")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false;
                    if (ran) return;
                    ran = true;
                    auto& e = project.getEdit();
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_long.wav");
                    if (! f.existsAsFile())
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100, 2, 16, {}, 0));
                        AudioBuffer<float> b (2, 44100 * 180);
                        for (int i = 0; i < b.getNumSamples(); ++i) { auto v = 0.4f * (float) std::sin (i * 0.02) * (float) std::sin (i * 0.00003); b.setSample (0, i, v); b.setSample (1, i, v); }
                        if (wr) wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    const int nTracks = jmax (1, SystemStats::getEnvironmentVariable ("UIPERF_TRACKS", "16").getIntValue());
                    for (int k = 0; k < nTracks; ++k)
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        t->setName ("Track " + String (k + 1));
                        if (k % 2 == 0)
                            for (int c = 0; c < 6; ++c)
                                t->insertWaveClip ("a", f, { { te::TimePosition::fromSeconds (c * 30.0), te::TimeDuration::fromSeconds (28.0) }, te::TimeDuration::fromSeconds (c * 2.0) }, false);
                        else if (auto mc = t->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (180.0) }, nullptr))
                            for (int n = 0; n < 400; ++n) mc->getSequence().addNote (40 + (n * 7) % 40, te::BeatPosition::fromBeats (n * 0.25), te::BeatDuration::fromBeats (0.2), 90, 0, nullptr);
                        // our own plug-ins: an EQ and a compressor on every track, a reverb / Glow on every 4th
                        StringArray types { ChannelEQPlugin::xmlTypeName, MaxCompPlugin::xmlTypeName };
                        if (k % 4 == 0) types.add (MaxVerbPlugin::xmlTypeName);
                        if (k % 4 == 1) types.add (MaxGlowPlugin::xmlTypeName);
                        for (auto& ty : types)
                            if (auto pl = e.getPluginCache().createNewPlugin (ty, {}))
                                t->pluginList.insertPlugin (pl, -1, nullptr);
                    }
                    // (posted: a timer's lambda would be deleted under the nested message loops below)
                    Timer::callAfterDelay (5000, [this] { MessageManager::callAsync ([this]
                    {
                        const int secs = jmax (2, SystemStats::getEnvironmentVariable ("UIPERF_SECS", "8").getIntValue());
                        auto threadMs = [] { timespec ts {}; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1.0e6; };
                        // late frames counted as PerfLog does: a 20 Hz tick, late = more than 60 ms after the previous one
                        struct Ticks : public Timer
                        {
                            double prev = 0, longest = 0; int n = 0, late = 0;
                            void timerCallback() override
                            {
                                const double now = Time::getMillisecondCounterHiRes();
                                if (prev > 0) { const double g = now - prev; ++n; if (g > 60) ++late; longest = jmax (longest, g); }
                                prev = now;
                            }
                        };
                        // who paints: a listener on every component (JUCE's componentPainted diagnostics), per class:
                        // how many paints and the time in its own paint() / paintOverChildren()
                        struct PaintProf : public ComponentListener, public Timer
                        {
                            struct St { int n = 0; double ms = 0; int64 px = 0; };
                            std::map<String, St> by;
                            std::set<Component*> on;
                            ~PaintProf() override { stopTimer(); for (auto* c : on) c->removeComponentListener (this); }
                            void scan (Component& c) { if (on.insert (&c).second) c.addComponentListener (this); for (auto* ch : c.getChildren()) scan (*ch); }
                            void timerCallback() override { for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i) if (auto* c = Desktop::getInstance().getComponent (i)) scan (*c); }
                            static String nameOf (Component& c)
                            {
                                String n = typeid (c).name();
                               #if defined (__GNUC__)
                                int st = 0; if (char* d = abi::__cxa_demangle (typeid (c).name(), nullptr, nullptr, &st)) { n = d; std::free (d); }
                               #endif
                                return n;
                            }
                            void componentPainted (Component& c, const ComponentPaintDiagnostics& d) override
                            {
                                auto& s = by[nameOf (c)];
                                ++s.n; s.px += (int64) c.getWidth() * c.getHeight();
                                s.ms += d.paintDuration.get<std::chrono::duration<double, std::milli>>() + d.paintOverChildrenDuration.get<std::chrono::duration<double, std::milli>>();
                            }
                            void componentBeingDeleted (Component& c) override { on.erase (&c); }
                            void report (double secs)
                            {
                                std::vector<std::pair<String, St>> v (by.begin(), by.end());
                                std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.second.ms > b.second.ms; });
                                double total = 0; int64 paints = 0; for (auto& x : v) { total += x.second.ms; paints += x.second.n; }
                                std::cout << "UIPERF   paint: " << String (total / secs, 1) << " ms a second in paint(), " << String ((double) paints / secs, 0) << " paints a second" << std::endl;
                                for (size_t i = 0; i < jmin ((size_t) 12, v.size()); ++i)
                                    std::cout << "UIPERF     " << v[i].first.substring (0, 60) << ": " << String (v[i].second.n / secs, 1) << " /s, "
                                              << String (v[i].second.ms / secs, 2) << " ms/s" << std::endl;
                            }
                        };
                        // what changes in the project's tree (every listener of it runs on each change)
                        struct TreeProf : public ValueTree::Listener
                        {
                            ValueTree root; std::map<String, int> by; int total = 0;
                            explicit TreeProf (ValueTree r) : root (r) { root.addListener (this); }
                            ~TreeProf() override { root.removeListener (this); }
                            void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override { ++total; ++by[v.getType().toString() + "." + id.toString()]; }
                            void report (double secs)
                            {
                                std::vector<std::pair<String, int>> v (by.begin(), by.end());
                                std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.second > b.second; });
                                std::cout << "UIPERF   tree: " << String (total / secs, 1) << " property changes a second" << std::endl;
                                for (size_t i = 0; i < jmin ((size_t) 6, v.size()); ++i) std::cout << "UIPERF     " << v[i].first << ": " << String (v[i].second / secs, 1) << " /s" << std::endl;
                            }
                        };
                        auto phase = [&] (const char* what)
                        {
                            MessageManager::getInstance()->runDispatchLoopUntil (800);      // (let the change settle)
                            const double t0 = threadMs(), w0 = Time::getMillisecondCounterHiRes();
                            const auto c0 = std::clock();
                            Ticks ticks;
                            ticks.startTimer (50);
                            TreeProf treeProf (project.getEdit().state);
                            PaintProf prof;
                            prof.timerCallback(); prof.startTimer (500);
                            std::cout << "UIPERF begin " << what << std::endl;
                            MessageManager::getInstance()->runDispatchLoopUntil (1000 * secs);
                            ticks.stopTimer();
                            const double wall = Time::getMillisecondCounterHiRes() - w0;
                            const double main = threadMs() - t0, proc = (double) (std::clock() - c0) * 1000.0 / CLOCKS_PER_SEC;
                            std::cout << "UIPERF " << what << ": main thread " << String (100.0 * main / wall, 1) << " % of a core, process "
                                      << String (100.0 * proc / wall, 1) << " %, 20 Hz ticks " << ticks.n << " (late > 60 ms: " << ticks.late
                                      << ", longest " << (int) ticks.longest << " ms)" << std::endl;
                            prof.report (wall / 1000.0);
                            treeProf.report (wall / 1000.0);
                        };
                        phase ("idle");
                        te::Clip* first = nullptr;
                        for (auto t : te::getAudioTracks (project.getEdit())) if (first == nullptr && ! t->getClips().isEmpty()) first = t->getClips().getFirst();
                        if (first != nullptr) project.getSelection().selectOnly (first);
                        phase ("a clip selected");
                        project.getSelection().deselectAll();
                        struct Mover : public Timer { std::function<void()> f; void timerCallback() override { f(); } };
                        static Mover mover;
                        mover.f = [this] { auto& tr = project.getEdit().getTransport(); tr.setPosition (tr.getPosition() + te::TimeDuration::fromSeconds (1.0 / 60.0)); };
                        mover.startTimerHz (60);
                        phase ("playhead moving 60 Hz");
                        mover.stopTimer();
                        toggleMixer();
                        phase ("mixer open");
                        toggleMixer();
                        auto& tr = project.getEdit().getTransport();
                        tr.setPosition (te::TimePosition());
                        top.togglePlay();
                        MessageManager::getInstance()->runDispatchLoopUntil (500);
                        std::cout << "UIPERF transport playing " << (int) tr.isPlaying() << " at " << tr.getPosition().inSeconds() << " s" << std::endl;
                        phase ("playing");
                        if (first != nullptr) project.getSelection().selectOnly (first);
                        phase ("playing, a clip selected");
                        project.getSelection().deselectAll();
                        toggleMixer();
                        phase ("playing, mixer open");
                        toggleMixer();
                        // the meters moving (no audio device here: a level made up in LevelMeter / TrackHeader)
                        LevelMeter::debugDb = -10.0f; TrackHeader::debugGlow = -0.8f;
                        phase ("playing, meters moving");
                        toggleMixer();
                        phase ("playing, meters moving, mixer open");
                        toggleMixer();
                        LevelMeter::debugDb = -100.0f; TrackHeader::debugGlow = 0.0f;
                        std::cout << "UIPERF transport at " << tr.getPosition().inSeconds() << " s" << std::endl;
                        if (tr.isPlaying()) top.togglePlay();
                        // opening it again: the time, and how it splits (written to perf.log by openProject)
                        {
                            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("uiperf_open").getChildFile ("uiperf_open.maxs");
                            f.getParentDirectory().createDirectory();
                            project.saveAs (f);
                            MessageManager::getInstance()->runDispatchLoopUntil (500);
                            const auto t0 = Time::getMillisecondCounterHiRes();
                            project.openProject (f);
                            const auto t1 = Time::getMillisecondCounterHiRes();
                            const int loops = SystemStats::getEnvironmentVariable ("UIPERF_OPENLOOP", "0").getIntValue();   // (for a profiler)
                            if (loops > 0) std::cout << "UIPERF begin open loop" << std::endl;
                            for (int i = 0; i < loops; ++i) project.openProject (f);
                            MessageManager::getInstance()->runDispatchLoopUntil (1500);
                            std::cout << "UIPERF open again: " << String (t1 - t0, 0) << " ms in openProject (perf.log: "
                                      << StringArray::fromLines (PerfLog::file().loadFileAsString()).joinIntoString ("|").fromLastOccurrenceOf ("OPEN ", true, false).upToFirstOccurrenceOf ("|", false, false) << ")" << std::endl;
                        }
                        std::cout << "UIPERF DONE" << std::endl;
                        JUCEApplication::getInstance()->quit();
                    }); });
                });
                // the master loudness meter after long playing (291): one update() with 1 ... 60 minutes of programme
                // integrated (noise fed through LoudnessMeter::process, update() every 5 s of audio)
                if (shot.contains ("loudperf")) Timer::callAfterDelay (1500, []
                {
                    static bool ran = false;
                    if (ran) return;
                    ran = true;
                    auto& lm = LoudnessMeter::get();
                    lm.prepare (48000.0);
                    lm.reset();
                    Random rnd (7);
                    std::vector<float> l (4800), r (4800);
                    int minute = 0;
                    for (int sec5 = 1; sec5 <= 12 * 60; ++sec5)
                    {
                        for (int k = 0; k < 50; ++k)
                        {
                            const float g = 0.05f + 0.25f * (float) std::abs (std::sin (sec5 * 0.37 + k * 0.05));
                            for (size_t i = 0; i < l.size(); ++i) { l[i] = g * (rnd.nextFloat() * 2.0f - 1.0f); r[i] = g * (rnd.nextFloat() * 2.0f - 1.0f); }
                            lm.process (l.data(), r.data(), (int) l.size());
                        }
                        const auto t0 = Time::getMillisecondCounterHiRes();
                        lm.update();
                        const auto ms = Time::getMillisecondCounterHiRes() - t0;
                        if (sec5 % 12 == 0)
                        {
                            ++minute;
                            if (minute == 1 || minute == 10 || minute == 30 || minute == 60)
                                std::cout << "LOUDPERF " << minute << " min: update() " << String (ms, 3) << " ms, integrated " << String (lm.integrated, 2)
                                          << " LUFS, LRA " << String (lm.lra, 2) << " LU" << std::endl;
                        }
                    }
                    std::cout << "LOUDPERF DONE" << std::endl;
                    JUCEApplication::getInstance()->quit();
                });
                if (shot.contains ("cmdroute")) Timer::callAfterDelay (1500, [this]
                {
                    te::Plugin::Ptr pl;
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        for (auto p : t->pluginList.getPlugins()) if (pl == nullptr && dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr) pl = p;
                    if (pl == nullptr) { std::cout << "CMDROUTE no plugin" << std::endl; return; }
                    pl->showWindowExplicitly();
                    Timer::callAfterDelay (600, [this]
                    {
                        for (int i = 0; i < TopLevelWindow::getNumTopLevelWindows(); ++i)
                            if (auto* w = dynamic_cast<PluginWindow*> (TopLevelWindow::getTopLevelWindow (i))) { w->toFront (true); w->grabKeyboardFocus(); }
                        Timer::callAfterDelay (300, [this]
                        {
                            auto* a = TopLevelWindow::getActiveTopLevelWindow();
                            commands.invokeDirectly (Cmd::playStop, false);
                            std::cout << "CMDROUTE active " << (a ? a->getName() : String ("none")) << ", playing "
                                      << (project.getEdit().getTransport().isPlaying() ? 1 : 0) << std::endl;
                        });
                    });
                });
                if (shot.contains ("reopen")) Timer::callAfterDelay (1500, [this, shot]
                {
                    // open a plugin window, close it, open it again: it must show each time
                    auto tracks = te::getAudioTracks (project.getEdit());
                    te::Plugin::Ptr pl;
                    if (shot.contains ("bridged"))
                    {
                        BridgedVST3Format fmt;
                        OwnedArray<PluginDescription> found;
                        fmt.findAllTypesForFile (found, "test:gain");
                        project.engine.getPluginManager().knownPluginList.addType (*found[0]);
                        PluginChoice ch; ch.xmlType = te::ExternalPlugin::xmlTypeName; ch.desc = *found[0]; ch.name = found[0]->name;
                        pl = ch.create (project.getEdit());
                        tracks.getFirst()->pluginList.insertPlugin (pl, 0, nullptr);
                    }
                    for (auto t : tracks) for (auto p : t->pluginList.getPlugins()) if (pl == nullptr && dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr) pl = p;
                    if (pl == nullptr) { std::cout << "REOPEN no plugin" << std::endl; return; }
                    pl->showWindowExplicitly();
                    std::cout << "REOPEN 1 " << pl->getName() << " showing " << (pl->windowState->isWindowShowing() ? 1 : 0) << std::endl;
                    Timer::callAfterDelay (700, [pl]
                    {
                        pl->windowState->closeWindowExplicitly();
                        std::cout << "REOPEN 2 closed, showing " << (pl->windowState->isWindowShowing() ? 1 : 0) << std::endl;
                        Timer::callAfterDelay (700, [pl]
                        {
                            pl->showWindowExplicitly();
                            std::cout << "REOPEN 3 reopened, showing " << (pl->windowState->isWindowShowing() ? 1 : 0)
                                      << " modal " << ModalComponentManager::getInstance()->getNumModalComponents() << std::endl;
                        });
                    });
                });
                if (shot.contains ("pluginwin")) Timer::callAfterDelay (1200, [this]
                {
                    BridgedVST3Format fmt;
                    OwnedArray<PluginDescription> found;
                    fmt.findAllTypesForFile (found, "test:gain");
                    if (found.isEmpty()) { std::cout << "PLUGINWIN no scan" << std::endl; return; }
                    project.engine.getPluginManager().knownPluginList.addType (*found[0]);
                    auto tracks = te::getAudioTracks (project.getEdit());
                    if (tracks.isEmpty()) return;
                    PluginChoice ch; ch.xmlType = te::ExternalPlugin::xmlTypeName; ch.desc = *found[0]; ch.name = found[0]->name;
                    if (auto pl = ch.create (project.getEdit()))
                    {
                        tracks.getFirst()->pluginList.insertPlugin (pl, 0, nullptr);
                        Timer::callAfterDelay (800, [pl] { pl->showWindowExplicitly(); });
                    }
                });
                // splitgap: does cutting a clip while it plays leave a gap? The engine is driven like a sound card (the hosted
                // device, 256-sample blocks at real-time pace on its own thread); a 1 kHz tone plays on a new track (every
                // other track muted); the clip is cut at the playhead at 1.5 s and 2.5 s; every 64 samples of the output are
                // checked for a drop.
                static bool splitGapDone = false; if (shot.contains ("splitgap") && ! splitGapDone && (splitGapDone = true)) Timer::callAfterDelay (1500, [this, shot]
                {
                    auto& e = project.getEdit();
                    auto& hdi = e.engine.getDeviceManager().getHostedAudioDeviceInterface();
                    te::HostedAudioDeviceInterface::Parameters hp; hp.sampleRate = 44100.0; hp.blockSize = 256; hp.inputChannels = 0; hp.outputChannels = 2;
                    hdi.initialise (hp);
                    hdi.prepareToPlay (44100.0, 256);
                    { auto& dmm = e.engine.getDeviceManager().deviceManager;
                      auto setup = dmm.getAudioDeviceSetup(); setup.outputDeviceName = "Hosted Device"; setup.inputDeviceName = {}; setup.sampleRate = 44100.0; setup.bufferSize = 256;
                      setup.useDefaultOutputChannels = true; setup.useDefaultInputChannels = false; setup.inputChannels.clear();
                      auto err = dmm.setAudioDeviceSetup (setup, true);
                      auto* dev = dmm.getCurrentAudioDevice();
                      std::cout << "SPLITGAP setup error '" << err << "' open " << (int) (dev && dev->isOpen()) << std::endl;
                      std::cout << "SPLITGAP device type " << dmm.getCurrentAudioDeviceType() << " device " << (dev ? dev->getName() : String ("none")) << " playing " << (int) (dev && dev->isPlaying()) << std::endl; }
                    Timer::callAfterDelay (1000, [this, &hdi, shot] { auto& e = project.getEdit();
                    auto dir = File ("/tmp/splitgap"); dir.createDirectory();
                    auto wav = dir.getChildFile ("tone.wav"); wav.deleteFile();
                    {
                        WavAudioFormat wf; std::unique_ptr<OutputStream> os (wav.createOutputStream());
                        std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (os.get(), 44100.0, 1, 24, {}, 0));
                        if (w != nullptr) os.release();
                        AudioBuffer<float> b (1, 44100 * 8);
                        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.25f * std::sin (MathConstants<float>::twoPi * 1000.0f * i / 44100.0f));
                        if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    for (auto t : te::getAudioTracks (e)) t->setMute (true);
                    auto src = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    src->setName ("Split gap");
                    auto toneClip = src->insertWaveClip ("tone", wav, { { te::TimePosition(), te::TimeDuration::fromSeconds (8.0) }, {} }, false);
                    if (shot.contains ("splitgapts") && toneClip != nullptr)
                    {
                        toneClip->setTimeStretchMode (te::TimeStretcher::defaultMode);      // as a dropped file gets it
                        std::cout << "SPLITGAP clip stretch mode " << (int) toneClip->getTimeStretchMode() << std::endl;
                    }
                    if (shot.contains ("splitgapfx"))
                    {
                        // a bridged plugin on the track (like every third-party plugin): it brings one block of latency
                        BridgedVST3Format fmt; OwnedArray<PluginDescription> found; fmt.findAllTypesForFile (found, "test:gain");
                        if (! found.isEmpty())
                        {
                            e.engine.getPluginManager().knownPluginList.addType (*found[0]);
                            PluginChoice ch; ch.xmlType = te::ExternalPlugin::xmlTypeName; ch.desc = *found[0]; ch.name = found[0]->name;
                            if (auto pl = ch.create (e)) { src->pluginList.insertPlugin (pl, 0, nullptr); std::cout << "SPLITGAP plugin " << pl->getName() << " latency " << pl->getLatencySeconds() * 1000.0 << " ms" << std::endl; }
                        }
                        else std::cout << "SPLITGAP no test plugin" << std::endl;
                    }
                    e.getTransport().freePlaybackContext(); e.getTransport().ensureContextAllocated (true);
                    e.getTransport().setPosition (te::TimePosition());
                    e.getTransport().play (false);
                    std::cout << "SPLITGAP playing " << (int) e.getTransport().isPlaying() << " context " << (int) (e.getCurrentPlaybackContext() != nullptr) << std::endl;
                    struct Rec { std::vector<float> data; std::atomic<int> n { 0 }; std::atomic<bool> stop { false }; };
                    auto rec = std::make_shared<Rec>(); rec->data.resize (44100 * 6);
                    std::thread ([rec, &hdi]
                    {
                        AudioBuffer<float> b (2, 256); MidiBuffer m;
                        auto next = std::chrono::steady_clock::now();
                        while (! rec->stop && rec->n + 256 <= (int) rec->data.size())
                        {
                            b.clear(); m.clear();
                            hdi.processBlock (b, m);
                            std::memcpy (rec->data.data() + rec->n.load(), b.getReadPointer (0), 256 * sizeof (float));
                            rec->n += 256;
                            next += std::chrono::microseconds (5805);
                            std::this_thread::sleep_until (next);
                        }
                    }).detach();
                    auto cut = [this, src] (const char* what)
                    {
                        auto pos = src->edit.getTransport().getPosition();
                        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_NOHOLD", {}).isEmpty()) SplitHold::begin (src->edit);   // (as the split command does)
                        for (auto c : Array<te::Clip*> (src->getClips()))
                            if (c->getPosition().time.contains (pos)) { src->splitClip (*c, pos); break; }
                        std::cout << "SPLITGAP " << what << " cut at " << pos.inSeconds() << " s" << std::endl;
                        Timer::callAfterDelay (300, [src]
                        {
                            String f; for (auto c : src->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) f << String (w->getPosition().getStart().inSeconds(), 3) << ": in " << String (w->getFadeIn().inSeconds() * 1000.0, 1) << " ms out " << String (w->getFadeOut().inSeconds() * 1000.0, 1) << " ms; ";
                            std::cout << "SPLITGAP realloc allowed " << (int) src->edit.getTransport().isAllowedToReallocate() << std::endl;
                            std::cout << "SPLITGAP fades " << f << " (autoFades " << (int) Prefs::flag ("edit.autoFades") << ")" << std::endl;
                        });
                    };
                    Timer::callAfterDelay (1500, [cut] { cut ("first"); });
                    Timer::callAfterDelay (2500, [cut] { cut ("second"); });
                    Timer::callAfterDelay (4800, [rec]
                    {
                        rec->stop = true;
                        const int n = rec->n;
                        String gaps; int found = 0, startedAt = -1;
                        for (int i = 0; i + 64 <= n; i += 64)
                        {
                            double e2 = 0; for (int k = 0; k < 64; ++k) e2 += (double) rec->data[(size_t) (i + k)] * rec->data[(size_t) (i + k)];
                            const bool loud = std::sqrt (e2 / 64.0) > 0.02;
                            if (startedAt < 0) { if (loud) startedAt = i; continue; }
                            if (! loud && i + 64 < n - 2048) { gaps << String (i / 44100.0, 3) << " s; "; ++found; }
                        }
                        double pk = 0; for (int i = 0; i < n; ++i) pk = jmax (pk, (double) std::abs (rec->data[(size_t) i]));
                        // a pure tone obeys x[n+1] = 2 cos(w) x[n] - x[n-1]; a jump, a skip or a hole breaks it
                        {
                            const double c2 = 2.0 * std::cos (MathConstants<double>::twoPi * 1000.0 / 44100.0);
                            String jumps; int nj = 0; double lastT = -1;
                            for (int i = 1; i + 1 < n - 2048; ++i)
                            {
                                const double r = rec->data[(size_t) i + 1] - c2 * rec->data[(size_t) i] + rec->data[(size_t) i - 1];
                                if (std::abs (r) > 0.01 && rec->data[(size_t) i - 1] != 0.0f)
                                {
                                    const double t = i / 44100.0;
                                    if (t - lastT > 0.01) { jumps << String (t, 4) << " s (" << String (r, 3) << "); "; ++nj; }
                                    lastT = t;
                                }
                            }
                            if (auto os = File ("/tmp/splitgap/out.f32").createOutputStream()) { os->setPosition (0); os->truncate(); os->write (rec->data.data(), (size_t) n * sizeof (float)); }
                            std::cout << "SPLITGAP breaks in the tone: " << nj << " at " << jumps << std::endl;
                        }
                        std::cout << "SPLITGAP peak " << pk << std::endl;
                        std::cout << "SPLITGAP recorded " << String (n / 44100.0, 2) << " s, sound from " << String (startedAt / 44100.0, 3) << " s, quiet 64-sample pieces: " << found << " at " << gaps << std::endl;
                        std::cout << "SPLITGAP DONE" << std::endl;
                    });
                    });
                });
                // idletest: an empty track goes to sleep (stopped transport), wakes when a clip lands on it
                static bool idleDone = false; if (shot.contains ("idletest") && ! idleDone && (idleDone = true)) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->setName ("Idle test");
                    Timer::callAfterDelay (1500, [this, t]
                    {
                        std::cout << "IDLETEST empty: processing " << (int) t->isProcessing (false) << " sleeping tracks " << project.sleepingTracks() << std::endl;
                        auto wav = File ("/tmp/splitgap/tone.wav");
                        t->insertWaveClip ("tone", wav, { { te::TimePosition(), te::TimeDuration::fromSeconds (2.0) }, {} }, false);
                        Timer::callAfterDelay (300, [this, t]
                        {
                            std::cout << "IDLETEST with a clip: processing " << (int) t->isProcessing (false) << " sleeping tracks " << project.sleepingTracks() << std::endl;
                            std::cout << "IDLETEST DONE" << std::endl;
                        });
                    });
                });
                static bool dragDone = false; if (shot.contains ("dragtest") && ! dragDone && (dragDone = true)) Timer::callAfterDelay (1500, [this] { arrange.debugDragTest(); });
                // pluginwNNN: the plugin window made NNN px wide (the compact header), at the top left
                if (shot.contains ("pluginw")) Timer::callAfterDelay (2600, [shot]
                {
                    const int w = shot.fromFirstOccurrenceOf ("pluginw", false, false).getIntValue();
                    for (int i = 0; i < TopLevelWindow::getNumTopLevelWindows(); ++i)
                        if (auto* pw = dynamic_cast<PluginWindow*> (TopLevelWindow::getTopLevelWindow (i)))
                        {
                            pw->setTopLeftPosition (40, 60);
                            if (w > 0) pw->setSize (w, pw->getHeight());
                            if (auto* fr = pw->getContentComponent()) std::cout << "PLUGINW " << w << " frame " << fr->getWidth() << std::endl;
                            pw->toFront (false);
                        }
                });
                if (shot.contains ("undohist")) Timer::callAfterDelay (900, [this]
                {
                    auto& um = project.getEdit().getUndoManager();
                    if (auto tracks = te::getAudioTracks (project.getEdit()); ! tracks.isEmpty())
                        for (auto n : { "Rename track", "Move clip", "Volume", "Add plugin", "Split" }) { um.beginNewTransaction (n); tracks.getFirst()->setName (n); }
                    um.undo(); um.undo();
                    commands.invokeDirectly (Cmd::undoHistory, false);
                });
                if (shot.contains ("tbtest")) Timer::callAfterDelay (900, [this]
                {
                    if (! toolbarVisible) commands.invokeDirectly (Cmd::toggleToolbar, false);
                    Array<CommandID> all;
                    for (int i = 0; i < commands.getNumCommands(); ++i) if (auto* ci = commands.getCommandForIndex (i)) all.add (ci->commandID);
                    std::cout << "TB commands " << all.size() << std::endl;
                    toolbar->save (all); toolbar->setItems (all);
                    toolbar->customize();
                    top.showCustomizePanel();
                    for (auto& it : ControlBar::items()) { ControlBar::set (it.id, false); top.resized(); top.lcd.resized(); }
                    for (auto& it : ControlBar::items()) { ControlBar::set (it.id, true); top.resized(); top.lcd.resized(); }
                    std::cout << "TB OK" << std::endl;
                });
                if (shot.contains ("aitest"))
                    for (auto f : File ("/tmp/mshome/ai").findChildFiles (File::findFiles, false, "*.wav"))
                    {
                        AI::Features x; AI::listen (project.engine, f, x);
                        auto r = AI::decide (x);
                        std::cout << "AI " << f.getFileName() << " -> " << r.kind << " (" << r.why << ")  act " << x.activeSec << " low " << x.low << " lm " << x.lowMid
                                  << " hi " << x.high << " on " << x.onsetRate << " v " << x.voiced << " pm " << x.medianMidi << " rng " << x.rangeSemis << " gl " << x.glide
                                  << " dyn " << x.dynamics << " zcr " << x.zcr << std::endl;
                    }
                if (shot.contains ("glowtest")) { TrackHeader::debugGlow = 0.85f; ClipView::debugPlaying = true; }
                if (shot.contains ("qinst")) Settings::get().setValue ("quickFxTab", true);
                if (shot.contains ("quickfx")) showQuickFx();
                if (shot.contains ("qtab")) Timer::callAfterDelay (1500, []
                {
                    auto* f = Component::getCurrentlyFocusedComponent();
                    std::cout << "QTAB focus " << (f ? typeid (*f).name() : "none") << std::endl;
                    if (f != nullptr) if (auto* peer = f->getPeer()) peer->handleKeyPress (KeyPress (KeyPress::tabKey));
                    std::cout << "QTAB instruments " << (Settings::get().getBoolValue ("quickFxTab", false) ? 1 : 0) << std::endl;
                });
                if (shot.contains ("freeze")) Timer::callAfterDelay (900, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    for (auto t : te::getAudioTracks (project.getEdit())) if (t->getName() == "Synth") project.selectTrack (t);
                    MessageManager::callAsync ([this] { toggleFreeze(); });
                    Timer::callAfterDelay (3000, [this] { for (auto t : te::getAudioTracks (project.getEdit())) if (t->getName() == "Synth") std::cout << "FREEZE frozen=" << (int) t->isFrozen (te::Track::anyFreeze) << " status=" << std::endl; });
                });
                if (shot.contains ("newtracks")) Timer::callAfterDelay (600, [this] { showAddTrack (&arrange); });
                if (shot.contains ("ripple")) Timer::callAfterDelay (800, [this]
                {
                    Settings::get().setValue ("rippleMode", 1);
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        if (t->getName() == "Kick")
                        {
                            auto clips = t->getClips();
                            std::cout << "RIPPLE before " << clips[1]->getPosition().getStart().inSeconds() << std::endl;
                            Array<te::Clip*> one; one.add (clips[0]);
                            deleteClipsRippling (one);
                            std::cout << "RIPPLE after " << t->getClips()[0]->getPosition().getStart().inSeconds() << std::endl;
                        }
                    Settings::get().setValue ("rippleMode", 0);
                });
                // global tracks screenshot: sections, markers, a time-signature change, tempo changes and chords
                if (shot.contains ("gfold")) Timer::callAfterDelay (1600, [this]
                {
                    GlobalLanes::setOpen (false);
                    arrange.globalChanged();
                });
                if (shot.contains ("globalshot")) Timer::callAfterDelay (800, [this]
                {
                    auto& e = project.getEdit();
                    Arranger::add (e, 0, 16, "Intro"); Arranger::add (e, 16, 32, "Verse 1"); Arranger::add (e, 48, 16, "Chorus"); Arranger::add (e, 64, 24, "Verse 2");
                    auto& mm = e.getMarkerManager();
                    for (auto [b, n] : std::initializer_list<std::pair<double, const char*>> { { 16.0, "Vox in" }, { 32.0, "Drop" }, { 56.0, "Break" }, { 80.0, "Outro" } })
                        if (auto m = mm.createMarker (-1, e.tempoSequence.toTime (te::BeatPosition::fromBeats (b)), {}, nullptr)) m->setName (n);
                    auto& ts = e.tempoSequence;
                    ts.insertTempo (te::BeatPosition::fromBeats (32.0), 140.0, 0.0f);
                    ts.insertTempo (te::BeatPosition::fromBeats (46.0), 128.0, 1.0f);
                    ts.insertTempo (te::BeatPosition::fromBeats (48.0), 140.0, 0.0f);
                    ts.insertTempo (te::BeatPosition::fromBeats (64.0), 146.0, 1.0f);
                    const char* ch[] = { "Cm", "Ab", "Eb", "Bb", "Cm", "Fm", "Ab", "G7", "Cm", "Ab", "Bb" };
                    for (int i = 0; i < 11; ++i) Chords::add (e, i * 8.0, 8.0, ch[i]);
                    project.getSelection().deselectAll();
                    if (auto t = te::getAudioTracks (e)[1]) t->setSolo (true);
                    arrange.globalChanged();
                });
                if (shot.contains ("arranger")) Timer::callAfterDelay (800, [this, shot]
                {
                    auto& e = project.getEdit();
                    arrange.setShowArranger (true);
                    Arranger::add (e, 0, 8, "Intro");
                    Arranger::add (e, 8, 8, "Verse");
                    auto dump = [&] (const char* tag)
                    {
                        String o;
                        for (auto t : te::getAudioTracks (e)) if (t->getName() == "Kick")
                            for (auto c : t->getClips()) o << c->itemID.toString() << "@" << String (c->getPosition().getStart().inSeconds(), 2) << " ";
                        for (auto t : te::getAudioTracks (e)) if (t->getName() == "Kick")
                            if (auto vp = t->getVolumePlugin()) { auto& cv = vp->volParam->getCurve(); o << "| auto";
                                for (int i = 0; i < cv.getNumPoints(); ++i) o << " " << String (cv.getPointTime (i).inSeconds(), 3); }
                        std::cout << "ARR " << tag << " " << o << std::endl;
                    };
                    // (automation moves with the material: a volume point in the Verse at beat 10 and one in the Intro at beat 2)
                    for (auto t : te::getAudioTracks (e)) if (t->getName() == "Kick")
                        if (auto vp = t->getVolumePlugin())
                        {
                            vp->volParam->getCurve().addPoint (e.tempoSequence.toTime (te::BeatPosition::fromBeats (2.0)), 0.5f, 0.0f, nullptr);
                            vp->volParam->getCurve().addPoint (e.tempoSequence.toTime (te::BeatPosition::fromBeats (10.0)), 0.7f, 0.0f, nullptr);
                        }
                    dump ("before");
                    if (shot.contains ("arrmove")) { Arranger::moveSection (e, Arranger::list (e, false).getChild (1), 0, false); dump ("after"); }
                    if (shot.contains ("arrdup"))  { Arranger::duplicateSection (e, Arranger::list (e, false).getChild (0)); dump ("dup"); }
                    for (auto sct : Arranger::list (e, false)) std::cout << "ARR sec " << sct[Arranger::nameID].toString() << " " << (double) sct[Arranger::startID] << std::endl;
                });
                if (shot.contains ("chop")) arrange.dropFiles ({ "/tmp/mshome/loop.wav" }, 300, 60);
                if (shot.contains ("chop")) Timer::callAfterDelay (2500, [this]
                {
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        for (auto c : t->getClips())
                            if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) { project.getSelection().selectOnly (w); break; }
                    MessageManager::callAsync ([this] { chopToRack(); std::cout << "CHOP " << statusMessage << std::endl; });
                });
                if (shot.contains ("comp")) Timer::callAfterDelay (900, [this]
                {
                    auto& e = project.getEdit();
                    te::AudioTrack* voc = nullptr;
                    for (auto t : te::getAudioTracks (e)) if (t->getName() == "Vocals") voc = t;
                    if (voc == nullptr) return;
                    auto c = voc->insertWaveClip ("Lead", File ("/tmp/mshome/take0.wav"), { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                    if (c == nullptr) return;
                    for (int i = 0; i < 3; ++i) c->addTake (te::ProjectItemRef (String ("/tmp/mshome/take") + String (i) + ".wav"));
                    std::cout << "COMP takes=" << c->getNumTakes (false) << std::endl;
                    project.getSelection().selectOnly (c.get());
                    {
                        CompEditor ed (project, *c);
                        ed.setSize (900, 300);
                        ed.debugApply (1, 1.0, 2.0);
                        for (auto cc : voc->getClips()) std::cout << "COMP clip " << cc->getName() << " " << cc->getPosition().getStart().inSeconds() << "-" << cc->getPosition().getEnd().inSeconds() << " take=" << (dynamic_cast<te::WaveAudioClip*> (cc) ? dynamic_cast<te::WaveAudioClip*> (cc)->getCurrentTake() : -9) << " src=" << cc->state[te::IDs::source].toString() << " takesN=" << cc->state.getChildWithName (te::IDs::TAKES).getNumChildren() << std::endl;
                        std::cout << "COMP pieces " << ed.debugPieces() << std::endl;
                        ed.debugApply (2, 2.5, 4.0);
                        std::cout << "COMP pieces " << ed.debugPieces() << std::endl;
                    }
                    MessageManager::callAsync ([this] { showCompEditor(); });
                });
                if (shot.contains ("smarttempo")) Timer::callAfterDelay (900, [this]
                {
                    auto& e = project.getEdit();
                    te::AudioTrack* voc = nullptr;
                    for (auto t : te::getAudioTracks (e)) if (t->getName() == "Vocals") voc = t;
                    auto c = voc->insertWaveClip ("free", File ("/tmp/mshome/free.wav"), { { te::TimePosition(), te::TimeDuration::fromSeconds (37.0) }, {} }, false);
                    project.getSelection().selectOnly (c.get());
                    smartTempo (true);
                    auto& ts = e.tempoSequence;
                    { String o; for (int i = 0; i < ts.getNumTempos(); ++i) o << String (ts.getTempo (i)->getBpm(), 1) << " "; std::cout << "ST all " << o << std::endl; } std::cout << "ST n=" << ts.getNumTempos() << " first=" << ts.getTempo (0)->getBpm() << " last=" << ts.getTempo (ts.getNumTempos() - 1)->getBpm() << " status=" << statusMessage << std::endl;
                });
                if (shot.contains ("icons"))
                {
                    auto& items = TrackIcons::all();
                    Image img (Image::ARGB, 10 * 70, ((int) items.size() / 10 + 1) * 70, true);
                    { Graphics g (img); g.fillAll (Colour (0xff3a3a3a));
                      for (size_t i = 0; i < items.size(); ++i) TrackIcons::draw (g, items[i].key, Rectangle<float> ((float) (i % 10) * 70 + 10, (float) (i / 10) * 70 + 10, 50, 50), Colours::white); }
                    File ("/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/icons.png").deleteFile();
                    FileOutputStream os (File ("/tmp/claude-0/-home-claude/12e702dc-c79d-5d2e-91ad-bc2457081db6/scratchpad/icons.png"));
                    PNGImageFormat().writeImageToStream (img, os);
                }
                if (shot.contains ("extedit")) Timer::callAfterDelay (900, [this]
                {
                    auto& e = project.getEdit();
                    te::AudioTrack* a = nullptr;
                    for (auto t : te::getAudioTracks (e)) if (t->getName() == "Vocals") a = t;
                    auto g = a->insertWaveClip ("song", File ("/tmp/mshome/song.wav"), { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (3.0) }, te::TimeDuration::fromSeconds (60.0) }, false);
                    ClipProperties::ExternalEditWatcher::open (project, *g, File ("/bin/true"));
                    auto f = g->getSourceFileReference().getFile();
                    std::cout << "EXT file=" << f.getFileName() << " size=" << f.getSize() << " offset=" << g->getPosition().getOffset().inSeconds() << " len=" << te::AudioFile (project.engine, f).getLength() << std::endl;
                });
                // (2026-11-09) Audio -> MIDI measured: the notes it finds in test files (MAXSTUDIO_A2M_DIR: piano / bass /
                // voice / drums .wav) go to <dir>/<name>.found.json (seconds, pitch, velocity) - scored by a2m_eval.py
                if (shot.contains ("atomeval")) Timer::callAfterDelay (1200, [this] { MessageManager::callAsync ([this]
                {
                    const File dir (SystemStats::getEnvironmentVariable ("MAXSTUDIO_A2M_DIR", "/tmp/a2m"));
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    for (auto name : { "piano", "bass", "voice", "drums" })
                    {
                        const auto f = dir.getChildFile (String (name) + ".wav");
                        if (! f.existsAsFile()) continue;
                        auto len = te::AudioFile (project.engine, f).getLength();
                        auto c = t->insertWaveClip (name, f, { { te::TimePosition::fromSeconds (200.0), te::TimeDuration::fromSeconds (len) }, {} }, false);
                        c->setAutoTempo (false);
                        std::vector<float> a; double rate = 0;
                        AudioToMidi::readUsed (*c, a, rate);
                        std::vector<AudioToMidi::Note> notes;
                        const auto t0 = Time::getMillisecondCounterHiRes();
                        const String mode = String (name) == "drums" ? "drums" : String (name) == "piano" ? "poly" : "mono";
                        const bool old = SystemStats::getEnvironmentVariable ("MAXSTUDIO_A2M_OLD", {}).isNotEmpty();
                        if (mode == "drums") notes = old ? AudioToMidi::drums (*c, a, rate) : AudioToMidi::drumsByBands (a, rate);
                        else
                        {
                            std::vector<NeuralModels::NoteOut> nn;
                            if (NeuralModels::notes (a, rate, mode == "mono", nn)) for (auto& n : nn) notes.push_back ({ n.start, n.len, n.pitch, n.vel });
                            if (! old) AudioToMidi::velocitiesFromAudio (notes, a, rate);
                        }
                        const auto ms = Time::getMillisecondCounterHiRes() - t0;
                        String js ("[");
                        for (size_t i = 0; i < notes.size(); ++i)
                            js << (i ? "," : "") << "[" << String (notes[i].start, 4) << "," << String (notes[i].len, 4) << "," << notes[i].pitch << "," << notes[i].vel << "]";
                        js << "]";
                        dir.getChildFile (String (name) + ".found.json").replaceWithText (js);
                        std::cout << "A2MEVAL " << name << " " << (int) notes.size() << " notes, " << String (ms, 0) << " ms for " << String (len, 1) << " s" << std::endl;
                    }
                    std::cout << "A2MEVAL done" << std::endl;
                }); });
                if (shot.contains ("a2m")) Timer::callAfterDelay (900, [this]
                {
                    auto& e = project.getEdit();
                    te::AudioTrack* a = nullptr;
                    for (auto t : te::getAudioTracks (e)) if (t->getName() == "Vocals") a = t;
                    for (auto [fn, dr] : { std::pair<const char*, bool> { "/tmp/mshome/mel.wav", false }, { "/tmp/mshome/drums.wav", true } })
                    {
                        auto c = a->insertWaveClip (dr ? "drums" : "mel", File (fn), { { te::TimePosition::fromSeconds (dr ? 6.0 : 0.0), te::TimeDuration::fromSeconds (dr ? 2.0 : 3.0) }, {} }, false);
                        c->setAutoTempo (false);
                        project.getSelection().selectOnly (c.get());
                        audioToMidi (dr);
                        std::cout << "A2M " << statusMessage << std::endl;
                    }
                    Timer::callAfterDelay (3000, [this]     // the melody is found in the background
                    {
                        std::cout << "A2M " << statusMessage << std::endl;
                        for (auto t : te::getAudioTracks (project.getEdit()))
                            for (auto c : t->getClips())
                                if (auto mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && c->getName().contains ("MIDI"))
                                {
                                    String o; for (auto n : mc->getSequence().getNotes()) o << n->getNoteNumber() << "@" << String (n->getStartBeat().inBeats(), 2) << " ";
                                    std::cout << "A2M " << c->getName() << ": " << o << std::endl;
                                }
                    });
                });
                if (shot.contains ("fadewave")) Timer::callAfterDelay (1200, [this]
                {
                    // a clip with a fade in and a fade out: the waveform follows them
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("Fade Test.wav");
                    {
                        AudioBuffer<float> b (2, 48000 * 6); Random r (5);
                        for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.6f * (float) std::sin (i * 0.02) * (0.6f + 0.4f * r.nextFloat()); b.setSample (0, i, v); b.setSample (1, i, v * 0.9f); }
                        WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 48000.0, 2, 24, {}, 0));
                        if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                    t->setName ("Fades");
                    if (auto c = t->insertWaveClip ("Fade Test", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (6.0) }, {} }, false))
                    {
                        c->setFadeIn (te::TimeDuration::fromSeconds (2.0)); c->setFadeInType (te::AudioFadeCurve::sCurve);
                        c->setFadeOut (te::TimeDuration::fromSeconds (1.5)); c->setFadeOutType (te::AudioFadeCurve::linear);
                    }
                });
                if (shot.contains ("fademenu")) Timer::callAfterDelay (2500, [this]
                {
                    std::function<ClipView* (Component&)> find = [&] (Component& c) -> ClipView* {
                        if (auto* cv = dynamic_cast<ClipView*> (&c); cv != nullptr && cv->isShowing() && cv->getWidth() > 300) return cv;
                        for (auto* ch : c.getChildren()) if (auto* f = find (*ch)) return f;
                        return nullptr; };
                    if (auto* cv = find (arrange)) cv->debugFadeMenu();
                });
                if (shot.contains ("clipmenu")) Timer::callAfterDelay (900, [this]
                {
                    std::function<ClipView* (Component&)> find = [&] (Component& c) -> ClipView* {
                        if (auto* cv = dynamic_cast<ClipView*> (&c); cv != nullptr && cv->isShowing()) return cv;
                        for (auto* ch : c.getChildren()) if (auto* f = find (*ch)) return f;
                        return nullptr; };
                    if (auto* cv = find (arrange)) cv->debugShowMenu();
                });
                // a mono vocal cut in three and glued (2026-11-08: the glued clip came out on the left only, quieter)
                if (shot.contains ("gluemono")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    const double sr = 44100;
                    AudioBuffer<float> b (1, (int) (sr * 6)); b.clear();
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        const double t = i / sr;
                        if (std::fmod (t, 1.5) < 1.0) b.setSample (0, i, (float) (0.3 * std::sin (MathConstants<double>::twoPi * 220.0 * t)));
                    }
                    File f ("/tmp/mshome/mono vocal.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->setName ("Mono vox");
                    auto c = t->insertWaveClip ("vox", f, { { te::TimePosition::fromSeconds (1.0), te::TimeDuration::fromSeconds (6.0) }, {} }, false);
                    t->splitClip (*c, te::TimePosition::fromSeconds (3.0));
                    if (auto first = t->getClips().getFirst()) if (auto w2 = dynamic_cast<te::WaveAudioClip*> (first)) t->splitClip (*w2, te::TimePosition::fromSeconds (2.0));
                    auto& sel = project.getSelection(); sel.deselectAll();
                    for (auto cl : t->getClips()) sel.addToSelection (cl);
                    std::cout << "GLUEMONO clips before " << t->getClips().size() << std::endl;
                    glueSelected();
                    std::cout << "GLUEMONO status " << statusMessage << std::endl;
                    for (auto cl : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (cl))
                    {
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (w->getOriginalFile()));
                        if (r == nullptr) { std::cout << "GLUEMONO cannot read" << std::endl; continue; }
                        AudioBuffer<float> o ((int) r->numChannels, (int) r->lengthInSamples); r->read (&o, 0, o.getNumSamples(), 0, true, true);
                        String rms; for (int ch = 0; ch < o.getNumChannels(); ++ch) rms << " ch" << ch << " " << String (Decibels::gainToDecibels (o.getRMSLevel (ch, 0, o.getNumSamples())), 1) << " dB";
                        std::cout << "GLUEMONO result " << (int) r->numChannels << " ch, " << String (r->lengthInSamples / r->sampleRate, 2) << " s," << rms
                                  << " (source " << String (Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples())), 1) << " dB)" << std::endl;
                    }
                });
                // Auto FX (2026-11-08): a sung vocal at 123 BPM -> the dialog's preview, then the FX tracks; every clip where
                // the DSP put it, the ends on the tempo, again = replaced, Undo = gone
                if (shot.contains ("autofxtest")) Timer::callAfterDelay (1500, [this, shot] { MessageManager::callAsync ([this, shot] {
                    static bool ran = false; if (ran) return; ran = true;
                    namespace af = maxdsp::autofx;
                    auto& e = project.getEdit();
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "AUTOFX " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    e.tempoSequence.getTempo (0)->setBpm (123.0);
                    const double sr = 44100;
                    AudioBuffer<float> b (1, (int) (sr * 16)); b.clear();
                    const double ph[4][2] = { { 0.5, 3.0 }, { 4.2, 6.6 }, { 7.6, 10.4 }, { 11.5, 14.0 } };
                    for (auto& q : ph)
                        for (int i = (int) (q[0] * sr); i < (int) (q[1] * sr); ++i)
                        {
                            const double t = i / sr, w = std::fmod (t - q[0], 0.5);
                            const double g = (w < 0.04 && t - q[0] > 0.01) ? 0.03 : 0.3;
                            b.setSample (0, i, (float) (g * (std::sin (MathConstants<double>::twoPi * 220.0 * t) + 0.4 * std::sin (MathConstants<double>::twoPi * 440.0 * t))));
                        }
                    File f ("/tmp/mshome/autofx vocal.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->setName ("Lead Vox");
                    const double at = te::TimePosition (e.tempoSequence.toTime (te::BeatPosition::fromBeats (8.0))).inSeconds();   // bar 3
                    auto c = t->insertWaveClip ("vox", f, { { te::TimePosition::fromSeconds (at), te::TimeDuration::fromSeconds (16.0) }, {} }, false);
                    auto& sel = project.getSelection(); sel.deselectAll(); sel.selectOnly (c.get());
                    auto job = prepareAutoFx();
                    check (job.has_value(), "the vocal read and analysed");
                    if (! job) return;
                    check (job->source->phrases.size() == 4, "4 phrases found (" + String ((int) job->source->phrases.size()) + ")");
                    {
                        // read from the clip itself (no render): sample for sample the recording
                        double d = 0; const int nn = jmin ((int) job->source->mono.size(), b.getNumSamples());
                        for (int i = 0; i < nn; ++i) d = jmax (d, (double) std::abs (job->source->mono[(size_t) i] - b.getSample (0, i)));
                        check (nn > (int) (15 * sr) && d < 1e-4, "the vocal read from the clip, not rendered (largest difference " + String (d, 7) + ")");
                    }
                    check (job->source->tempoText.contains ("123"), "the project's tempo: " + job->source->tempoText);
                    // the dialog (a picture of it, and its preview is what Create makes)
                    auto* dlg = new AutoFxUI::Dialog (job->source);
                    auto& st = dlg->current(); st.density = 1.0; st.underDensity = 1.0; st.seed = 7; if (shot.contains ("autofxduck")) { st.style = af::Style::pop; st.washDensity = 1.0; st.pumpDensity = 1.0; } dlg->regenerateNow();
                    if (shot.contains ("autofxshot"))
                    {
                        dlg->setSize (1360, 880);
                        auto img = dlg->createComponentSnapshot (dlg->getLocalBounds(), true, 1.0f);
                        File png ("/tmp/autofx_dialog.png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                    }
                    // a lock: the first FX stays when the dice roll again
                    const auto firstBefore = dlg->preview().front();
                    dlg->toggleLock (0);
                    st.seed = 1234; dlg->regenerateNow();
                    check (std::any_of (dlg->preview().begin(), dlg->preview().end(), [&] (const af::Event& x) { return x.label == firstBefore.label && x.start == firstBefore.start; }),
                           "a locked FX stays after Random (" + String (firstBefore.label) + ")");
                    // My Styles: saved and loaded again
                    dlg->savePreset ("Test style"); st.density = 0.1; check (dlg->loadPreset ("Test style") && (dlg->regenerateNow(), true) && std::abs (dlg->current().density - 1.0) < 1e-9, "My Styles: saved and loaded");
                    { auto v = AutoFxUI::presets(); if (auto* o = v.getDynamicObject()) o->removeProperty ("Test style"); AutoFxUI::setPresets (v); }
                    const auto preview = dlg->preview();
                    const auto settings = st;
                    const bool live = dlg->liveBusOn();
                    delete dlg;
                    check (preview.size() >= 4, String ((int) preview.size()) + " FX in the preview");
                    auto* folder = createAutoFx (*job, settings, preview, live);
                    check (folder != nullptr && folder->getName() == "AUTO FX", "an AUTO FX folder");
                    int clips = 0, onGrid = 0, ends = 0, tracks = 0;
                    if (auto* ft = dynamic_cast<te::FolderTrack*> (folder))
                        for (auto sub : ft->getAllSubTracks (false))
                            if (auto a2 = dynamic_cast<te::AudioTrack*> (sub))
                            {
                                ++tracks;
                                for (auto cl : a2->getClips())
                                {
                                    ++clips;
                                    const double st0 = cl->getPosition().getStart().inSeconds();
                                    const bool matched = std::any_of (preview.begin(), preview.end(), [&] (const af::Event& x) { return std::abs (at + x.start - st0) < 1.0 / sr + 1e-6 && cl->getName() == String (x.label); });
                                    if (matched) ++onGrid;
                                    if (cl->getName().startsWith ("DELAY"))
                                    {
                                        ++ends;
                                        // its note value (1/4 = a beat ...) after a phrase's last syllable
                                        const auto nv = cl->getName().fromFirstOccurrenceOf (" ", false, false).trim();
                                        const double beats = nv == "1/2" ? 2.0 : nv == "1/8." ? 0.75 : nv == "1/8" ? 0.5 : 1.0;
                                        const double beat = beats * 60.0 / 123.0;
                                        bool ok = false;
                                        for (auto& q : job->source->phrases) if (std::abs (at + q.lastSyllable + beat - st0) < 1e-3) ok = true;
                                        check (ok, cl->getName() + " its note value after its syllable at " + String (st0, 3));
                                    }
                                }
                            }
                    check (clips == (int) preview.size() && onGrid == clips, String (clips) + " clips, " + String (onGrid) + " where the preview put them, on " + String (tracks) + " FX tracks");
                    // opened again: as it was made (the FX on its tracks now, the settings, the seed)
                    {
                        auto again = prepareAutoFx();
                        AutoFxUI::Dialog d4 (again ? again->source : job->source);
                        const auto evNow = eventsFromFolder (*folder, *job);
                        d4.restore (settings, live, evNow);
                        bool same = d4.preview().size() == preview.size();
                        for (size_t i = 0; same && i < preview.size(); ++i) same = std::abs (d4.preview()[i].start - preview[i].start) < 1e-4 && d4.preview()[i].label == preview[i].label;
                        check (again.has_value() && std::abs (again->start - job->start) < 1e-6 && same && (int) folder->state.getProperty ("maxAfxSeed") == (int) settings.seed,
                               "opened again as made: " + String ((int) d4.preview().size()) + " FX from the AUTO FX tracks, the same places and names, seed " + String ((int) settings.seed));
                    }
                    check (t->getParentFolderTrack() == nullptr && folder != nullptr && te::getAllTracks (e).indexOf (folder) == te::getAllTracks (e).indexOf (t.get()) + 1, "the folder right under the vocal");
                    // again: replaced, not added
                    auto settings2 = settings; settings2.seed = 8; AutoFxUI::save (settings2, true);
                    // the live bus: EQ, reverb, a compressor keyed by the vocal
                    {
                        auto* fl = folder;
                        int eqs = 0, verbs = 0, comps = 0, glue = 0; bool keyed = false;
                        if (fl != nullptr)
                            for (auto pl : fl->pluginList)
                            {
                                if (dynamic_cast<ChannelEQPlugin*> (pl) != nullptr) ++eqs;
                                if (dynamic_cast<MaxVerbPlugin*> (pl) != nullptr) ++verbs;
                                if (dynamic_cast<MaxCompPlugin*> (pl) != nullptr) ++glue;
                                if (auto* c = dynamic_cast<te::CompressorPlugin*> (pl)) { ++comps; keyed = c->getSidechainSourceID() == t->itemID && c->useSidechainTrigger.get(); }
                            }
                        check (! live || (eqs == 1 && glue == 1 && verbs == 1 && comps == 1 && keyed), "the live bus: EQ, glue compressor, reverb and a compressor the vocal ducks");
                    }
                    // (278) nothing plays twice: with every FX lane muted, the vocal + the AUTO FX bus render as the vocal
                    // alone (the ducking key must not bring the vocal into the bus)
                    if (auto* ft = dynamic_cast<te::FolderTrack*> (folder))
                    {
                        std::vector<te::Track*> lanes;
                        for (auto sub : ft->getAllSubTracks (false)) { lanes.push_back (sub); sub->state.setProperty (te::IDs::mute, true, nullptr); }   // not an Undo step
                        auto all = te::getAllTracks (e);
                        auto renderOf = [&] (bool withBus)
                        {
                            te::Renderer::Parameters p (e);
                            auto f2 = File ("/tmp/mshome/afx_twice" + String ((int) withBus) + ".wav"); f2.deleteFile();
                            p.destFile = f2; p.audioFormat = e.engine.getAudioFileFormatManager().getWavFormat();
                            p.bitDepth = 32; p.sampleRateForAudio = sr; p.blockSizeForAudio = 512;
                            p.time = { te::TimePosition(), te::TimePosition::fromSeconds (at + 16.0) };
                            BigInteger bits; bits.setBit (all.indexOf (t.get()));
                            if (withBus) { bits.setBit (all.indexOf (folder)); for (auto* l : lanes) bits.setBit (all.indexOf (l)); }
                            p.tracksToDo = bits; p.usePlugins = true; p.useMasterPlugins = false;
                            te::Renderer::renderToFile ("t", p);
                            AudioBuffer<float> out;
                            AudioFormatManager afm; afm.registerBasicFormats();
                            if (auto r = std::unique_ptr<AudioFormatReader> (afm.createReaderFor (f2))) { out.setSize (2, (int) r->lengthInSamples); r->read (&out, 0, out.getNumSamples(), 0, true, true); }
                            return out;
                        };
                        const auto a0 = renderOf (false), a1 = renderOf (true);
                        double ev2 = 0, ed = 0;
                        const int n2 = jmin (a0.getNumSamples(), a1.getNumSamples());
                        for (int ch = 0; ch < jmin (a0.getNumChannels(), a1.getNumChannels()); ++ch)
                            for (int i = 0; i < n2; ++i) { const double v0 = a0.getSample (ch, i), d = a1.getSample (ch, i) - v0; ev2 += v0 * v0; ed += d * d; }
                        const double dDb = 10.0 * std::log10 ((ed + 1e-20) / (ev2 + 1e-20));
                        check (n2 > 0 && dDb < -60.0, "the vocal does not play twice through the AUTO FX bus: lanes muted, vocal + bus vs the vocal alone " + String (dDb, 1) + " dB");
                        for (auto* l : lanes) l->state.setProperty (te::IDs::mute, false, nullptr);
                    }
                    // another FX here: one clip made again, the rest untouched
                    {
                        te::Clip* one = nullptr; int before = 0;
                        if (auto* ft = dynamic_cast<te::FolderTrack*> (folder))
                            for (auto sub : ft->getAllSubTracks (false)) if (auto a2 = dynamic_cast<te::AudioTrack*> (sub)) for (auto cl : a2->getClips()) { ++before; if (one == nullptr) one = cl; }
                        const auto oldName = one ? one->getName() : String(); const int ph0 = one ? (int) one->state.getProperty ("maxAfxPhrase") : -1;
                        std::cout << "AUTOFX (another FX here on " << (one ? one->getName() : String()) << ")" << std::endl;
                        auto* made = one ? autoFxAnotherHere (*one) : nullptr;
                        int after = 0;
                        if (auto* ft = dynamic_cast<te::FolderTrack*> (folder))
                            for (auto sub : ft->getAllSubTracks (false)) if (auto a2 = dynamic_cast<te::AudioTrack*> (sub)) after += a2->getClips().size();
                        check (made != nullptr && made->getName() != oldName && (int) made->state.getProperty ("maxAfxPhrase") == ph0 && after == before,
                               "another FX here: " + oldName + " -> " + (made ? made->getName() : String ("nothing")) + ", " + String (after) + " clips");
                        e.getUndoManager().undo();
                    }
                    std::vector<af::Event> ev2; { AutoFxUI::Dialog d2 (job->source); d2.regenerateNow(); ev2 = d2.preview(); }
                    auto* folder2 = createAutoFx (*job, settings2, ev2, true);
                    int folders = 0; for (auto tr : te::getAllTracks (e)) if (tr->state.hasProperty ("maxAutoFx")) ++folders;
                    check (folder2 != nullptr && folders == 1, "made again: still one AUTO FX folder");
                    e.getUndoManager().undo();
                    folders = 0; int clipsNow = 0;
                    for (auto tr : te::getAllTracks (e)) if (tr->state.hasProperty ("maxAutoFx")) { ++folders; if (auto ft = dynamic_cast<te::FolderTrack*> (tr)) for (auto sub : ft->getAllSubTracks (false)) if (auto a2 = dynamic_cast<te::AudioTrack*> (sub)) clipsNow += a2->getClips().size(); }
                    check (folders == 1 && clipsNow == clips, "Undo: the first Auto FX is back (" + String (clipsNow) + " clips)");
                    e.getUndoManager().undo();
                    folders = 0; for (auto tr : te::getAllTracks (e)) if (tr->state.hasProperty ("maxAutoFx")) ++folders;
                    check (folders == 0, "Undo again: no Auto FX");
                    // Listen: the preview's FX mix (the dialog) is what the player adds to the output, from where it starts
                    if (SystemStats::getEnvironmentVariable ("AFX_NOLISTEN", {}).isEmpty())
                    {
                        AutoFxUI::Dialog d3 (job->source); d3.regenerateNow();
                        auto mix = d3.fxMix();
                        const auto& ev0 = d3.preview().front();
                        const double from = std::round (jmax (0.0, ev0.start - 0.01) * 44100.0) / 44100.0;
                        AutoFxPlayer pl; pl.devRate = 44100.0; pl.set (mix, 44100.0, from);
                        AudioBuffer<float> out (2, 4410);
                        float* o2[2] = { out.getWritePointer (0), out.getWritePointer (1) };
                        pl.audioDeviceIOCallbackWithContext (nullptr, 0, o2, 2, out.getNumSamples(), {});
                        double diff = 0, ref = 0;
                        const int at0 = (int) std::lround (from * 44100.0);
                        for (int i = 0; i < out.getNumSamples(); ++i) { const double a = out.getSample (0, i), b2 = mix->getSample (0, at0 + i); diff = jmax (diff, std::abs (a - b2)); ref = jmax (ref, std::abs (b2)); }
                        check (mix != nullptr && mix->getNumSamples() >= (int) job->source->mono.size() && ref > 1e-4 && diff < 1e-6 && std::abs (pl.seconds() - (from + 0.1)) < 1e-6,
                               "Listen: the FX mix plays from its start (peak " + String (Decibels::gainToDecibels ((float) ref), 1) + " dB, off by " + String (diff) + ")");
                        // (278) the preview plays only while the transport does: stopped from the main window, it is gone
                        autoFxListen (*job, mix, 44100.0, 0.0);
                        const bool started = autoFxPlayer.seconds() >= 0.0;
                        const bool rolling = e.getTransport().isPlaying();
                        e.getTransport().stop (false, false);
                        Timer::callAfterDelay (600, [this, started, rolling]
                        {
                            std::cout << "AUTOFX " << (started && autoFxPlayer.seconds() < 0.0 ? "ok" : "FAILED") << " (278) the preview stops with the transport (it was "
                                      << (rolling ? "playing" : "not playing") << "; now " << (autoFxPlayer.seconds() < 0.0 ? "off" : "still on") << ")" << std::endl;
                        });
                    }
                    // (last: the renders take a while)
                    // the ducking measured: (vocal + FX bus) rendered with the compressor on and off, the vocal alone taken away;
                    // the FX bus's level while the voice sings against in the gaps
                    if (auto* folder = createAutoFx (*job, settings, preview, true); folder != nullptr && SystemStats::getEnvironmentVariable ("AFX_NODUCK", {}).isEmpty())
                    {
                        te::CompressorPlugin* comp = nullptr;
                        for (auto pl : folder->pluginList) if (auto* c = dynamic_cast<te::CompressorPlugin*> (pl)) comp = c;
                        auto renderOf = [&] (bool withBus, const String& name)
                        {
                            te::Renderer::Parameters p (e);
                            p.destFile = File ("/tmp/mshome").getChildFile (name + ".wav"); p.destFile.deleteFile();
                            p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat(); p.bitDepth = 32; p.sampleRateForAudio = 44100;
                            p.time = { te::TimePosition::fromSeconds (at), te::TimePosition::fromSeconds (at + 16.0) };
                            BigInteger bits; auto all = te::getAllTracks (e);
                            bits.setBit (all.indexOf (t.get()));
                            if (withBus) { bits.setBit (all.indexOf (folder)); if (auto* ft = dynamic_cast<te::FolderTrack*> (folder)) for (auto sub : ft->getAllSubTracks (true)) bits.setBit (all.indexOf (sub)); }
                            p.tracksToDo = bits; p.usePlugins = true;
                            String err; auto f = RenderView::render (p, err);
                            AudioFormatManager fm; fm.registerBasicFormats();
                            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
                            AudioBuffer<float> buf (2, r ? (int) r->lengthInSamples : 0); if (r) r->read (&buf, 0, buf.getNumSamples(), 0, true, true);
                            return buf;
                        };
                        auto V = renderOf (false, "afx_v"), A = renderOf (true, "afx_a");
                        if (comp) comp->setEnabled (false);
                        auto B = renderOf (true, "afx_b");
                        if (comp) comp->setEnabled (true);
                        auto rms = [&] (const AudioBuffer<float>& x, const AudioBuffer<float>& minus, bool inPhrase)
                        {
                            double acc = 0; long k = 0;
                            const int nn = jmin (x.getNumSamples(), minus.getNumSamples());
                            for (int i = 0; i < nn; ++i)
                            {
                                const double tt = i / 44100.0; bool in = false;
                                for (auto& q : job->source->phrases) if (tt > q.start + 0.05 && tt < q.end - 0.05) in = true;
                                if (in != inPhrase) continue;
                                for (int ch = 0; ch < 2; ++ch) { const double d = x.getSample (ch, i) - minus.getSample (ch, i); acc += d * d; ++k; }
                            }
                            return 10.0 * std::log10 (acc / jmax (1L, k) + 1e-20);
                        };
                        const double duckSing = rms (B, V, true) - rms (A, V, true), duckGap = rms (B, V, false) - rms (A, V, false);
                        check (V.getNumSamples() > 0 && duckSing > 3.0 && duckSing > duckGap + 2.0,
                               "the live ducking: the FX bus " + String (duckSing, 1) + " dB lower while the voice sings, " + String (duckGap, 1) + " dB in the gaps");
                    }
                    std::cout << "AUTOFX done, failed=" << failed << std::endl;
                }); });
                // (2026-11-08 19:06 "with Auto FX the main vocal lags - the plugins on the track?") a vocal with Max Breath
                // (200 ms look-ahead) and a click track: where the vocal and the click are in the render Auto FX reads,
                // and in the song's mix before and after the AUTO FX bus is made
                if (shot.contains ("afxlatency")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    namespace af = maxdsp::autofx;
                    auto& e = project.getEdit();
                    for (auto tr : te::getAudioTracks (e)) tr->setMute (true);
                    e.tempoSequence.getTempo (0)->setBpm (120.0);
                    const double sr = 44100;
                    AudioBuffer<float> v (1, (int) (sr * 12)), c (1, (int) (sr * 12)); v.clear(); c.clear();
                    const double ph[3][2] = { { 1.0, 3.0 }, { 4.0, 6.5 }, { 7.5, 10.0 } };
                    for (auto& q : ph)
                        for (int i = (int) (q[0] * sr); i < (int) (q[1] * sr); ++i)
                        {
                            const double t = i / sr, w = std::fmod (t - q[0], 0.5);
                            const double g = (w < 0.04 && t - q[0] > 0.01) ? 0.03 : 0.3;
                            v.setSample (0, i, (float) (g * std::sin (MathConstants<double>::twoPi * 220.0 * t)));
                        }
                    for (int b = 0; b < 24; ++b) for (int i = 0; i < (int) (0.01 * sr); ++i) c.setSample (0, (int) (b * 0.5 * sr) + i, (float) (0.5 * std::sin (MathConstants<double>::twoPi * 5000.0 * i / sr)));
                    auto write = [&] (const AudioBuffer<float>& b, const String& n)
                    {
                        File f ("/tmp/mshome/" + n + ".wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                        WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                        return f;
                    };
                    auto vf = write (v, "lat vocal"), cf = write (c, "lat click");
                    auto ct = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); ct->setName ("Click");
                    ct->insertWaveClip ("click", cf, { { te::TimePosition(), te::TimeDuration::fromSeconds (12.0) }, {} }, false);
                    auto vt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); vt->setName ("Vox");
                    auto vc = vt->insertWaveClip ("vox", vf, { { te::TimePosition(), te::TimeDuration::fromSeconds (12.0) }, {} }, false);
                    if (auto pl = e.getPluginCache().createNewPlugin (MaxBreathPlugin::xmlTypeName, {})) vt->pluginList.insertPlugin (pl, 0, nullptr);
                    std::cout << "AFXLAT vocal plugin latency " << String (vt->pluginList.getPlugins().getFirst()->getLatencySeconds() * 1000.0, 1) << " ms" << std::endl;
                    // the lag of `x` against `ref` (low band: the vocal; high band: the click), -300..+300 ms
                    auto lagOf = [&] (const float* x, int nx, const float* ref, int nr, bool high)
                    {
                        auto band = [&] (const float* a, int n) { std::vector<float> o ((size_t) n); float lp = 0; for (int i = 0; i < n; ++i) { lp += 0.13f * (a[i] - lp); o[(size_t) i] = high ? a[i] - lp : lp; } return o; };
                        auto X = band (x, nx), R = band (ref, nr);
                        int best = 0; double bc = -1e30;
                        for (int L = -(int) (0.3 * sr); L <= (int) (0.3 * sr); L += 4)
                        {
                            double acc = 0; for (int i = 0; i < nr; i += 8) { const int j = i + L; if (j >= 0 && j < nx) acc += (double) R[(size_t) i] * X[(size_t) j]; }
                            if (acc > bc) { bc = acc; best = L; }
                        }
                        int b2 = best; double bc2 = -1e30;
                        for (int L = best - 4; L <= best + 4; ++L) { double acc = 0; for (int i = 0; i < nr; ++i) { const int j = i + L; if (j >= 0 && j < nx) acc += (double) R[(size_t) i] * X[(size_t) j]; } if (acc > bc2) { bc2 = acc; b2 = L; } }
                        return 1000.0 * b2 / sr;
                    };
                    // 1. the render Auto FX analyses
                    auto& sel = project.getSelection(); sel.deselectAll(); sel.selectOnly (vc.get());
                    auto job = prepareAutoFx();
                    if (! job) { std::cout << "AFXLAT no job" << std::endl; return; }
                    std::cout << "AFXLAT the vocal Auto FX reads is " << String (lagOf (job->source->mono.data(), (int) job->source->mono.size(), v.getReadPointer (0), v.getNumSamples(), false), 2) << " ms off the clip" << std::endl;
                    // 2. the song's mix (click + vocal [+ AUTO FX]): the vocal and the click against where they are
                    auto mixLags = [&] (const String& what)
                    {
                        te::Renderer::Parameters p (e);
                        p.destFile = File ("/tmp/mshome/lat mix.wav"); p.destFile.deleteFile();
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat(); p.bitDepth = 32; p.sampleRateForAudio = sr;
                        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (12.0) };
                        p.tracksToDo = te::toBitSet (te::getAllTracks (e)); p.usePlugins = true;
                        String err; auto f = RenderView::render (p, err);
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
                        AudioBuffer<float> m (2, r ? (int) r->lengthInSamples : 0); if (r) r->read (&m, 0, m.getNumSamples(), 0, true, true);
                        std::vector<float> mono ((size_t) m.getNumSamples()); for (int i = 0; i < m.getNumSamples(); ++i) mono[(size_t) i] = 0.5f * (m.getSample (0, i) + m.getSample (1, i));
                        std::cout << "AFXLAT mix " << what << ": vocal " << String (lagOf (mono.data(), (int) mono.size(), v.getReadPointer (0), v.getNumSamples(), false), 2)
                                  << " ms, click " << String (lagOf (mono.data(), (int) mono.size(), c.getReadPointer (0), c.getNumSamples(), true), 2) << " ms" << std::endl;
                    };
                    for (auto tr : te::getAudioTracks (e)) tr->setMute (! (tr == ct.get() || tr == vt.get()));
                    mixLags ("before Auto FX");
                    af::Settings st; st.density = 1.0; st.underDensity = 0.0; st.startDensity = 0; st.fillDensity = 0; st.style = af::Style::manual;
                    for (int k = 0; k < af::numKinds; ++k) st.on[k] = k == af::delayThrow;
                    for (bool live : { false, true })
                    {
                        auto s2 = st; s2.duck = ! live;
                        auto ev = af::generate (job->source->mono.data(), job->source->mono.size(), job->source->sampleRate, job->source->phrases, job->source->tempo, s2);
                        createAutoFx (*job, s2, ev, live);
                        mixLags (live ? "with AUTO FX (live bus)" : "with AUTO FX (no live bus)");
                        for (auto tr : te::getAllTracks (e)) if (tr->state.hasProperty ("maxAutoFx"))
                        { String l; for (auto pl : tr->pluginList) l << pl->getName() << " " << String (pl->getLatencySeconds() * 1000.0, 2) << " ms, "; std::cout << "AFXLAT AUTO FX bus plugins: " << l << std::endl; }
                        // where the first DELAY landed against where the clip's syllable + 1 beat is
                        if (! ev.empty()) std::cout << "AFXLAT first DELAY clip at " << String (ev[0].start, 3) << " s, its syllable (from the read vocal) " << String (job->source->phrases[(size_t) ev[0].phrase].lastSyllable, 3) << " s" << std::endl;
                    }
                    std::cout << "AFXLAT done" << std::endl;
                }); });
                // (22:36) a folder's level: a bus folder (Volume & Pan) and a plain folder (VCA), rendered and measured; a
                // bus insert goes before the bus fader; "+ insert" offers effects (not the instrument slot)
                if (shot.contains ("matchref")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    namespace mv = maxdsp::vocal;
                    auto& e = project.getEdit();
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "MATCHREF " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    // two singers: the reference in tune; the vocal 4 % slower, notes 25..45 cents off, note 6 a third away on purpose
                    static const int mel[] = { 60, 62, 64, 65, 67, 65, 64, 62, 64, 67, 69, 67 };
                    mv::SynthScore rs, vs; vs.formantShift = 1.08; vs.tilt = 1.1; vs.seed = 5;
                    double tt = 0.3;
                    for (int i = 0; i < 12; ++i)
                    {
                        const double dur = i % 4 == 3 ? 0.7 : 0.35;
                        mv::SynthNote n; n.start = tt; n.duration = dur; n.cents = mel[i] * 100.0; n.vowel = i % 5; n.vibratoDepth = dur > 0.5 ? 25 : 0;
                        rs.notes.push_back (n);
                        auto m = n; m.start = 0.33 + (tt - 0.3) * 1.04; m.duration = dur * 1.04;
                        m.cents += i == 6 ? 300.0 : (i % 2 ? 1 : -1) * (25.0 + 5.0 * (i % 5));
                        vs.notes.push_back (m);
                        tt += dur + (i % 4 == 3 ? 0.45 : 0.0);
                    }
                    auto write = [] (const mv::Signal& s, const File& f)
                    {
                        f.getParentDirectory().createDirectory(); f.deleteFile();
                        AudioBuffer<float> b (1, (int) s.samples.size());
                        for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, s.samples[(size_t) i]);
                        WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), s.sampleRate, 1, 24, {}, 0));
                        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    };
                    const File rf ("/tmp/mshome/match ref.wav"), vf ("/tmp/mshome/match vocal.wav");
                    write (mv::synthesize (rs), rf);
                    write (mv::synthesize (vs), vf);
                    auto rt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    rt->setName ("Ref vocal (demo)");
                    rt->insertWaveClip ("ref", rf, { { te::TimePosition::fromSeconds (1.0), te::TimeDuration::fromSeconds (te::AudioFile (project.engine, rf).getLength()) }, {} }, false);
                    auto vt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    vt->setName ("Lead Vox");
                    auto clip = vt->insertWaveClip ("Lead Vox take 3", vf, { { te::TimePosition::fromSeconds (1.0), te::TimeDuration::fromSeconds (te::AudioFile (project.engine, vf).getLength()) }, {} }, false);
                    check (clip != nullptr, "the vocal clip is on the timeline");
                    if (clip == nullptr) { std::cout << "MATCHREF failed=" << failed << std::endl; return; }
                    project.getSelection().selectOnly (clip.get());
                    matchToReference();
                    check (matchPanel != nullptr, "the dialog opens");
                    if (matchPanel == nullptr) { std::cout << "MATCHREF failed=" << failed << std::endl; return; }
                    check (matchPanel->analysing(), "the reference track was picked by its name and the analysis started");
                    const auto t0 = Time::getMillisecondCounterHiRes();
                    matchPanel->waitForWork();
                    std::cout << "MATCHREF analysis " << String ((Time::getMillisecondCounterHiRes() - t0) / 1000.0, 2) << " s" << std::endl;
                    check (matchPanel->hasResult(), "notes found");
                    const auto& an = matchPanel->analysis();
                    std::cout << "MATCHREF key " << an.keyName() << ", octave " << an.octaveCents << ", " << matchPanel->statsText() << std::endl;
                    int tuned = 0, keptOther = 0, other = 0;
                    for (auto& n : an.notes)
                    {
                        std::cout << "MATCHREF note " << String (n.note.start, 2) << " " << mv::decisionName (n.decision) << " user " << String (n.userCents, 1)
                                  << " ref " << String (n.refCents, 1) << " -> " << String (n.targetCents, 1) << std::endl;
                        if (n.decision == mv::MatchDecision::tuned) ++tuned;
                        if (std::abs (n.userCents - n.refCents) > 200) { ++other; if (n.decision == mv::MatchDecision::kept) ++keptOther; }
                    }
                    check (tuned >= 8, "the out-of-tune notes are tuned (" + String (tuned) + ")");
                    check (other >= 1 && keptOther == other, "the note sung a third away is kept");
                    if (auto* w = matchPanel->findParentComponentOfClass<DocumentWindow>())
                    {
                        auto img = w->createComponentSnapshot (w->getLocalBounds(), true, 2.0f);
                        File png ("/tmp/mshome/matchref.png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                    }
                    check (matchPanel->analysis().timingAvailable(), "Timing is offered (the reference is a track of the project)");
                    matchPanel->setTiming (2);
                    std::cout << "MATCHREF with Timing tight: " << matchPanel->statsText() << std::endl;
                    check (matchPanel->statsText().contains ("note starts moved"), "Timing moves the late note starts");
                    if (auto* w = matchPanel->findParentComponentOfClass<DocumentWindow>())
                    {
                        auto img = w->createComponentSnapshot (w->getLocalBounds(), true, 2.0f);
                        File png ("/tmp/mshome/matchref_timing.png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                    }
                    matchPanel->setTiming (0);
                    matchPanel->pressRender();
                    matchPanel->waitForWork();
                    auto* wc = dynamic_cast<te::WaveAudioClip*> (clip.get());
                    check (wc->state.getChildWithName (te::IDs::TAKES).getNumChildren() == 2, "two takes: the original and the matched one");
                    check (TrackHelpers::currentTake (*wc) == 1, "the clip plays the matched take");
                    check (wc->getOriginalFile().getFileName().contains ("matched"), "the matched file: " + wc->getOriginalFile().getFileName());
                    // the result measured: the tuned notes' centres in the new file against the reference
                    {
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (wc->getOriginalFile()));
                        mv::Signal s; s.sampleRate = r ? r->sampleRate : 44100.0;
                        if (r) { AudioBuffer<float> b (1, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true); s.samples.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples()); }
                        const auto tr = mv::PYin().analyse (s);
                        double before = 0, after = 0; int cnt = 0;
                        for (auto& n : an.notes)
                        {
                            if (n.decision != mv::MatchDecision::tuned) continue;
                            std::vector<double> c;
                            const int len = n.note.lastFrame - n.note.firstFrame;
                            for (int k = n.note.firstFrame + len / 4; k <= n.note.lastFrame - len / 4 && k < (int) tr.frames.size(); ++k)
                                if (tr.frames[(size_t) k].voiced) c.push_back (tr.frames[(size_t) k].cents);
                            if (c.empty()) continue;
                            std::sort (c.begin(), c.end());
                            before += std::abs (n.userCents - n.refCents); after += std::abs (c[c.size() / 2] - n.refCents); ++cnt;
                        }
                        std::cout << "MATCHREF tuned notes: " << cnt << ", before " << String (before / jmax (1, cnt), 1) << " c off, after (100 %, measured in the new file) "
                                  << String (after / jmax (1, cnt), 1) << " c off" << std::endl;
                        check (cnt > 0 && after < before * 0.4, "the tuned notes moved toward the reference");
                    }
                    // by hand (2026-11-10): a note dragged two semitones up; Live on the track: the clip's live take
                    // follows every edit (one take, written again)
                    {
                        int pick = -1;
                        for (int i = 0; i < (int) an.notes.size(); ++i) if (an.notes[(size_t) i].decision == mv::MatchDecision::tuned && an.notes[(size_t) i].note.end - an.notes[(size_t) i].note.start > 0.25) { pick = i; break; }
                        check (pick >= 0, "a tuned note to drag");
                        if (pick >= 0)
                        {
                            const double want = an.notes[(size_t) pick].targetCents + 200.0;
                            matchPanel->setLive (true);
                            matchPanel->dragNoteTo (pick, want);
                            check (std::abs (matchPanel->analysis().notes[(size_t) pick].targetCents - want) < 0.5, "the dragged note's target is where it was dropped");
                            matchPanel->waitUntilIdle();
                            check (matchPanel->liveRenders() == 1, "live: the track was rendered (" + String (matchPanel->liveRenders()) + ")");
                            const int takes1 = wc->state.getChildWithName (te::IDs::TAKES).getNumChildren();
                            check (takes1 == 3 && wc->getOriginalFile().getFileName().contains ("live"), "live: one live take (" + String (takes1) + " takes, " + wc->getOriginalFile().getFileName() + ")");
                            // the dragged note measured in the live take
                            auto pitchOf = [&] (const File& f, const mv::MatchNote& n)
                            {
                                AudioFormatManager fm; fm.registerBasicFormats();
                                std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
                                mv::Signal s; s.sampleRate = r ? r->sampleRate : 44100.0;
                                if (r) { AudioBuffer<float> b (1, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true); s.samples.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples()); }
                                const auto tr = mv::PYin().analyse (s);
                                std::vector<double> c;
                                const int len = n.note.lastFrame - n.note.firstFrame;
                                for (int k = n.note.firstFrame + len / 4; k <= n.note.lastFrame - len / 4 && k < (int) tr.frames.size(); ++k)
                                    if (tr.frames[(size_t) k].voiced) c.push_back (tr.frames[(size_t) k].cents);
                                if (c.empty()) return 0.0;
                                std::sort (c.begin(), c.end()); return c[c.size() / 2];
                            };
                            const auto& np = matchPanel->analysis().notes[(size_t) pick];
                            const double got = pitchOf (wc->getOriginalFile(), np);
                            std::cout << "MATCHREF dragged note: wanted " << String (want, 1) << ", measured in the live take " << String (got, 1) << std::endl;
                            check (std::abs (got - want) < 25.0, "the dragged note sounds where it was dropped");
                            if (auto* w = matchPanel->findParentComponentOfClass<DocumentWindow>())
                            {
                                auto img = w->createComponentSnapshot (w->getLocalBounds(), true, 2.0f);
                                File png ("/tmp/mshome/matchref_drag.png"); png.deleteFile();
                                FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                            }
                            // a second edit: the same live take written again
                            int pick2 = -1;
                            for (int i = 0; i < (int) an.notes.size(); ++i) if (i != pick && an.notes[(size_t) i].note.end - an.notes[(size_t) i].note.start > 0.25) { pick2 = i; break; }
                            if (pick2 >= 0)
                            {
                                const double want2 = matchPanel->analysis().notes[(size_t) pick2].targetCents - 100.0;
                                matchPanel->dragNoteTo (pick2, want2);
                                matchPanel->waitUntilIdle();
                                check (matchPanel->liveRenders() == 2 && wc->state.getChildWithName (te::IDs::TAKES).getNumChildren() == 3, "live: the second edit rewrote the same take");
                                const double got2 = pitchOf (wc->getOriginalFile(), matchPanel->analysis().notes[(size_t) pick2]);
                                std::cout << "MATCHREF second note: wanted " << String (want2, 1) << ", measured " << String (got2, 1) << std::endl;
                                check (std::abs (got2 - want2) < 25.0, "the live take has the second edit too");
                            }
                            matchPanel->setLive (false);
                        }
                    }
                    TrackHelpers::selectTake (*wc, 0);
                    check (wc->getOriginalFile() == vf, "Takes > 1 goes back to the original recording");
                    std::cout << "MATCHREF failed=" << failed << std::endl;
                    if (auto* w = matchPanel->findParentComponentOfClass<DocumentWindow>()) delete w;
                }); });
                // (293) a folder bus in the mixer is a full strip: meter, inserts, sends, fader; the meter does not change the sound
                if (shot.contains ("busstrip")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    auto failed = std::make_shared<int> (0);
                    auto check = [failed] (bool ok, const String& what) { std::cout << "BUSSTRIP " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++*failed; };
                    auto folder = e.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr, true);
                    folder->setName ("DRUMS");
                    auto* ft = dynamic_cast<te::FolderTrack*> (folder.get());
                    for (auto* n : { "Kick", "Hats" }) { auto t = e.insertNewAudioTrack (te::TrackInsertPoint (folder.get(), nullptr), nullptr); t->setName (n); }
                    e.getUndoManager().beginNewTransaction ("busstrip test");
                    const int undoBefore = e.getUndoManager().getNumActionsInCurrentTransaction();
                    if (! mixerVisible) toggleMixer();
                    Timer::callAfterDelay (1200, [this, ft, failed, check, undoBefore]
                    {
                        auto& e = project.getEdit();
                        ChannelStrip* strip = nullptr;
                        std::function<void (Component&)> find = [&] (Component& c) { if (auto* s = dynamic_cast<ChannelStrip*> (&c); s != nullptr && s->getTrack() == ft) strip = s; for (auto* ch : c.getChildren()) find (*ch); };
                        find (mixer);
                        check (strip != nullptr, "the folder bus has a channel strip in the mixer");
                        int meters = 0; for (auto p : ft->pluginList) if (dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr) ++meters;
                        check (meters == 1, "the bus has one level meter (" + String (meters) + ")");
                        check (ft->isSubmixFolder(), "still a bus");
                        check (ft->getVolumePlugin() != nullptr && ft->pluginList.indexOf (ft->getVolumePlugin()) < ft->pluginList.size() - 1, "the meter is after the bus fader");
                        check (e.getUndoManager().getNumActionsInCurrentTransaction() == undoBefore, "adding the meter made no undo step (" + String (undoBefore) + " -> " + String (e.getUndoManager().getNumActionsInCurrentTransaction()) + ")");
                        if (strip != nullptr)
                        {
                            check (strip->isFolderBus(), "the strip knows it is a folder bus");
                            for (auto* c : strip->getChildren())
                                if (auto* cb = dynamic_cast<ComboBox*> (c); cb != nullptr && cb->getTooltip() == "Input") check (! cb->isVisible(), "no input box on a bus");
                        }
                        LevelMeter::debugDb = -8.0f;          // (the server has no audio device: the meters are made to move for the picture)
                        Timer::callAfterDelay (1500, [failed] { std::cout << "BUSSTRIP failed=" << *failed << std::endl; });
                    });
                }); });
                if (shot.contains ("folderlevel")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "FLEVEL " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    for (auto tr : te::getAudioTracks (e)) tr->setMute (true);
                    const double sr = 44100;
                    AudioBuffer<float> v (1, (int) (sr * 3)); for (int i = 0; i < v.getNumSamples(); ++i) v.setSample (0, i, 0.25f * (float) std::sin (MathConstants<double>::twoPi * 440.0 * i / sr));
                    File wf ("/tmp/mshome/flevel.wav"); wf.getParentDirectory().createDirectory(); wf.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (wf), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (v, 0, v.getNumSamples()); }
                    auto rms = [&]
                    {
                        te::Renderer::Parameters p (e);
                        p.destFile = File ("/tmp/mshome/flevel mix.wav"); p.destFile.deleteFile();
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat(); p.bitDepth = 32; p.sampleRateForAudio = sr;
                        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (3.0) };
                        p.tracksToDo = te::toBitSet (te::getAllTracks (e)); p.usePlugins = true;
                        String err; auto f = RenderView::render (p, err);
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
                        AudioBuffer<float> m (2, r ? (int) r->lengthInSamples : 0); if (r) r->read (&m, 0, m.getNumSamples(), 0, true, true);
                        double acc = 0; int n = 0;
                        for (int i = (int) (0.5 * sr); i < jmin (m.getNumSamples(), (int) (2.5 * sr)); ++i) { acc += m.getSample (0, i) * m.getSample (0, i); ++n; }
                        return n > 0 ? 10.0 * std::log10 (acc / n + 1e-20) : -200.0;
                    };
                    te::Track::Ptr busKeep;
                    for (bool bus : { true, false })
                    {
                        const String kind = bus ? "bus folder" : "plain folder";
                        auto folder = e.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr, bus);
                        auto* ft = dynamic_cast<te::FolderTrack*> (folder.get());
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (folder.get(), nullptr), nullptr);
                        t->insertWaveClip ("tone", wf, { { te::TimePosition(), te::TimeDuration::fromSeconds (3.0) }, {} }, false);
                        check (t->getParentFolderTrack() == ft, kind + ": the track is inside");
                        check (TrackHelpers::hasFolderLevel (*ft), kind + ": has a level (" + String (ft->getVolumePlugin() ? "Volume & Pan" : "VCA") + ")");
                        TrackHelpers::setFolderLevelDb (*ft, 0.0f);
                        const double a = rms();
                        TrackHelpers::setFolderLevelDb (*ft, -12.0f);
                        const double b = rms();
                        std::cout << "FLEVEL " << kind << ": 0 dB -> " << String (a, 2) << " dB RMS, -12 dB -> " << String (b, 2) << " dB RMS, difference " << String (a - b, 2) << " dB" << std::endl;
                        check (std::abs ((a - b) - 12.0) < 0.3, kind + ": -12 dB on the folder makes the mix 12 dB lower");
                        // the arrange fader's slider position: 0.5 down from 0 dB
                        TrackHelpers::setFolderSliderPos (*ft, te::decibelsToVolumeFaderPosition (-6.0f));
                        check (std::abs (TrackHelpers::folderLevelDb (*ft) + 6.0f) < 0.1f, kind + ": the fader position sets -6 dB (" + String (TrackHelpers::folderLevelDb (*ft), 2) + ")");
                        TrackHelpers::setFolderLevelDb (*ft, 0.0f);
                        if (bus)
                        {
                            const int slot = TrackHelpers::nextSlot (e, ft);
                            check (slot >= 1, "bus folder: the next insert slot is an effect slot (" + String (slot) + ")");
                            if (auto pl = e.getPluginCache().createNewPlugin (MaxGlowPlugin::xmlTypeName, {}))
                            {
                                TrackHelpers::insertAtSlot (e, ft, pl, slot);
                                check (ft->pluginList.indexOf (pl.get()) < ft->pluginList.indexOf (ft->getVolumePlugin()), "bus folder: Max Glow goes before the bus fader");
                                check (ft->isSubmixFolder(), "bus folder: still a bus");
                                const double g = rms();
                                std::cout << "FLEVEL bus with Max Glow: " << String (g, 2) << " dB RMS" << std::endl;
                                check (g > -200.0, "bus folder: plays with Max Glow on it");
                            }
                            else check (false, "Max Glow made");
                        }
                        if (bus) { ft->setName ("AUTO FX"); busKeep = ft; ft->setMute (true); } else { t->setMute (true); ft->setMute (true); }
                    }
                    if (busKeep != nullptr) { busKeep->setMute (false); project.selectTrack (busKeep.get()); }
                    rebindStrips();
                    std::cout << "FLEVEL side strip for the selected bus folder: " << (sideFolder != nullptr && sideFolder->isVisible() ? "shown" : "MISSING") << std::endl;
                    if (sideFolder == nullptr || ! sideFolder->isVisible()) ++failed;
                    std::cout << "FLEVEL done failed=" << failed << std::endl;
                }); });
                // (2026-11-09) Komplete Kontrol: what goes to the keyboard and what its buttons / knobs do (messages fed in)
                if (shot.contains ("kktest")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    static int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "KK " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    check (KK::meterValue (0.0f) == 106 && KK::meterValue (-12.0f) == 68 && KK::meterValue (6.0f) == 127 && KK::meterValue (-24.0f) == 38
                           && KK::meterValue (-48.0f) == 16 && KK::meterValue (-300.0f) == 1 && KK::meterValue (-6.0f) == 87,
                           "meter scale (0 dB " + String (KK::meterValue (0.0f)) + ", -6 dB " + String (KK::meterValue (-6.0f)) + ")");
                    check (KK::panValue (0.0f) == 64 && KK::panValue (-1.0f) == 0 && KK::panValue (1.0f) == 127 && KK::panText (-0.2f) == "20% L", "pan value / text");
                    check (KK::signedStep (1) == 1 && KK::signedStep (127) == -1 && KK::signedStep (64) == -64, "signed knob steps");
                    check (KK::isDawPort ("Komplete Kontrol DAW - 1") && KK::isDawPort ("Komplete Kontrol A DAW") && ! KK::isDawPort ("Komplete Kontrol - 1"), "DAW port names");
                    auto& d = *kk;
                    static std::vector<MidiMessage> sent;
                    d.sendHook = [] (const MidiMessage& m) { sent.push_back (m); };
                    static StringArray called;
                    auto realAction = d.action;
                    d.action = [] (const char* a) { called.add (a); };
                    // 12 tracks: two banks
                    while (d.tracks().size() < 12) e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto list = d.tracks();
                    list[0]->setName (CharPointer_UTF8 ("Qo\xe2\x80\x98shiq vokal"));
                    project.selectTrack (list[0]);
                    d.simulateConnected();
                    auto findSx = [&] (int cmd, int slot) -> String
                    {
                        for (auto it = sent.rbegin(); it != sent.rend(); ++it)
                            if (it->isSysEx() && it->getSysExDataSize() >= 12)
                            {
                                auto* b = it->getSysExData();
                                if (b[0] == 0x00 && b[1] == 0x21 && b[2] == 0x09 && b[9] == cmd && b[11] == slot)
                                    return String (b[10]) + ":" + String::createStringFromData (b + 12, it->getSysExDataSize() - 12);
                            }
                        return "none";
                    };
                    auto lastCc = [&] (int cmd) { for (auto it = sent.rbegin(); it != sent.rend(); ++it) if (it->isController() && it->getControllerNumber() == cmd) return it->getControllerValue(); return -1; };
                    check (findSx (KK::trackName, 0) == "0:Qo'shiq vokal", "track name on the screen, ASCII (" + findSx (KK::trackName, 0) + ")");
                    check (findSx (KK::trackSelected, 0) == "1:", "slot 1 shown as selected");
                    check (findSx (KK::trackAvail, 0) == String (list[0]->isFolderTrack() ? 4 : TrackHelpers::isInstrumentTrack (*list[0]) ? 2 : 3) + ":", "slot 1 type (" + findSx (KK::trackAvail, 0) + ")");
                    int a = -1, b = -1;
                    for (int k = 0; k < 8; ++k) if (dynamic_cast<te::AudioTrack*> (list[k]) != nullptr) { if (a < 0) a = k; else if (b < 0) b = k; }
                    check (findSx (KK::trackVolumeText, 0) == "0:0.0 dB" && lastCc (KK::knobVolume0) == 106, "volume text and knob position (" + findSx (KK::trackVolumeText, 0) + ")");
                    check (lastCc (KK::navBanks) == 2, "bank lights: only right (" + String (lastCc (KK::navBanks)) + ")");
                    check (lastCc (KK::stop) == 1 && lastCc (KK::play) == 0, "transport lights stopped");
                    // buttons
                    for (int c : { (int) KK::play, (int) KK::rec, (int) KK::loop, (int) KK::metro, (int) KK::undo, (int) KK::redo, (int) KK::tempo, (int) KK::quantize, (int) KK::clear })
                        d.handle (MidiMessage::controllerEvent (16, c, 1));
                    check (called.joinIntoString (",") == "playStop,record,toggleLoop,toggleClick,undo,redo,tapTempo,quantize,deleteItems", "buttons: " + called.joinIntoString (","));
                    called.clear();
                    d.handle (MidiMessage::controllerEvent (16, KK::stop, 1));
                    check (called.joinIntoString (",") == "goStart", "Stop while stopped = to the start");
                    called.clear();
                    d.handle (MidiMessage::controllerEvent (16, KK::navClips, 1)); d.handle (MidiMessage::controllerEvent (16, KK::navClips, 127));
                    check (called.joinIntoString (",") == "nextMarker,prevMarker", "encoder left / right = markers");
                    // knobs (Mixer view)
                    auto* v0 = dynamic_cast<te::AudioTrack*> (list[a])->getVolumePlugin();
                    const float before = v0->getVolumeDb();
                    d.handle (MidiMessage::controllerEvent (16, KK::knobVolume0 + a, 10));
                    const float up = v0->getVolumeDb();
                    d.handle (MidiMessage::controllerEvent (16, KK::knobVolume0 + a, 128 - 10));
                    check (up > before + 0.5f && std::abs (v0->getVolumeDb() - before) < 0.05f, "knob " + String (a + 1) + " volume +10 steps " + String (before, 2) + " -> " + String (up, 2) + " dB, back " + String (v0->getVolumeDb(), 2));
                    auto* v1 = dynamic_cast<te::AudioTrack*> (list[b])->getVolumePlugin();
                    d.handle (MidiMessage::controllerEvent (16, KK::knobPan0 + b, 20));
                    check (std::abs (v1->getPan() - 0.2f) < 0.01f, "knob " + String (b + 1) + " pan +20 = " + String (v1->getPan(), 2));
                    v1->setPan (0.0f);
                    // mute / solo / select from the screen buttons
                    d.handle (MidiMessage::controllerEvent (16, KK::trackMuted, 2));
                    check (list[2]->isMuted (false), "mute slot 3");
                    list[2]->setMute (false);
                    d.handle (MidiMessage::controllerEvent (16, KK::selSolo, 1));
                    check (list[0]->isSolo (false), "Solo button = the selected track");
                    list[0]->setSolo (false);
                    d.handle (MidiMessage::controllerEvent (16, KK::navTracks, 1));
                    check (project.selectedTrack.get() == list[1], "encoder right = next track");
                    d.handle (MidiMessage::controllerEvent (16, KK::trackSelected, 5));
                    check (project.selectedTrack.get() == list[5], "touch a track on the screen = select it");
                    // the second bank
                    d.handle (MidiMessage::controllerEvent (16, KK::navBanks, 1));
                    sent.clear();
                    d.handle (MidiMessage::controllerEvent (16, KK::trackMuted, 0));   // (also makes it send the bank)
                    list[8]->setMute (false);
                    check (d.bankStart() == 8, "bank right = tracks 9-16 (start " + String (d.bankStart()) + ")");
                    // update happens on the timer: wait two ticks
                    Timer::callAfterDelay (200, [&d, list, findSx, lastCc, check, realAction] () mutable
                    {
                        check (findSx (KK::trackName, 0) == "0:" + list[8]->getName(), "second bank, slot 1 = track 9 (" + findSx (KK::trackName, 0) + ")");
                        check (findSx (KK::trackAvail, 5) == "0:", "slots after the last track are empty (" + findSx (KK::trackAvail, 5) + ")");
                        check (lastCc (KK::navBanks) == 1, "bank lights: only left");
                        check (KompleteKontrolDriver::instanceOf (*list[0]).isEmpty(), "no Komplete Kontrol plugin = no instance");
                        d.sendHook = nullptr; d.action = realAction;
                        std::cout << "KK done failed=" << failed << std::endl;
                    });
                }); });
                // (2026-11-09) Settings rebuilt: 12 pages in order, every setting on a page, the new settings do what they say
                if (shot.contains ("settingstest")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this] {
                    static bool ran = false; if (ran) return; ran = true;
                    static int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "SETT " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    auto& st = Prefs::S();
                    const auto secs = st.sections();
                    check (secs == Prefs::Store::pageOrder(), "pages: " + secs.joinIntoString (" | "));
                    PrefsUI::SettingsWindow w;
                    w.setSize (1040, 720);
                    int rows = 0, defsShown = 0;
                    for (auto& d : st.all()) if (! d.advanced) ++defsShown;
                    for (auto& sec : secs) { w.showSection (sec); rows += w.numVisibleRows(); if (w.numVisibleRows() == 0) check (false, "page " + sec + " is empty"); }
                    check (rows == defsShown, "every setting is on a page: " + String (rows) + " rows, " + String (defsShown) + " settings");
                    w.showSection ("General");
                    check (w.cardTitles().joinIntoString (",") == "Startup,New projects,Saving,Backups", "General groups: " + w.cardTitles().joinIntoString (","));
                    check (w.numSideBySide() >= 2, "Saving and Backups side by side (" + String (w.numSideBySide()) + " half-width cards)");
                    w.setSearch ("scroll");
                    check (w.cardTitles().joinIntoString (",").contains ("Playback & Playhead"), "search 'scroll' finds Scroll in Play (" + w.cardTitles().joinIntoString (",") + ")");
                    auto& e = project.getEdit();
                    // new track fader
                    st.set ("mix.newTrackDb", 1);
                    auto nt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    TrackHelpers::addDefaultEq (e, nt.get());
                    check (std::abs (nt->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.05f, "new track fader -6 dB (" + String (nt->getVolumePlugin()->getVolumeDb(), 2) + ")");
                    st.reset ("mix.newTrackDb");
                    // exclusive solo
                    st.set ("mix.soloExclusive", true);
                    auto t2 = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    nt->setSolo (true); t2->setSolo (true);
                    check (t2->isSolo (false) && ! nt->isSolo (false), "exclusive solo: the second solo un-solos the first");
                    t2->setSolo (false);
                    st.reset ("mix.soloExclusive");
                    nt->setSolo (true); t2->setSolo (true);
                    check (t2->isSolo (false) && nt->isSolo (false), "normal solo adds");
                    nt->setSolo (false); t2->setSolo (false);
                    // short fade length
                    st.set ("edit.fadeMs", 12.0);
                    AudioBuffer<float> b (1, 44100); b.clear();
                    File wf ("/tmp/mshome/sett_fade.wav"); wf.getParentDirectory().createDirectory(); wf.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (wf), 44100, 1, 24, {}, 0)); wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto clip = nt->insertWaveClip ("f", wf, { { te::TimePosition::fromSeconds (20.0), te::TimeDuration::fromSeconds (1.0) }, {} }, false);
                    st.set ("rec.preRoll", 2);
                    Timer::callAfterDelay (300, [this, clip, check, &st] () mutable
                    {
                        check (std::abs (clip->getFadeIn().inSeconds() - 0.012) < 1.0e-4, "short fade 12 ms (" + String (clip->getFadeIn().inSeconds() * 1000.0, 2) + " ms)");
                        st.reset ("edit.fadeMs");
                        auto list = PluginChoice::all (project.engine);
                        st.set ("plugins.prefer", 1);
                        auto list2 = PluginChoice::all (project.engine);
                        check (list2.size() <= list.size() && list2.size() > 10, "plugin list with 'Only VST3' (" + String (list.size()) + " -> " + String (list2.size()) + ")");
                        st.reset ("plugins.prefer");
                        project.newProject (false);
                        check ((int) project.getEdit().state.getProperty ("maxPreRoll", 0) == 2, "new project pre-roll 2 bars");
                        st.reset ("rec.preRoll");
                        st.set ("maxcomp.classic", true); st.reset ("maxcomp.classic");
                        std::cout << "SETT done failed=" << failed << std::endl;
                    });
                }); });
                // (2026-11-09) the Startup window: two saved projects in Recent, their pictures and facts, New closes it
                if (shot.contains ("startupwin")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this]
                {
                    File dir ("/tmp/mshome/startup"); dir.createDirectory();
                    for (auto n : { "Song B", "Song A" }) { project.waitForWrites(); project.saveAs (dir.getChildFile (String (n) + ".maxs")); project.waitForWrites(); }
                    // as at start: the main window waits hidden until a choice is made (user 2026-11-09 18:50)
                    if (auto* top = getTopLevelComponent()) top->setVisible (false);
                    if (showStartup) showStartup();
                    Timer::callAfterDelay (1500, [this]
                    {
                        std::cout << "STARTUPWIN main window while the Startup window is up: " << (getTopLevelComponent()->isVisible() ? "visible (FAILED)" : "hidden (ok)") << std::endl;
                        StartupWindow* sw = nullptr;
                        for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
                            if (auto* c = Desktop::getInstance().getComponent (i))
                                if (auto* dw = dynamic_cast<DocumentWindow*> (c)) if (auto* x = dynamic_cast<StartupWindow*> (dw->getContentComponent())) sw = x;
                        if (sw == nullptr) { std::cout << "STARTUPWIN FAILED no window" << std::endl; return; }
                        sw->readAllNow();
                        std::cout << "STARTUPWIN cards " << sw->numCards() << ": " << sw->cardText (0) << " / " << sw->cardText (1) << std::endl;
                        auto img = sw->createComponentSnapshot (sw->getLocalBounds(), true, 2.0f);
                        File png ("/tmp/startup_window.png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                        const bool ok = sw->numCards() >= 2 && sw->cardText (0).contains ("BPM");
                        sw->press ("new");
                        Timer::callAfterDelay (500, [this, ok]
                        {
                            std::cout << "STARTUPWIN main window after New: " << (getTopLevelComponent()->isVisible() ? "on screen (ok)" : "hidden (FAILED)") << std::endl;
                            bool still = false;
                            for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
                                if (auto* dw = dynamic_cast<DocumentWindow*> (Desktop::getInstance().getComponent (i))) if (dynamic_cast<StartupWindow*> (dw->getContentComponent())) still = true;
                            std::cout << "STARTUPWIN " << (ok && ! still ? "ok" : "FAILED") << " (cards with facts, New closes it: " << (still ? "still open" : "closed") << ")" << std::endl;
                        });
                    });
                }); });
                // (2026-11-09) the menu bar as text: every item, its tick and its key (design/menu_ticks.png)
                if (shot.contains ("menudump")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this]
                {
                    auto names = getMenuBarNames();
                    std::function<void (const PopupMenu&, const String&)> dump = [&] (const PopupMenu& pm, const String& indent)
                    {
                        for (PopupMenu::MenuItemIterator it (pm); it.next();)
                        {
                            auto& i = it.getItem();
                            if (i.isSeparator) { std::cout << "MENU " << indent << "----" << std::endl; continue; }
                            if (i.isSectionHeader) { std::cout << "MENU " << indent << "[" << i.text << "]" << std::endl; continue; }
                            bool ticked = i.isTicked;
                            String text = i.text;
                            if (i.commandManager != nullptr)
                            {
                                ApplicationCommandInfo info (i.itemID);
                                if (auto* t = i.commandManager->getTargetForCommand (i.itemID, info)) { (void) t; ticked = (info.flags & ApplicationCommandInfo::isTicked) != 0; if (text.isEmpty()) text = info.shortName; }
                            }
                            std::cout << "MENU " << indent << (ticked ? "[x] " : "[ ] ") << text << (i.subMenu != nullptr ? "  >" : "") << std::endl;
                            if (i.subMenu != nullptr && indent.length() < 4) dump (*i.subMenu, indent + "    ");
                        }
                    };
                    for (int k = 0; k < names.size(); ++k) { std::cout << "MENU == " << names[k] << std::endl; dump (getMenuForIndex (k, names[k]), {}); }
                    std::cout << "MENU done" << std::endl;
                }); });
                // (21:09) a clip let go on the global lanes: tempo from that bar, a marker, the key; the lane under a point
                if (shot.contains ("globaldrop")) Timer::callAfterDelay (1800, [this] { MessageManager::callAsync ([this]
                {
                    auto& e = project.getEdit();
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "GDROP " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    GlobalLanes::setOpen (true);
                    for (int i = 0; i < GlobalLanes::numLanes; ++i) GlobalLanes::setShown (i, true);
                    arrange.globalChanged();
                    e.tempoSequence.getTempo (0)->setBpm (120.0);
                    // 16 s of a beat at 100 BPM: a click and an A (220 Hz) a beat
                    const double sr = 44100;
                    AudioBuffer<float> b (1, (int) (sr * 16)); b.clear();
                    for (int k = 0; k * 0.6 < 15.9; ++k)
                        for (int i = 0; i < (int) (0.25 * sr); ++i)
                        {
                            const int j = (int) (k * 0.6 * sr) + i; if (j >= b.getNumSamples()) break;
                            const double env = std::exp (-i / (0.05 * sr));
                            b.setSample (0, j, (float) (env * (0.6 * (i < 200 ? 1.0 : 0.0) + 0.4 * std::sin (MathConstants<double>::twoPi * 220.0 * i / sr) + 0.2 * std::sin (MathConstants<double>::twoPi * 277.18 * i / sr) + 0.2 * std::sin (MathConstants<double>::twoPi * 329.63 * i / sr))));
                        }
                    File f ("/tmp/mshome/drop beat.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); t->setName ("Drop");
                    const double bar3 = e.tempoSequence.toTime (te::BeatPosition::fromBeats (8.0)).inSeconds();
                    auto c = t->insertWaveClip ("beat", f, { { te::TimePosition::fromSeconds (bar3), te::TimeDuration::fromSeconds (16.0) }, {} }, false);
                    globalDrop (GlobalLanes::tempo, *c, bar3 + 0.2);
                    const double before = e.tempoSequence.getBpmAt (te::TimePosition::fromSeconds (1.0)), atBar3 = e.tempoSequence.getBpmAt (te::TimePosition::fromSeconds (bar3 + 1.0));
                    check (std::abs (before - 120.0) < 0.01 && std::abs (atBar3 - 100.0) < 1.5, "tempo: before bar 3 " + String (before, 2) + " BPM, from bar 3 " + String (atBar3, 2) + " (the clip: 100) - " + statusMessage);
                    const int markersBefore = e.getMarkerManager().getMarkers().size();
                    globalDrop (GlobalLanes::markers, *c, bar3);
                    check (e.getMarkerManager().getMarkers().size() == markersBefore + 1, "a marker at the clip's start");
                    globalDrop (GlobalLanes::signature, *c, bar3);
                    check (e.state.getProperty ("maxKey").toString().isNotEmpty(), "the key from the clip: " + e.state.getProperty ("maxKey").toString() + " - " + statusMessage);
                    // the lane under a screen point: the tempo lane's middle
                    if (GlobalDrop::laneAt)
                    {
                        auto* top = getTopLevelComponent(); (void) top;
                        Point<int> p (arrange.getScreenX() + arrange.getWidth() / 2, 0);
                        int found = -1;
                        for (int y = arrange.getScreenY(); y < arrange.getScreenY() + 300 && found != GlobalLanes::tempo; ++y) { p.y = y; found = GlobalDrop::laneAt (p); }
                        check (found == GlobalLanes::tempo, "a clip over the tempo lane finds it (" + String (found) + ")");
                    }
                    e.getUndoManager().undo(); e.getUndoManager().undo(); e.getUndoManager().undo();
                    check (std::abs (e.tempoSequence.getBpmAt (te::TimePosition::fromSeconds (bar3 + 1.0)) - 120.0) < 0.01, "Undo: the tempo is back");
                    GlobalLanes::setOpen (false); arrange.globalChanged();
                    std::cout << "GDROP done, failed=" << failed << std::endl;
                }); });
                // the Smart Inspector (21:27): a vocal with Max Breath, its clip; the loudness of a 997 Hz sine at -20 dBFS
                // (BS.1770: one channel at 0 dBFS reads -3.01 LUFS, so -23.01)
                // (277) the inspector's chain and sends: a vocal track with two plug-ins, a reverb bus and a send to it
                if (shot.contains ("inspsends")) Timer::callAfterDelay (1500, [this]
                {
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); t->setName ("PARIYO VC MELO");
                    if (auto pl = e.getPluginCache().createNewPlugin (MaxBreathPlugin::xmlTypeName, {})) t->pluginList.insertPlugin (pl, 0, nullptr);
                    if (auto pl = e.getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {})) t->pluginList.insertPlugin (pl, 1, nullptr);
                    project.selectTrack (t.get());
                    project.makeBus ("Reverb Bus 1", 0, te::ReverbPlugin::xmlTypeName, TrackPalette::named ("Slate"));
                    project.selectTrack (t.get());
                    if (auto s = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                    { s->busNumber = 0; t->pluginList.insertPlugin (*s, t->pluginList.indexOf (t->getVolumePlugin()) + 1, nullptr); s->setGainDb (-12.0f); }
                    resized(); repaint();
                });
                if (shot.contains ("smartinsp")) Timer::callAfterDelay (1800, [this, shot] { MessageManager::callAsync ([this, shot]
                {
                    auto& e = project.getEdit();
                    int failed = 0;
                    auto check = [&] (bool ok, const String& what) { std::cout << "SMARTI " << (ok ? "ok " : "FAILED ") << what << std::endl; if (! ok) ++failed; };
                    const double sr = 48000;
                    AudioBuffer<float> b (1, (int) (sr * 10));
                    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, (float) (0.1 * std::sin (MathConstants<double>::twoPi * 997.0 * i / sr)));
                    File f ("/tmp/mshome/smart sine.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); t->setName ("Lead Vox");
                    auto c = t->insertWaveClip ("Lead Vox 3", f, { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (10.0) }, {} }, false);
                    if (auto pl = e.getPluginCache().createNewPlugin (MaxBreathPlugin::xmlTypeName, {})) t->pluginList.insertPlugin (pl, 0, nullptr);
                    if (auto pl = e.getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {})) t->pluginList.insertPlugin (pl, -1, nullptr);
                    auto [lufs, peak] = SmartInspector::measureNow (*c);
                    check (std::abs (lufs + 23.01) < 0.2 && std::abs (peak + 20.0) < 0.05, "loudness " + String (lufs, 2) + " LUFS (BS.1770: -23.01), peak " + String (peak, 2) + " dBFS");
                    project.selectTrack (t.get());
                    project.getSelection().selectOnly (c.get());
                    smartInspector.readTempoKey (c.get());
                    resized();
                    auto pic = [this] (const String& name)
                    {
                        auto img = smartInspector.createComponentSnapshot (smartInspector.getLocalBounds().withHeight (jmax (smartInspector.getHeight(), smartInspector.idealHeight())), true, 2.0f);
                        File png ("/tmp/smart_" + name + ".png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                    };
                    auto d = smartInspector.describe();
                    std::cout << d;
                    // 1. an audio clip: its own controls (the old inspector's), analysis, source, actions; no chain
                    check (d.contains ("Gain") && d.contains ("Transpose") && d.contains ("Fade in curve") && d.contains ("Follow") && d.contains ("Loudness")
                           && d.contains ("Auto FX") && d.contains ("File = smart sine.wav") && d.contains ("Max Breath"), "audio clip: controls, analysis, source, actions, and its track's chain under them (19:38)");
                    check (smartInspector.setControl ("Gain", 3.0) && std::abs (c->getGainDB() - 3.0f) < 0.01f, "Gain in the inspector -> the clip +3 dB");
                    check (smartInspector.setControl ("Transpose", 2.0) && std::abs (c->getPitchChange() - 2.0f) < 0.01f, "Transpose +2");
                    const bool m0 = c->isMuted();
                    check (smartInspector.clickChip ("Mute") && c->isMuted() != m0, "Mute chip");
                    c->setMuted (m0);
                    pic ("clip");
                    // 2. a MIDI clip: notes and chords
                    auto mt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); mt->setName ("Keys");
                    auto mcp = mt->insertMIDIClip ("Keys 1", { te::TimePosition::fromSeconds (0.0), te::TimePosition::fromSeconds (4.0) }, nullptr);
                    for (int n : { 48, 51, 55 }) mcp->getSequence().addNote (n, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
                    for (int n : { 44, 48, 51 }) mcp->getSequence().addNote (n, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (2.0), 90, 0, nullptr);
                    project.getSelection().selectOnly (mcp.get());
                    d = smartInspector.describe();
                    std::cout << d;
                    check (d.contains ("Quantize") && d.contains ("Velocity") && d.contains ("Notes = 6") && d.contains ("Chords = Cm"), "MIDI clip: quantize, velocity, notes, chords");
                    pic ("midi");
                    if (smartInspector.onAction) smartInspector.onAction ("tochords", mcp.get(), &smartInspector);
                    auto cl = Chords::list (e, false);
                    check (cl.isValid() && cl.getNumChildren() >= 2 && cl.getChild (0).getProperty (Chords::nameID).toString() == "Cm", "To Chord Track: " + String (cl.isValid() ? cl.getNumChildren() : 0) + " chords");
                    // 3. the track: chips, chain, volume
                    project.getSelection().deselectAll();
                    project.selectTrack (t.get());
                    d = smartInspector.describe();
                    std::cout << d;
                    check (d.contains ("Max Breath") && d.contains ("Max Verb") && d.contains ("[M") && d.contains ("Volume") && d.contains ("Group") && ! d.contains ("Fade in curve"), "track: chips, chain, volume, group (no clip controls)");
                    check (smartInspector.setControl ("Volume", -6.0) && std::abs (t->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.05f, "Volume in the inspector -> -6 dB");
                    check (smartInspector.clickChip ("S") && t->isSolo (false), "S chip solos the track");
                    t->setSolo (false);
                    pic ("track");
                    // the chain: drag the first plug-in below the second (design/inspector_chain_A.png)
                    {
                        Array<te::Plugin*> fx;
                        for (auto p : t->pluginList) if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr && ! p->isSynth()) fx.add (p);
                        if (fx.size() >= 2)
                        {
                            auto* first = fx[0]; auto* second = fx[1];
                            smartInspector.movePluginTo (*first, smartInspector.chainRowY (1) + 8);
                            check (t->pluginList.indexOf (first) > t->pluginList.indexOf (second), "chain: dragging the first plug-in below the second reorders the track (" + first->getName() + " after " + second->getName() + ")");
                            smartInspector.movePluginTo (*first, smartInspector.chainRowY (0) - 8);
                            check (t->pluginList.indexOf (first) < t->pluginList.indexOf (second), "chain: and back to the top");
                        }
                        else check (false, "the test track has two plug-ins");
                        auto col = getLocalArea (&smartInspector, smartInspector.getLocalBounds()).getUnion (getLocalArea (&sideStrip, sideStrip.getLocalBounds()));
                        auto img = createComponentSnapshot (col, true, 2.0f);
                        File png ("/tmp/smart_column.png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                    }
                    // From Template: the Lead Vox chain onto another track that keeps its clip
                    {
                        File tf ("/tmp/mshome/kk_template.maxtrack"); tf.deleteFile();
                        saveTrackTemplateTo (*t, tf);
                        auto t3 = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr); t3->setName ("Vox 2");
                        t3->insertWaveClip ("v2", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (2.0) }, {} }, false);
                        applyTrackTemplate (*t3, tf);
                        StringArray names; for (auto p : t3->pluginList) names.add (p->getName());
                        check (names.joinIntoString (",").contains ("Max Breath") && names.joinIntoString (",").contains ("Max Verb") && t3->getClips().size() == 1
                               && t3->getName() == "Vox 2" && t3->getVolumePlugin() != nullptr && std::abs (t3->getVolumePlugin()->getVolumeDb() + 6.0f) < 0.05f,
                               "From Template: " + names.joinIntoString (", ") + ", clip kept, volume " + String (t3->getVolumePlugin() != nullptr ? t3->getVolumePlugin()->getVolumeDb() : 99.0f, 1));
                        d = smartInspector.describe();
                        check (d.contains (String (CharPointer_UTF8 ("From Template\xe2\x80\xa6"))), "the From Template button");
                    }
                    std::cout << "SMARTI done, failed=" << failed << std::endl;
                }); });
                // the new Max Comp window (2026-11-08 21:58): a picture of it in each character, with 7 s of a vocal-like
                // signal through its core (the display's history and meters)
                if (shot.contains ("compfresh")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this]
                {
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto pl = e.getPluginCache().createNewPlugin (MaxCompPlugin::xmlTypeName, {});
                    t->pluginList.insertPlugin (pl, 0, nullptr);
                    auto* mc = dynamic_cast<MaxCompPlugin*> (pl.get());
                    if (mc == nullptr) { std::cout << "COMPFRESH no plugin" << std::endl; return; }
                    for (int ch = 0; ch < MagicComp::numChars; ++ch)
                    {
                        mc->characterV = ch;
                        mc->amount->setParameter (0.3f + 0.08f * ch, sendNotification);
                        auto& core = mc->getCore();
                        core.set (mc->settings());
                        core.prepare (44100.0);
                        const double sr = 44100;
                        AudioBuffer<float> b (2, 512);
                        for (int blk = 0; blk < (int) (7.5 * sr / 512); ++blk)
                        {
                            for (int i = 0; i < 512; ++i)
                            {
                                const double tt = (blk * 512 + i) / sr, f = std::fmod (tt, 2.4);
                                const double env = f < 1.9 ? 0.25 * (0.75 + 0.25 * std::sin (tt * 7.0)) * (std::fmod (tt, 0.45) < 0.38 ? 1.0 : 0.35) : 0.002;
                                const float v = (float) (env * std::sin (MathConstants<double>::twoPi * 220.0 * tt) + env * 0.4 * std::sin (MathConstants<double>::twoPi * 440.0 * tt));
                                b.setSample (0, i, v); b.setSample (1, i, v);
                            }
                            float* chs[2] = { b.getWritePointer (0), b.getWritePointer (1) };
                            core.process (chs, 2, 512);
                        }
                        auto ed = mc->createEditor();
                        ed->setSize (720, 456);
                        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
                        File png ("/tmp/maxcomp_fresh_" + String (ch) + ".png"); png.deleteFile();
                        FileOutputStream os (png); PNGImageFormat().writeImageToStream (img, os);
                        std::cout << "COMPFRESH " << MagicComp::charName (ch) << " GR " << core.grMeter.load() << " dB" << std::endl;
                    }
                    std::cout << "COMPFRESH done" << std::endl;
                }); });
                // a mono vocal bounced in place (2026-11-08: checked after the glue came out on the left only)
                if (shot.contains ("bouncemono")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    const double sr = 44100;
                    AudioBuffer<float> b (1, (int) (sr * 4)); b.clear();
                    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, (float) (0.3 * std::sin (MathConstants<double>::twoPi * 220.0 * i / sr)));
                    File f ("/tmp/mshome/mono bounce.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->setName ("Mono src");
                    auto c = t->insertWaveClip ("vox", f, { { te::TimePosition::fromSeconds (1.0), te::TimeDuration::fromSeconds (4.0) }, {} }, false);
                    auto& sel = project.getSelection(); sel.deselectAll(); sel.selectOnly (c.get());
                    auto* bt = bounceInPlace();
                    std::cout << "BOUNCEMONO status " << statusMessage << std::endl;
                    if (auto at = dynamic_cast<te::AudioTrack*> (bt))
                        for (auto cl : at->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (cl))
                        {
                            AudioFormatManager fm; fm.registerBasicFormats();
                            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (w->getOriginalFile()));
                            if (r == nullptr) { std::cout << "BOUNCEMONO cannot read" << std::endl; continue; }
                            AudioBuffer<float> o ((int) r->numChannels, (int) r->lengthInSamples); r->read (&o, 0, o.getNumSamples(), 0, true, true);
                            String rms; for (int ch = 0; ch < o.getNumChannels(); ++ch) rms << " ch" << ch << " " << String (Decibels::gainToDecibels (o.getRMSLevel (ch, 0, o.getNumSamples())), 1) << " dB";
                            std::cout << "BOUNCEMONO result " << (int) r->numChannels << " ch," << rms << " (source " << String (Decibels::gainToDecibels (b.getRMSLevel (0, 0, b.getNumSamples())), 1) << " dB)" << std::endl;
                        }
                });
                if (shot.contains ("gluetest")) MessageManager::callAsync ([this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    Timer::callAfterDelay (2500, [this]
                    {
                        auto& e = project.getEdit();
                        auto& sel = project.getSelection();
                        sel.deselectAll();
                        int notesBefore = 0;
                        for (auto t : te::getAudioTracks (e))
                            if (t->getName() == "Kick")
                                for (auto c : t->getClips()) if (auto m = dynamic_cast<te::MidiClip*> (c)) { sel.addToSelection (c); notesBefore += m->getSequence().getNumNotes(); }
                        // an audio clip split in two, then glued back
                        te::WaveAudioClip* w = nullptr;
                        for (auto t : te::getAudioTracks (e)) for (auto c : t->getClips()) if (! w) w = dynamic_cast<te::WaveAudioClip*> (c);
                        if (w != nullptr)
                        {
                            auto ct = dynamic_cast<te::ClipTrack*> (w->getTrack());
                            auto mid = w->getPosition().getStart() + w->getPosition().getLength() * 0.5;
                            ct->splitClip (*w, mid);
                            for (auto c : ct->getClips()) sel.addToSelection (c);
                            std::cout << "GLUE audio clips before " << ct->getClips().size() << std::endl;
                        }
                        MessageManager::callAsync ([this, notesBefore] {
                        auto& e = project.getEdit();
                        glueSelected();
                        for (auto t : te::getAudioTracks (e))
                        {
                            if (t->getName() == "Kick") { int n = 0; for (auto c : t->getClips()) if (auto m = dynamic_cast<te::MidiClip*> (c)) n += m->getSequence().getNumNotes();
                                std::cout << "GLUE kick clips " << t->getClips().size() << " notes " << notesBefore << "->" << n << std::endl; }
                            for (auto c : t->getClips()) if (auto ww = dynamic_cast<te::WaveAudioClip*> (c))
                                std::cout << "GLUE wave " << t->getName() << " " << ww->getOriginalFile().getFileName() << " len " << ww->getPosition().getLength().inSeconds() << std::endl;
                        }
                        std::cout << "GLUE status " << statusMessage << std::endl;
                        });
                    });
                });
                // a played bass loop with chord changes of its own (Am F C G, a bar each, 120 BPM) dropped on a song
                // whose chord track says Dm G C Am: every bar must come out on the song's chord root (D G C A).
                // The loop is rendered alone and the strongest low note of each bar is read back
                if (shot.contains ("chordfollow")) Timer::callAfterDelay (1500, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    e.tempoSequence.getTempo (0)->setBpm (120.0);
                    e.state.setProperty ("maxKey", "C", nullptr);
                    Chords::clear (e);
                    const char* song[] = { "Dm", "G", "C", "Am" };
                    for (int i = 0; i < 4; ++i) Chords::add (e, i * 4.0, 4.0, song[i]);
                    // the loop: a bass playing root - fifth - octave - fifth in 8ths, with a few harmonics
                    const double sr = 44100, bar = 2.0;
                    const int loopRoots[] = { 45, 41, 48, 43 };          // A2 F2 C3 G2
                    AudioBuffer<float> b (1, (int) (sr * bar * 4)); b.clear();
                    for (int k = 0; k < 4; ++k)
                        for (int n = 0; n < 8; ++n)
                        {
                            const int pat[] = { 0, 7, 12, 7, 0, 7, 12, 7 };
                            const double hz = 440.0 * std::pow (2.0, (loopRoots[k] + pat[n] - 69) / 12.0);
                            const int s0 = (int) ((k * bar + n * bar / 8) * sr), len = (int) (bar / 8 * sr * 0.95);
                            for (int i = 0; i < len; ++i)
                            {
                                const double t = i / sr, env = std::exp (-t * 4.0) * std::min (1.0, i / 200.0);
                                double v = 0; for (int hN = 1; hN <= 4; ++hN) v += std::sin (MathConstants<double>::twoPi * hz * hN * t) / hN;
                                b.addSample (0, s0 + i, (float) (0.35 * env * v));
                            }
                        }
                    File f ("/tmp/mshome/played bass 120bpm Am.wav"); f.getParentDirectory().createDirectory(); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    t->setName ("Bass loop");
                    auto c = t->insertWaveClip ("bass", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (8.0) }, {} }, false);
                    {
                        std::vector<float> m0; double r0 = 0; Warp::readMono (project.engine, f, m0, r0);
                        for (int k = 0; k < 4; ++k) { auto hm = Warp::harmonyOf (m0, r0, k * 2.0, k * 2.0 + 2.0); std::cout << "CHORDFOLLOW source bar " << (k + 1) << " plays " << (hm.root >= 0 ? Warp::names[hm.root] : "?") << (hm.minor ? "m" : "") << std::endl; }
                    }
                    auto msg = Warp::autoFollowOnInsert (*c);
                    std::cout << "CHORDFOLLOW " << msg << std::endl;
                    for (auto cl : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (cl))
                        std::cout << "CHORDFOLLOW part " << String (w->getPosition().getStart().inSeconds(), 2) << " s (offset " << String (w->getPosition().getOffset().inSeconds(), 3) << ", autoTempo " << (int) w->getAutoTempo() << ", autoPitch " << (int) w->getAutoPitch() << "): shift " << w->getPitchChange()
                                  << " st, the part plays " << w->state.getProperty ("maxPartHarmony").toString() << std::endl;
                    Timer::callAfterDelay (2500, [this, t = te::AudioTrack::Ptr (t.get())]
                    {
                        auto& e2 = project.getEdit();
                        te::Renderer::Parameters p (e2);
                        p.destFile = File ("/tmp/mshome/chordfollow.wav"); p.destFile.deleteFile();
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                        p.bitDepth = 24; p.sampleRateForAudio = 44100; p.time = { te::TimePosition(), te::TimePosition::fromSeconds (8.0) };
                        juce::Array<te::Track*> only; only.add (t.get()); p.tracksToDo = te::toBitSet (only);
                        p.usePlugins = false; p.useMasterPlugins = false;
                        te::Renderer::renderToFile ("chordfollow", p);
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (p.destFile));
                        if (r == nullptr) { std::cout << "CHORDFOLLOW no render" << std::endl; return; }
                        const char* want[] = { "D", "G", "C", "A" };
                        int right = 0;
                        std::vector<float> mono; double rate = 0;
                        Warp::readMono (project.engine, p.destFile, mono, rate);
                        for (int k = 0; k < 4; ++k)
                        {
                            // the whole bar: what it plays (the same reading as the one that moved it), and its lowest note
                            const auto hm = Warp::harmonyOf (mono, rate, k * 2.0 + 0.05, k * 2.0 + 1.95);
                            const String got = hm.root >= 0 ? String (Warp::names[hm.root]) : String ("?");
                            if (got == want[k]) ++right;
                            std::cout << "CHORDFOLLOW bar " << (k + 1) << ": song " << want[k] << ", the loop plays " << got << (hm.minor ? "m" : "") << " (" << String (hm.conf, 2) << ")" << std::endl;
                        }
                        std::cout << "CHORDFOLLOW right " << right << " / 4" << std::endl;
                    });
                });
                if (shot.contains ("stretchtest")) Timer::callAfterDelay (800, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    // clicks every 1 s; a stretch marker moves the click at 4 s to 5 s
                    const double sr = 44100; const int n = (int) (sr * 10);
                    AudioBuffer<float> b (1, n); b.clear();
                    for (int s = 0; s < 10; ++s) for (int i = 0; i < 200; ++i) b.setSample (0, s * (int) sr + i, 0.9f * (1.0f - i / 200.0f));
                    File f ("/tmp/mshome/clicks.wav"); f.deleteFile();
                    { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, n); }
                    auto& e = project.getEdit();
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto c = t->insertWaveClip ("clicks", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (10.0) }, {} }, false);
                    for (auto ot : te::getAudioTracks (e)) if (ot != t.get()) ot->setMute (true);
                    // exactly what the arrange does on ⌥⌘-click + drag
                    c->setWarpTime (true);
                    auto& wtm = c->getWarpTimeManager();
                    auto idx = wtm.insertMarker (te::WarpMarker (te::TimePosition::fromSeconds (4.0), te::TimePosition::fromSeconds (4.0)));
                    wtm.moveMarker (idx, te::TimePosition::fromSeconds (5.0));
                    std::cout << "STRETCH markers " << wtm.getMarkers().size() << " mode " << (int) c->getTimeStretchMode() << std::endl;
                    Timer::callAfterDelay (4000, [this, f, c = te::WaveAudioClip::Ptr (c.get())] { std::cout << "STRETCH audiofile " << c->getAudioFile().getFile().getFileName() << " valid " << (int) c->getAudioFile().isValid() << " msg " << c->getRenderMessage() << std::endl;
                    MessageManager::callAsync ([this, f]
                    {
                        auto& e = project.getEdit();
                        te::Renderer::Parameters p (e);
                        p.destFile = File ("/tmp/mshome/stretch_out.wav"); p.destFile.deleteFile();
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                        p.bitDepth = 24; p.sampleRateForAudio = 44100; p.time = { te::TimePosition(), te::TimePosition::fromSeconds (10.0) };
                        juce::BigInteger all; for (int i = 0; i < te::getAllTracks (e).size(); ++i) all.setBit (i);
                        p.tracksToDo = all; p.useMasterPlugins = false;
                        String err; auto out = RenderView::render (p, err);
                        AudioFormatManager fm; fm.registerBasicFormats();
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (out));
                        if (r == nullptr) { std::cout << "STRETCH no output " << err << std::endl; return; }
                        AudioBuffer<float> o ((int) r->numChannels, (int) r->lengthInSamples);
                        r->read (&o, 0, (int) r->lengthInSamples, 0, true, true);
                        String hits; double last = -1;
                        for (int i = 0; i < o.getNumSamples(); ++i)
                            if (std::abs (o.getSample (0, i)) > 0.3f && i / 44100.0 - last > 0.3) { last = i / 44100.0; hits << String (last, 2) << " "; }
                        std::cout << "STRETCH hits " << hits << std::endl;
                    }); });
                });
                if (shot.contains ("cmddraw")) Timer::callAfterDelay (700, [this] { arrange.debugCmdDraw ("Synth", 700, 905); });
                if (shot.contains ("reorder")) Timer::callAfterDelay (700, [this] { arrange.debugReorder ("Delay Bus", "Vocals"); });
                static bool sendTestDone = false; if (shot.contains ("sendtest") && ! sendTestDone && (sendTestDone = true)) Timer::callAfterDelay (800, [this]
                {
                    static bool ran = false; if (ran) return; ran = true;
                    auto& e = project.getEdit();
                    te::AudioTrack* src = nullptr; te::AudioTrack* bus = nullptr;
                    for (auto t : te::getAudioTracks (e)) { if (t->getName() == "Synth") src = t; if (t->getName() == "Reverb Bus") bus = t; }
                    if (src == nullptr || bus == nullptr) { std::cout << "SENDTEST no tracks" << std::endl; return; }
                    auto s = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get());
                    s->busNumber = 0;
                    src->pluginList.insertPlugin (*s, src->pluginList.indexOf (src->getVolumePlugin()), nullptr);   // pre-fader
                    s->setGainDb (0.0f);
                    src->getVolumePlugin()->setVolumeDb (-100.0f);
                    for (bool withBus : { false, true })
                    {
                        te::Renderer::Parameters p (e);
                        auto f = File ("/tmp/sendtest" + String ((int) withBus) + ".wav"); f.deleteFile();
                        p.destFile = f; p.audioFormat = e.engine.getAudioFileFormatManager().getWavFormat();
                        p.bitDepth = 24; p.sampleRateForAudio = 44100; p.blockSizeForAudio = 512;
                        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (6.0) };
                        juce::BigInteger bits; auto all = te::getAllTracks (e);
                        bits.setBit (all.indexOf (src)); if (withBus) bits.setBit (all.indexOf (bus));
                        p.tracksToDo = bits; p.usePlugins = true; p.useMasterPlugins = false;
                        std::cout << "SENDTEST start " << (int) withBus << std::endl; te::Renderer::renderToFile ("t", p); std::cout << "SENDTEST end" << std::endl;
                        float peak = 0;
                        AudioFormatManager afm; afm.registerBasicFormats(); if (auto r = std::unique_ptr<AudioFormatReader> (afm.createReaderFor (f)))
                        { AudioBuffer<float> b (2, (int) r->lengthInSamples); r->read (&b, 0, b.getNumSamples(), 0, true, true); peak = b.getMagnitude (0, b.getNumSamples()); }
                        std::cout << "SENDTEST bus=" << (int) withBus << " exists=" << (int) f.existsAsFile() << " peak=" << peak << std::endl;
                    }
                });
                if (shot.contains ("busorder"))
                    for (auto t : te::getAudioTracks (project.getEdit()))
                    {
                        String o; for (auto p : t->pluginList.getPlugins()) o << p->getName() << " | ";
                        std::cout << "BUSORDER " << t->getName() << ": " << o << std::endl;
                    }
                if (shot.contains ("keyed")) { showKeyEditor(); Timer::callAfterDelay (1500, [] { auto* f = Component::getCurrentlyFocusedComponent(); std::cout << "FOCUS " << (f ? f->getName() + typeid (*f).name() : String ("none")) << std::endl; if (auto* te = dynamic_cast<TextEditor*> (f)) te->insertTextAtCaret ("ctrl+m"); }); }
                if (shot.contains ("navdown")) Timer::callAfterDelay (1500, []
                {
                    if (auto* f = Component::getCurrentlyFocusedComponent())
                        if (auto* peer = f->getPeer())
                        {
                            if (auto* te = dynamic_cast<TextEditor*> (f)) te->insertTextAtCaret ("eq");
                            for (int i = 0; i < 3; ++i) peer->handleKeyPress (KeyPress (KeyPress::downKey));
                            peer->handleKeyPress (KeyPress (KeyPress::rightKey));
                        }
                });
                if (shot.contains ("settings")) commands.invokeDirectly (Cmd::settings, true);
                if (shot.contains ("piano")) openFirstMidiClip();
                if (shot.contains ("newproj")) { project.newProject (true); Timer::callAfterDelay (800, [this] { project.newProject (true); }); }
                // several audio files, each on a track of its own in a new project (MAXSTUDIO_DROP = a|b|c)
                // several audio files, each on a track of its own, in place of the demo song (MAXSTUDIO_DROP = a|b|c)
                if (shot.contains ("dropstems"))
                {
                    auto& e = project.getEdit();
                    for (auto t : te::getAllTracks (e))
                        if (dynamic_cast<te::AudioTrack*> (t) != nullptr || dynamic_cast<te::FolderTrack*> (t) != nullptr)
                            if (t->getParentFolderTrack() == nullptr) e.deleteTrack (t);
                    auto files = StringArray::fromTokens (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DROP", {}), "|", "");
                    const int hues[] = { 7, 11, 2, 4, 9, 5, 0, 12 };
                    te::Track* last = nullptr;
                    for (int i = 0; i < files.size(); ++i)
                    {
                        File f (files[i]);
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, last), nullptr);
                        if (t == nullptr) continue;
                        t->setName (f.getFileNameWithoutExtension());
                        t->setColour (TrackPalette::preset (4)[hues[i % 8]]);
                        te::AudioFile af (e.engine, f);
                        auto len = te::TimeDuration::fromSeconds (af.getLength());
                        if (auto wc = t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { te::TimePosition(), len } }, false))
                            wc->setColour (t->getColour());
                        last = t.get();
                    }
                    Timer::callAfterDelay (1500, [this] { arrange.zoomToFit(); });
                }
                else if (shot.contains ("dropwav")) { arrange.dropFiles (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DROP", {}).isNotEmpty()
                                                                    ? StringArray::fromTokens (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DROP", {}), "|", "")
                                                                    : StringArray { "/tmp/mshome/song.wav" }, 300, 60); Timer::callAfterDelay (1500, [this] { arrange.zoomToFit(); }); }
                if (shot.contains ("auto"))
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        if (t->getName() == "Synth" || t->getName() == "808")
                        {
                            Automation::setShown (*t, true);
                            if (t->getName() == "Synth")
                                if (auto p = Automation::current (*t))
                                {
                                    auto& ts = project.getEdit().tempoSequence;
                                    for (int i = 0; i <= 8; ++i)
                                        p->getCurve().addPoint (ts.toTime (te::BeatPosition::fromBeats (i * 2.0)), p->valueRange.convertFrom0to1 (0.4f + 0.4f * (float) std::sin (i * 0.9)), 0.0f, nullptr);
                                }
                            arrange.view.changed();
                        }
                if (shot.contains ("chaneq"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (ChannelEQPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* eq = dynamic_cast<ChannelEQPlugin*> (pl.get()))
                            {
                                auto setp = [] (te::AutomatableParameter::Ptr p, float v) { if (p) p->setParameter (v, sendNotification); };
                                const bool empty = shot.contains ("chaneq0");          // a new Max EQ, no bands yet
                                for (int i = 0; i < 7; ++i) eq->values[(size_t) i].used = ! empty;
                                setp (eq->params[0].on, 1); setp (eq->params[0].freq, 60);
                                setp (eq->params[1].gain, 3); setp (eq->params[1].freq, 110);
                                setp (eq->params[3].gain, -4.5f); setp (eq->params[3].freq, 380); setp (eq->params[3].q, 2.2f);
                                setp (eq->params[4].gain, 5); setp (eq->params[4].freq, 3200); setp (eq->params[4].q, 0.9f);
                                setp (eq->params[6].gain, 2.5f);
                                eq->values[4].mode = ChannelEQ::dynamicMode; setp (eq->params[4].threshold, -30); setp (eq->params[4].range, -7);
                                eq->values[5].mode = ChannelEQ::spectralMode; setp (eq->params[5].freq, 6500); setp (eq->params[5].range, -9); setp (eq->params[5].q, 1.6f);
                                eq->values[6].stereo = ChannelEQ::side;
                                // something for the analyzer to show (no audio device here): noise with a falling slope
                                auto feedTest = std::make_shared<std::function<void()>>();
                                auto safe = te::Plugin::Ptr (eq);
                                *feedTest = [safe, feedTest]
                                {
                                    auto* q = dynamic_cast<ChannelEQPlugin*> (safe.get());
                                    if (q == nullptr || q->getReferenceCount() <= 1) return;
                                    static Random rnd; static float lp = 0, lp2 = 0;
                                    int k = 0; const int n = jmin (2400, q->fifo.getFreeSpace());
                                    q->fifo.write (n).forEach ([&] (int i) { auto w = rnd.nextFloat() * 2 - 1; lp = lp * 0.97f + w * 0.03f; lp2 = lp2 * 0.6f + w * 0.4f; q->fifoData[(size_t) i] = 0.5f * lp + 0.08f * lp2 + 0.02f * w; ++k; });
                                    Timer::callAfterDelay (50, *feedTest);
                                };
                                (*feedTest)();
                            }
                            pl->showWindowExplicitly();
                        }
                // listening examples: a dry voice through each character (MAXSTUDIO_DEMO_IN = a wav), written next to it
                if (shot.contains ("verbdemo"))
                {
                    File in (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DEMO_IN", {}));
                    AudioFormatManager fm; fm.registerBasicFormats();
                    if (std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (in)); rd != nullptr)
                    {
                        const int len = (int) rd->lengthInSamples, tail = (int) (rd->sampleRate * 3.0);
                        AudioBuffer<float> src (2, len); rd->read (&src, 0, len, 0, true, true);
                        for (int m = 0; m < MaxVerb::numModes; ++m)
                        {
                            MaxVerb::Settings st;
                            st.mode = m; st.mix = 0.32f; st.cleanTail = true; st.duckDb = m == MaxVerb::plate || m == MaxVerb::hall ? -6.0f : 0.0f;
                            float lo, hi; MaxVerbPlugin::decayRange (m, lo, hi);
                            const float sp = 0.55f;
                            st.decay = lo * std::pow (hi / lo, sp); st.size = 0.15f + 0.85f * sp; st.diffusion = 0.65f + 0.3f * sp; st.early = 0.7f - 0.5f * sp;
                            st.predelayMs = m == MaxVerb::room ? 8.0f : 28.0f;
                            st.highCut = 3000.0f * std::pow (6.0f, 0.55f); st.damping = 1800.0f * std::pow (12000.0f / 1800.0f, 0.55f); st.trebleMult = 0.22f + 0.7f * 0.55f;
                            MaxVerb::Core core; core.set (st); core.prepare (rd->sampleRate, 512);
                            AudioBuffer<float> b (2, len + tail); b.clear();
                            for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, src, jmin (c, src.getNumChannels() - 1), 0, len);
                            for (int p0 = 0; p0 < b.getNumSamples(); p0 += 512)
                            {
                                float* ch[2] = { b.getWritePointer (0, p0), b.getWritePointer (1, p0) };
                                core.process (ch, 2, jmin (512, b.getNumSamples() - p0));
                            }
                            b.applyGain (0.9f / jmax (0.01f, b.getMagnitude (0, b.getNumSamples())));
                            auto out = in.getSiblingFile ("MaxVerb " + String (m + 1) + " " + MaxVerb::modeName (m) + ".wav");
                            out.deleteFile();
                            WavAudioFormat wav;
                            if (std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (out), rd->sampleRate, 2, 24, {}, 0)); w != nullptr)
                                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                            std::cout << "VERBDEMO " << out.getFullPathName() << std::endl;
                        }
                    }
                    JUCEApplication::getInstance()->systemRequestedQuit();
                }
                if (shot.contains ("mswin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxSamplerPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* ms = dynamic_cast<MaxSamplerPlugin*> (pl.get()))
                            {
                                auto wavs = File::getSpecialLocation (File::userMusicDirectory).findChildFiles (File::findFiles, true, "*Loop*.wav");
                                if (wavs.isEmpty()) wavs = File::getSpecialLocation (File::userMusicDirectory).findChildFiles (File::findFiles, true, "*.wav");
                                if (! wavs.isEmpty()) ms->setSoundFile (0, wavs[0]);
                                ms->setValue (0, "start", 0.06f); ms->setValue (0, "end", 0.82f); ms->setValue (0, "loop", true); ms->setValue (0, "sync", true);
                                ms->setValue (0, "attack", 120.0f); ms->setValue (0, "decay", 600.0f); ms->setValue (0, "sustain", -4.0f); ms->setValue (0, "release", 500.0f);
                                ms->glideV = 40.0f; ms->voicesV = 1;
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                if (shot.contains ("rxwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxRemixPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* rx = dynamic_cast<MaxRemixPlugin*> (pl.get()))
                            {
                                rx->loadPreset (1);
                                rx->padP[RemixFX::tapeStop]->setParameter (1.0f, dontSendNotification);
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max Verb measured like a Plugin Lab reference: each character at its default, 100 % wet, the same signals
                // (impulse 12 s, left-only impulse, sweep), written as "Plugin Lab"-style folders for tools/lab_analyze.py
                if (shot.contains ("verblab"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* v = dynamic_cast<MaxVerbPlugin*> (pl.get()))
                            {
                                const double sr = 48000.0;
                                PluginLab::Signals sig (sr, File());
                                auto root = File (SystemStats::getEnvironmentVariable ("MAXSTUDIO_VERBLAB", "/tmp/verblab")).getChildFile ("Max_Verb");
                                for (int m = 0; m < MaxVerb::numModes; ++m)
                                {
                                    v->setMode (m);
                                    v->mix->setParameter (1.0f, sendNotification);
                                    auto st = v->settings();
                                    auto render = [&] (const AudioBuffer<float>& in, int tail)
                                    {
                                        MaxVerb::Core core; core.prepare (sr, 512); core.set (st);
                                        AudioBuffer<float> b (2, in.getNumSamples() + tail); b.clear();
                                        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, jmin (c, in.getNumChannels() - 1), 0, in.getNumSamples());
                                        for (int i = 0; i < b.getNumSamples(); i += 512)
                                        {
                                            const int n = jmin (512, b.getNumSamples() - i);
                                            float* ch[2] = { b.getWritePointer (0, i), b.getWritePointer (1, i) };
                                            core.process (ch, 2, n);
                                        }
                                        return b;
                                    };
                                    auto dir = root.getChildFile (MaxVerb::modeName (m)); dir.createDirectory();
                                    PluginLab::writeWav (dir.getChildFile ("ir.wav"), render (sig.impulse, (int) (sr * 12)), sr);
                                    PluginLab::writeWav (dir.getChildFile ("ir_left.wav"), render (sig.impulseLeft, (int) (sr * 6)), sr);
                                    PluginLab::writeWav (dir.getChildFile ("sweep.wav"), render (sig.sweep, (int) (sr * 6)), sr);
                                    dir.getChildFile ("settings.txt").replaceWithText (String ("Max Verb ") + MaxVerb::modeName (m) + ", default, mix 100 %");
                                }
                                std::printf ("VERBLAB done: %s\n", root.getFullPathName().toRawUTF8());
                            }
                        }
                if (shot.contains ("mgwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxGlowPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* gp = dynamic_cast<MaxGlowPlugin*> (pl.get()))
                            {
                                if (shot.contains ("mg180")) gp->modelV = 1;
                                // a voice-like sound with breathy noise between phrases, so the window has spectra
                                Random rnd (9); double ph = 0, lp = 0;
                                AudioBuffer<float> b (2, 44100 * 3);
                                for (int i = 0; i < b.getNumSamples(); ++i)
                                {
                                    const double t = i / 44100.0, c = std::fmod (t, 1.2);
                                    double v = 0;
                                    if (c < 0.9) { ph += 2 * MathConstants<double>::pi * 196.0 / 44100.0; for (int k = 1; k <= 30; ++k) v += std::sin (k * ph) / (k * k * 0.4 + 0.6); v *= 0.12 * std::sin (MathConstants<double>::pi * c / 0.9); }
                                    lp += 0.3 * (rnd.nextDouble() * 2 - 1 - lp); v += lp * 0.01;
                                    b.setSample (0, i, (float) v); b.setSample (1, i, (float) v);
                                }
                                gp->preview (b, 44100.0);
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max Tape: the window with a vocal-like signal through it (mtwin; mtvint: Vintage, 15 ips, High)
                if (shot.contains ("mtwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxTapePlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* tp = dynamic_cast<MaxTapePlugin*> (pl.get()))
                            {
                                if (shot.contains ("mtvint")) { tp->tapeV = 1; tp->speedV = 0; tp->biasV = 2; tp->input->setParameter ((9.0f + 18.0f) / 36.0f, dontSendNotification); }
                                else tp->input->setParameter ((4.5f + 18.0f) / 36.0f, dontSendNotification);
                                Random rnd (9); double ph = 0, lp = 0;
                                AudioBuffer<float> b (2, 48000 * 2);
                                for (int i = 0; i < b.getNumSamples(); ++i)
                                {
                                    const double t = i / 48000.0, c = std::fmod (t, 1.2);
                                    double v = 0;
                                    if (c < 0.9) { ph += 2 * MathConstants<double>::pi * 196.0 / 48000.0; for (int k = 1; k <= 30; ++k) v += std::sin (k * ph) / (k * k * 0.4 + 0.6); v *= 0.3; }
                                    lp += 0.3 * (rnd.nextDouble() * 2 - 1 - lp); v += lp * 0.01;
                                    b.setSample (0, i, (float) v); b.setSample (1, i, (float) v);
                                }
                                tp->preview (b, 48000.0);
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max Voice (324): the window on the selected track (mvwin)
                if (shot.contains ("mvwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxVoicePlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (shot.contains ("mvtame")) pl->state.setProperty ("shotSel", 4, nullptr);   // the TAME page
                            if (shot.contains ("mvdyn")) pl->state.setProperty ("shotSel", 2, nullptr);    // the DYNAMICS page
                            if (shot.contains ("mvair")) pl->state.setProperty ("shotSel", 5, nullptr);    // the AIR page
                            if (shot.contains ("mvcolor")) pl->state.setProperty ("shotSel", 3, nullptr);  // the COLOR page
                            if (shot.contains ("mvspace")) pl->state.setProperty ("shotSel", 6, nullptr);  // the SPACE page
                            if (shot.contains ("mvtune")) { pl->state.setProperty ("shotSel", 0, nullptr); pl->state.setProperty ("tuneOn", true, nullptr); }   // the TUNE page
                            if (shot.contains ("mvdemo"))   // levels / spectrum made up in the window, and learnt resonances
                            {
                                pl->state.setProperty ("shotDemo", true, nullptr);
                                pl->state.setProperty ("learnt", "v5 -3.2 136 -20 2.0 -12 3 1300 -4.0 6 -18 2900 -5.0 6 -18 6800 -3.0 5 -18", nullptr);
                                pl->restorePluginStateFromValueTree (pl->state.createCopy());
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max Virtual Mix Rack: the window with five modules in it and a vocal-like signal through it (vmrwin)
                if (shot.contains ("vmrwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxRackPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* rp = dynamic_cast<MaxRackPlugin*> (pl.get()))
                            {
                                // vmrwin6: the six modules of the reference's default chain, for a side-by-side check
                                const char* ids5[] { "Gate_Classic", "FG-A", "The_Monster", "FG-2A", "Revival" };
                                const char* ids6[] { "VCC_Channel", "FG-S", "FG-N", "FG-Stress", "Revival" };
                                const char* ids7[] { "FG-73", "FG-76", "Blackbird_Studio", "Classic_Instruments", "Classic_Tubes" };   // vmrwin7: the Lab 1.6.2 modules
                                for (int i = 0; i < 5; ++i) rp->setModule (i, shot.contains ("vmrwin7") ? ids7[i] : shot.contains ("vmrwin6") ? ids6[i] : ids5[i]);
                                if (shot.contains ("vmrwin6")) rp->setModule (5, "Trimmer");
                                rp->slotTree (2).setProperty ("outDb", -1.5f, nullptr);
                                Random rnd (9); double ph = 0, lp = 0;
                                AudioBuffer<float> b (2, 48000 * 2);
                                for (int i = 0; i < b.getNumSamples(); ++i)
                                {
                                    const double t = i / 48000.0, c = std::fmod (t, 1.2);
                                    double v = 0;
                                    if (c < 0.9) { ph += 2 * MathConstants<double>::pi * 196.0 / 48000.0; for (int k = 1; k <= 30; ++k) v += std::sin (k * ph) / (k * k * 0.4 + 0.6); v *= 0.3; }
                                    lp += 0.3 * (rnd.nextDouble() * 2 - 1 - lp); v += lp * 0.01;
                                    b.setSample (0, i, (float) v); b.setSample (1, i, (float) v);
                                }
                                rp->preview (b, 48000.0);
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max A-Type: the window with a vocal-like signal through it (atwin; atwinback: the back panel)
                if (shot.contains ("atwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxATypePlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* ap = dynamic_cast<MaxATypePlugin*> (pl.get()))
                            {
                                if (shot.contains ("atwinback")) ap->backV = true;
                                if (shot.contains ("atwin100")) ap->amount->setParameter (100.0f, sendNotification);
                                AudioBuffer<float> b (2, 44100);
                                for (int i = 0; i < b.getNumSamples(); ++i)
                                {
                                    const double t = i / 44100.0;
                                    const float v = (float) (0.05 * (std::sin (MathConstants<double>::twoPi * 220.0 * t) + 0.5 * std::sin (MathConstants<double>::twoPi * 3300.0 * t)));
                                    b.setSample (0, i, v); b.setSample (1, i, v);
                                }
                                ap->preview (b, 44100.0);
                                std::cout << "ATYPE window: band gain " << String (ap->grShown.load(), 1) << " dB" << std::endl;
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                // Max G-Bus: the window, driven by a drum-like loud signal so the meter moves (gbwin)
                if (shot.contains ("gbwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxGBusPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* gb = dynamic_cast<MaxGBusPlugin*> (pl.get()))
                            {
                                gb->loadPreset (3);          // "Drum Bus"
                                gb->threshold->setParameter (-10.0f, sendNotification);
                                AudioBuffer<float> b (2, 44100 * 2 + 1500);         // (it ends on a hit: the meter shows it)
                                for (int i = 0; i < b.getNumSamples(); ++i)
                                {
                                    const double t = i / 44100.0, c = std::fmod (t, 0.25);
                                    const float v = (float) (0.8 * std::exp (-c / 0.06) * std::sin (2 * MathConstants<double>::pi * 70.0 * t));
                                    b.setSample (0, i, v); b.setSample (1, i, v);
                                }
                                gb->preview (b, 44100.0);
                                std::cout << "GBUS window: gain reduction " << String (gb->grShown.load(), 1) << " dB, preset " << gb->state.getProperty ("presetName").toString() << std::endl;
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                if (shot.contains ("mbwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxBreathPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* b = dynamic_cast<MaxBreathPlugin*> (pl.get()))
                            {
                                // sung phrases with breaths between them, so the window shows a picture
                                auto& core = b->getCore(); core.set (b->settings()); core.prepare (44100.0, 512);
                                Random rnd (5); double lp = 0, ph = 0;
                                std::vector<float> l (512), r (512);
                                for (int blk = 0; blk < 44100 * 7 / 512; ++blk)
                                {
                                    for (int i = 0; i < 512; ++i)
                                    {
                                        const double t = (blk * 512 + i) / 44100.0, c = std::fmod (t, 1.75);
                                        double v = 0;
                                        if (t < 0.3) v = 0.0;
                                        else if (c < 1.3) { ph += 2 * MathConstants<double>::pi * 210.0 / 44100.0; for (int k = 1; k <= 16; ++k) v += std::sin (k * ph) / k; v *= 0.25 * (0.3 + 0.7 * std::sin (MathConstants<double>::pi * c / 1.3)) * (0.75 + 0.25 * std::sin (t * 9.0)); }
                                        else if (c < 1.7) { lp += 0.25 * (rnd.nextDouble() * 2 - 1 - lp); v = lp * 0.05; }
                                        v += (rnd.nextDouble() * 2 - 1) * 0.0003;            // the room
                                        l[(size_t) i] = r[(size_t) i] = (float) v;
                                    }
                                    float* ch[2] = { l.data(), r.data() };
                                    core.process (ch, 2, 512);
                                }
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                if (shot.contains ("mverbwin"))     // (review DS15: "mvwin" opened Max Voice AND Max Verb)
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* v = dynamic_cast<MaxVerbPlugin*> (pl.get()))
                            {
                                v->loadPreset (1); v->state.setProperty ("presetIndex", 1, nullptr);
                                if (shot.contains ("mvgate")) v->gateOnV = true;
                                if (shot.contains ("mvmore")) v->state.setProperty ("shotMore", true, nullptr);
                            }
                            Timer::callAfterDelay (600, [pl] { pl->showWindowExplicitly(); });
                        }
                if (shot.contains ("mcwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxCompPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* c = dynamic_cast<MaxCompPlugin*> (pl.get()))
                            {
                                c->loadPreset (0);
                                // a voice-like level through the meters, so the window shows a picture
                                MagicComp::Settings st = c->settings();
                                c->getCore().set (st); c->getCore().prepare (44100.0);
                                static Random rnd (3);
                                std::vector<float> l (512), r (512);
                                for (int blk = 0; blk < 44100 * 6 / 512; ++blk)
                                {
                                    for (int i = 0; i < 512; ++i)
                                    {
                                        const double t = (blk * 512 + i) / 44100.0, ph = std::fmod (t, 3.2) / 3.2;
                                        const double env = ph < 0.78 ? Decibels::decibelsToGain (-34.0 + 26.0 * (0.6 + 0.4 * std::abs (std::sin (t * 4.1))) * (0.8 + 0.2 * std::sin (t * 0.9))) : 0.003;
                                        double v = 0; for (int k = 1; k <= 24; ++k) v += std::sin (t * 2 * MathConstants<double>::pi * 196.0 * k + k) / (k * 0.8);
                                        v += (rnd.nextFloat() - 0.5) * 0.3;
                                        l[(size_t) i] = r[(size_t) i] = (float) (env * v * 0.5);
                                    }
                                    float* ch[2] = { l.data(), r.data() };
                                    c->getCore().process (ch, 2, 512);
                                }
                                // keep it playing (the meters and the analyzer move as in a session)
                                struct Feed : public Timer { std::function<void()> f; void timerCallback() override { f(); } };
                                static Feed feed;
                                static double ft = 0;
                                feed.f = [c]
                                {
                                    std::vector<float> fl (882), fr (882);
                                    for (int i = 0; i < 882; ++i)
                                    {
                                        const double t = ft + i / 44100.0, ph = std::fmod (t, 3.2) / 3.2;
                                        const double env = ph < 0.78 ? Decibels::decibelsToGain (-34.0 + 26.0 * (0.6 + 0.4 * std::abs (std::sin (t * 4.1)))) : 0.003;
                                        double v = 0; for (int k = 1; k <= 24; ++k) v += std::sin (t * 2 * MathConstants<double>::pi * 196.0 * k + k) / (k * 0.8);
                                        v += (rnd.nextFloat() - 0.5) * 0.3;
                                        fl[(size_t) i] = fr[(size_t) i] = (float) (env * v * 0.5);
                                    }
                                    ft += 882 / 44100.0;
                                    float* ch[2] = { fl.data(), fr.data() };
                                    c->getCore().process (ch, 2, 882);
                                };
                                feed.startTimer (20);
                            }
                            pl->showWindowExplicitly();
                        }
                if (shot.contains ("verbedit")) Timer::callAfterDelay (1500, [this]
                {
                    // Max Verb inside the real engine: a vocal clip on a mono and a stereo track, each mode rendered
                    static bool ran = false;
                    if (ran) return;
                    ran = true;
                    auto& e = project.getEdit();
                    File in (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DEMO_IN", {}));
                    for (auto t : te::getAudioTracks (e)) t->setMute (true);
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                    t->insertWaveClip ("v", in, { { te::TimePosition(), te::TimeDuration::fromSeconds (9.0) }, {} }, false);
                    auto pl = e.getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {});
                    t->pluginList.insertPlugin (pl, 0, nullptr);
                    auto* v = dynamic_cast<MaxVerbPlugin*> (pl.get());
                    for (int m = 0; m < MaxVerb::numModes; ++m)
                    {
                        v->loadPreset (1); v->setMode (m); v->mix->setParameter (0.4f, sendNotification);
                        te::Renderer::Parameters p (e);
                        p.destFile = in.getSiblingFile ("Edit " + String (m + 1) + " " + MaxVerb::modeName (m) + ".wav");
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                        p.bitDepth = 32; p.sampleRateForAudio = 44100; p.blockSizeForAudio = 512;
                        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (12.0) };
                        p.tracksToDo = te::toBitSet (te::getAllTracks (e));
                        p.usePlugins = true;
                        te::Renderer::renderToFile ("verb", p);
                        std::cout << "VERBEDIT " << p.destFile.getFullPathName() << std::endl;
                    }
                    JUCEApplication::getInstance()->systemRequestedQuit();
                });
                // (in a message of its own: the renders below run the message loop, and a timer's lambda would be deleted
                // under them when its timer fires again)
                if (shot.contains ("filetest")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this]
                {
                    // project files: a new project with outside audio, Save As (collect on), reopen, a backup, the recovery copy
                    int fails = 0;
                    auto check = [&] (const String& what, bool ok, const String& detail = {}) { std::cout << "FILETEST " << (ok ? "PASS " : "FAIL ") << what << (detail.isNotEmpty() ? " (" + detail + ")" : String()) << std::endl; if (! ok) ++fails; };
                    auto src = File::getSpecialLocation (File::tempDirectory).getChildFile ("filetest_src.wav");
                    {
                        AudioBuffer<float> b (2, 44100); for (int i = 0; i < b.getNumSamples(); ++i) { const float v = 0.3f * std::sin (6.2831853f * 440.0f * (float) i / 44100.0f); b.setSample (0, i, v); b.setSample (1, i, v); }
                        src.deleteFile(); WavAudioFormat wf;
                        if (auto os = src.createOutputStream()) if (std::unique_ptr<AudioFormatWriter> w (wf.createWriterFor (os.release(), 44100, 2, 24, {}, 0)); w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    auto clipFile = [this] { for (auto t : te::getAudioTracks (project.getEdit())) for (auto c : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) return w->getSourceFileReference().getFile(); return File(); };
                    project.newProject (false);
                    if (auto t = te::getAudioTracks (project.getEdit())[0]) t->insertWaveClip ("src", src, { { te::TimePosition(), te::TimeDuration::fromSeconds (1.0) }, {} }, false);
                    const auto dir = Settings::projectsDir().getChildFile ("filetest"); dir.deleteRecursively();
                    const auto pf = dir.getChildFile ("filetest.maxs");
                    Settings::get().setValue ("project.collect", true);
                    check ("save as", project.saveAs (pf));
                    const int n = collectOnSave(); project.save(); project.waitForWrites();
                    check ("collected", n == 1 && dir.getChildFile ("Audio/filetest_src.wav").existsAsFile(), String (n));
                    check ("clip points into the project", clipFile().isAChildOf (dir), clipFile().getFullPathName());
                    check ("reopen finds the audio", project.openProject (pf) && clipFile().existsAsFile(), clipFile().getFullPathName());
                    // a backup, opened from its Backups folder
                    project.backupNow(); project.waitForWrites();
                    auto bks = dir.getChildFile ("Backups").findChildFiles (File::findFiles, false, "*.maxs");
                    check ("backup written", bks.size() > 0);
                    if (bks.size() > 0) check ("backup restore finds the audio", project.restoreBackup (bks[0]) && clipFile().existsAsFile() && project.getFile() == pf, clipFile().getFullPathName());
                    // the recovery copy: restored against its project, saved back to the project (not to the hidden copy)
                    project.openProject (pf);
                    project.getEdit().markAsChanged();
                    project.writeRecoveryNow(); project.waitForWrites();
                    check ("recovery belongs to the project", project.recoveryProject() == pf, project.recoveryProject().getFullPathName());
                    check ("recovery restore finds the audio", project.openRecovery() && clipFile().existsAsFile(), clipFile().getFullPathName());
                    check ("recovery saves to the project", project.getFile() == pf, project.getFile().getFullPathName());
                    std::cout << "FILETEST DONE failed=" << fails << std::endl;
                    JUCEApplication::getInstance()->setApplicationReturnValue (fails == 0 ? 0 : 1);
                    Timer::callAfterDelay (300, [] { JUCEApplication::getInstance()->quit(); });
                    Thread::launch ([code = fails == 0 ? 0 : 1] { Thread::sleep (20000); std::fflush (nullptr); std::_Exit (code); });
                }); });
                if (shot.contains ("feattest")) Timer::callAfterDelay (1500, [this] { MessageManager::callAsync ([this]
                {
                    // the new features inside the real engine (rendered offline), and the Browser / track actions
                    static bool ran = false;
                    if (ran) return;
                    ran = true;
                    int fails = 0;
                    auto report = [&fails] (bool ok, const String& what) { if (! ok) ++fails; std::cout << "FEATTEST " << (ok ? "PASS  " : "FAIL  ") << what << std::endl; };
                    auto& e = project.getEdit();
                    for (auto t : te::getAudioTracks (e)) t->setMute (true);
                    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_feat");
                    dir.deleteRecursively(); dir.createDirectory();
                    auto writeWav = [] (const File& f, double sr, int len, std::function<float (int)> fn)
                    {
                        AudioBuffer<float> b (1, len); for (int i = 0; i < len; ++i) b.setSample (0, i, fn (i));
                        WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0));
                        if (w) w->writeFromAudioSampleBuffer (b, 0, len);
                    };
                    auto tone = dir.getChildFile ("Tone A3.wav");
                    writeWav (tone, 44100.0, 44100 * 2, [] (int i) { return 0.4f * (float) std::sin (MathConstants<double>::twoPi * 220.0 * i / 44100.0); });
                    auto hitA = dir.getChildFile ("HitA.wav"), hitB = dir.getChildFile ("HitB.wav");
                    writeWav (hitA, 44100.0, 8000, [] (int i) { return 0.6f * std::exp (-i / 900.0f) * (float) std::sin (i * 0.03); });
                    writeWav (hitB, 44100.0, 8000, [] (int i) { return 0.6f * std::exp (-i / 900.0f) * (float) std::sin (i * 0.2); });
                    auto render = [&] (Array<te::Track*> tracks, double secs, const String& name) -> AudioBuffer<float>
                    {
                        for (auto t : te::getAudioTracks (e)) t->setMute (! tracks.contains (t));
                        te::Renderer::Parameters p (e);
                        p.destFile = dir.getChildFile (name + ".wav");
                        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                        p.bitDepth = 32; p.sampleRateForAudio = 48000; p.blockSizeForAudio = 480;
                        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (secs) };
                        p.tracksToDo = te::toBitSet (te::getAllTracks (e));
                        p.usePlugins = true; p.useMasterPlugins = false;
                        te::Renderer::renderToFile (name, p);
                        AudioBuffer<float> out;
                        AudioFormatManager fm; fm.registerBasicFormats();
                        if (std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (p.destFile)); r != nullptr)
                        { out.setSize ((int) r->numChannels, (int) r->lengthInSamples); r->read (&out, 0, (int) r->lengthInSamples, 0, true, true); }
                        return out;
                    };
                    auto rms = [] (const AudioBuffer<float>& b, double a, double z) { if (b.getNumSamples() == 0) return 0.0; const int i0 = (int) (a * 48000), i1 = jmin (b.getNumSamples(), (int) (z * 48000)); double s = 0; for (int i = i0; i < i1; ++i) s += (double) b.getSample (0, i) * b.getSample (0, i); return std::sqrt (s / jmax (1, i1 - i0)); };
                    auto hzOf = [] (const AudioBuffer<float>& b, double a, double z) { if (b.getNumSamples() == 0) return 0.0; const int i0 = (int) (a * 48000), i1 = jmin (b.getNumSamples(), (int) (z * 48000)); int zc = 0; for (int i = i0 + 1; i < i1; ++i) if ((b.getSample (0, i - 1) < 0) != (b.getSample (0, i) < 0)) ++zc; return zc / 2.0 / ((i1 - i0) / 48000.0); };
                    auto beats = [&] (double b) { return e.tempoSequence.toTime (te::BeatPosition::fromBeats (b)); };
                    auto midiOn = [&] (te::AudioTrack* t, std::vector<std::pair<int, double>> notes, double lenBeats)
                    {
                        if (auto mc = t->insertMIDIClip ({ te::TimePosition(), beats (16) }, nullptr))
                            for (auto& [n, b] : notes) mc->getSequence().addNote (n, te::BeatPosition::fromBeats (b), te::BeatDuration::fromBeats (lenBeats), 110, 0, nullptr);
                    };
                    const double spb = 60.0 / e.tempoSequence.getBpmAt (te::TimePosition());

                    // 1. Max Sampler track from a sound (Browser "New Sampler track"): A3 root, A4 plays 440 Hz, the release ends it
                    {
                        auto* t = SamplerTracks::makeChromatic (e, tone);
                        auto* ms = t != nullptr ? t->pluginList.findFirstPluginOfType<MaxSamplerPlugin>() : nullptr;
                        report (ms != nullptr && ms->sound (0) != nullptr && (int) ms->get (0, "root", 0) == 69, "Max Sampler track made from a sound, root A3 from its name");
                        if (t != nullptr)
                        {
                            midiOn (t, { { 81, 0.0 } }, 2.0);
                            auto out = render ({ t }, spb * 4, "sampler");
                            const double hz = hzOf (out, 0.1, spb * 1.8), on = rms (out, 0.1, spb * 1.8), after = rms (out, spb * 2.0 + 0.5, spb * 4);
                            report (std::abs (hz - 440.0) < 10 && on > 0.05 && after < on * 0.01, "Max Sampler in the engine: A4 = " + String (hz, 1) + " Hz, level " + String (on, 3) + ", after the note " + String (after, 5));
                            // its state comes back (save / load)
                            auto xml = ms->state.createCopy();
                            if (auto p2 = e.getPluginCache().createNewPlugin (MaxSamplerPlugin::xmlTypeName, {}))
                                if (auto* m2 = dynamic_cast<MaxSamplerPlugin*> (p2.get()); m2 != nullptr && (m2->restorePluginStateFromValueTree (xml), true))
                                    report (m2->sound (0) != nullptr && (int) m2->get (0, "root", 0) == 69, "Max Sampler state restores (sound and root)");
                            project.selectTrack (nullptr); e.deleteTrack (t);
                        }
                    }
                    // 2. Drum Kit from two sounds: C1 and C#1 play them
                    {
                        auto* t = SamplerTracks::makeKit (e, { hitA, hitB });
                        if (t != nullptr)
                        {
                            midiOn (t, { { 36, 0.0 }, { 37, 2.0 } }, 0.5);
                            auto out = render ({ t }, spb * 4, "kit");
                            report (rms (out, 0.0, 0.1) > 0.02 && rms (out, spb * 2, spb * 2 + 0.1) > 0.02 && rms (out, spb * 1.0, spb * 1.9) < 0.002,
                                    "Drum Kit in the engine: hit 1 " + String (rms (out, 0.0, 0.1), 3) + ", hit 2 " + String (rms (out, spb * 2, spb * 2 + 0.1), 3));
                            project.selectTrack (nullptr); e.deleteTrack (t);
                        }
                        else report (false, "Drum Kit track");
                    }
                    // 3. Max Remix FX on a sound: nothing pressed = dry; Gate (automatable switch) chops it in time
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                        auto noise = dir.getChildFile ("Tone long.wav");
                        writeWav (noise, 48000.0, 48000 * 6, [] (int i) { return 0.3f * (float) std::sin (MathConstants<double>::twoPi * 330.0 * i / 48000.0); });
                        t->insertWaveClip ("n", noise, { { te::TimePosition(), te::TimeDuration::fromSeconds (6.0) }, {} }, false);
                        auto dry = render ({ t.get() }, 4.0, "dry");
                        auto pl = e.getPluginCache().createNewPlugin (MaxRemixPlugin::xmlTypeName, {});
                        t->pluginList.insertPlugin (pl, 0, nullptr);
                        auto* rx = dynamic_cast<MaxRemixPlugin*> (pl.get());
                        auto idle = render ({ t.get() }, 4.0, "idle");
                        // (the engine fades in the first few ms whenever a track has a plugin: compared from 0.1 s)
                        float worst = 0; for (int i = 4800; i < jmin (dry.getNumSamples(), idle.getNumSamples()); ++i) worst = jmax (worst, std::abs (dry.getSample (0, i) - idle.getSample (0, i)));
                        report (idle.getNumSamples() > 0 && worst < 1.0e-4f, "Max Remix FX idle in the engine = dry (" + String (worst, 6) + ")");
                        rx->gateStepsV = 0x5555; rx->gateRateV = 1; rx->gateP->setParameter (1.0f, sendNotification);
                        auto gated = render ({ t.get() }, 4.0, "gated");
                        const double step = spb / 4.0;
                        const double o = rms (gated, step * 8 + 0.01, step * 9 - 0.03), c = rms (gated, step * 9 + 0.015, step * 10 - 0.005);
                        report (c < o * 0.2 && o > 0.1, "Max Remix FX gate in the engine, in time: open " + String (o, 3) + " / closed " + String (c, 4));
                        rx->gateP->setParameter (0.0f, sendNotification);
                        // Tape Stop written as automation: on at 1 s; before it the sound, a beat after it silence, the song
                        // plays on underneath (the switch off again at 3 s: the sound is back)
                        {
                            auto& c = rx->padP[RemixFX::tapeStop]->getCurve();
                            c.addPoint (te::TimePosition(), 0.0f, 0.0f, nullptr);
                            c.addPoint (te::TimePosition::fromSeconds (0.999), 0.0f, 0.0f, nullptr);
                            c.addPoint (te::TimePosition::fromSeconds (1.0), 1.0f, 0.0f, nullptr);
                            c.addPoint (te::TimePosition::fromSeconds (2.999), 1.0f, 0.0f, nullptr);
                            c.addPoint (te::TimePosition::fromSeconds (3.0), 0.0f, 0.0f, nullptr);
                        }
                        auto stopped = render ({ t.get() }, 4.0, "tapestop");
                        const double before = rms (stopped, 0.3, 0.95), slowing = rms (stopped, 1.02, 1.0 + spb * 0.5), after = rms (stopped, 1.0 + spb + 0.05, 2.95), back = rms (stopped, 3.1, 3.9);
                        report (before > 0.15 && slowing > 0.02 && after < 0.005 && back > 0.15, "Max Remix FX tape stop (automated at 1 s): before " + String (before, 3)
                                + ", slowing " + String (slowing, 3) + ", stopped " + String (after, 4) + ", back " + String (back, 3));
                        // save / load keeps the switches and the gate steps
                        if (auto p2 = e.getPluginCache().createNewPlugin (MaxRemixPlugin::xmlTypeName, {}))
                            if (auto* r2 = dynamic_cast<MaxRemixPlugin*> (p2.get()); r2 != nullptr && (r2->restorePluginStateFromValueTree (rx->state), true))
                                report (r2->gateStepsV.get() == 0x5555 && r2->gateRateV.get() == 1, "Max Remix FX state restores (gate steps and rate)");
                        project.selectTrack (nullptr); e.deleteTrack (t.get());
                    }
                    // 4. Browser actions: a preset onto a new track, an instrument as a new track
                    {
                        const int before = te::getAudioTracks (e).size();
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                        project.selectTrack (t.get());
                        PluginChoice comp; for (auto& c : PluginChoice::all (project.engine, true)) if (c.xmlType == MaxCompPlugin::xmlTypeName) comp = c;
                        auto p = TrackHelpers::addPluginToTrack (e, t.get(), comp, -1, false);
                        if (auto* mc = dynamic_cast<MaxCompPlugin*> (p.get())) mc->loadPreset (2);
                        report (p != nullptr && p->state.getProperty ("presetName").toString() == "Warm Vocal", "Browser preset: Max Compressor \"Warm Vocal\" on the selected track");
                        PluginChoice inst; for (auto& c : PluginChoice::all (project.engine, true)) if (c.xmlType == MaxSamplerPlugin::xmlTypeName) inst = c;
                        te::Track* nt = MediaBrowser::makeInstrumentTrack ? MediaBrowser::makeInstrumentTrack (inst.name) : nullptr;
                        if (nt != nullptr) TrackHelpers::addPluginToTrack (e, nt, inst, 0, false);
                        report (nt != nullptr && nt->getName() == "Max Sampler" && TrackHelpers::isInstrumentTrack (*nt), "Browser instrument: a new track named after it");
                        if (nt != nullptr) { project.selectTrack (nullptr); e.deleteTrack (nt); }
                        project.selectTrack (nullptr); e.deleteTrack (t.get());
                        report (te::getAudioTracks (e).size() == before, "the test tracks are gone again");
                    }
                    // 5. Track menu: move into a folder and out again
                    {
                        auto folder = e.insertNewFolderTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr, false);
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, nullptr), nullptr);
                        e.moveTrack (t, te::TrackInsertPoint (folder.get(), nullptr));
                        const bool in = t->getParentFolderTrack() == folder.get();
                        e.moveTrack (t, te::TrackInsertPoint (*folder, false));
                        report (in && t->getParentFolderTrack() == nullptr, "Track menu: Move to folder, and out of it");
                        project.selectTrack (nullptr); e.deleteTrack (t.get()); project.selectTrack (nullptr); e.deleteTrack (folder.get());
                    }
                    // 6. Chord Pads into a track: the notes reach the track's instrument (live MIDI)
                    {
                        auto* t = SamplerTracks::makeChromatic (e, tone);
                        project.selectTrack (t);
                        ChordPad::Keyboard kb (project);
                        int sent = 0; kb.onMidi = [&] (const MidiMessage& m) { if (m.isNoteOn()) ++sent; };
                        kb.set = 0; kb.pressPad (0, 0); kb.releasePad();
                        report (sent == 3 && kb.soundingNotes().isEmpty(), "Chord Pads: C major sent to the selected track (3 notes) and let go");
                        if (t != nullptr) { project.selectTrack (nullptr); e.deleteTrack (t); }
                    }
                    // 7. Shortcut sheet lists commands with keys
                    {
                        ShortcutSheet sh (commands);
                        int n = 0; for (auto& g : sh.groups()) n += (int) g.rows.size();
                        report (n > 80, "Keyboard Shortcuts sheet: " + String (n) + " commands with keys");
                    }
                    for (auto t : te::getAudioTracks (e)) t->setMute (false);
                    dir.deleteRecursively();
                    std::cout << "FEATTEST DONE failed=" << fails << std::endl;
                    // a test run ends without asking to save (like the self-test)
                    JUCEApplication::getInstance()->setApplicationReturnValue (fails == 0 ? 0 : 1);
                    Timer::callAfterDelay (300, [] { JUCEApplication::getInstance()->quit(); });
                    Thread::launch ([code = fails == 0 ? 0 : 1] { Thread::sleep (20000); std::fflush (nullptr); std::_Exit (code); });
                }); });
                if (shot.contains ("verbplug"))
                {
                    // the plugin as the engine runs it: applyToBuffer, block sizes that change all the time, playing
                    File in (SystemStats::getEnvironmentVariable ("MAXSTUDIO_DEMO_IN", {}));
                    std::cout << "VERBPLUG start " << in.getFullPathName() << " tracks " << te::getAudioTracks (project.getEdit()).size() << std::endl;
                    AudioFormatManager fm; fm.registerBasicFormats();
                    if (std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (in)); rd != nullptr)
                        if (auto at = te::getAudioTracks (project.getEdit()).getFirst())
                            if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
                            {
                                at->pluginList.insertPlugin (pl, 0, nullptr);
                                auto* v = dynamic_cast<MaxVerbPlugin*> (pl.get());
                                const double sr = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SR", {}).getDoubleValue() > 0 ? SystemStats::getEnvironmentVariable ("MAXSTUDIO_SR", {}).getDoubleValue() : rd->sampleRate;
                                const int len = (int) rd->lengthInSamples + (int) (sr * 3);
                                AudioBuffer<float> src (2, len); src.clear(); rd->read (&src, 0, (int) rd->lengthInSamples, 0, true, true);
                                for (int m = 0; m < MaxVerb::numModes; ++m)
                                {
                                    v->loadPreset (1); v->setMode (m); v->mix->setParameter (1.0f, sendNotification);
                                    te::PluginInitialisationInfo info { te::TimePosition(), sr, 1024 };
                                    v->initialise (info);
                                    AudioBuffer<float> out (2, len); out.clear();
                                    Random rnd (m + 1); int pos = 0; double t = 0;
                                    const auto t0 = Time::getMillisecondCounterHiRes();
                                    while (pos < len)
                                    {
                                        const int n = jmin (len - pos, 1 + rnd.nextInt (1024));
                                        AudioBuffer<float> blk (2, n);
                                        for (int c = 0; c < 2; ++c) blk.copyFrom (c, 0, src, c, pos, n);
                                        if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_SWEEP", {}).isNotEmpty())
                                        {   // turn the knobs while it plays (as a user does)
                                            const float u = (float) (0.5 + 0.5 * std::sin (t * 0.9));
                                            v->size->setParameter (0.15f + 0.8f * u, sendNotification);
                                            v->decay->setParameter (0.8f + 5.0f * u, sendNotification);
                                            v->predelay->setParameter (5.0f + 80.0f * u, sendNotification);
                                            v->mix->setParameter (0.3f + 0.6f * u, sendNotification);
                                            v->damping->setParameter (2000.0f + 8000.0f * u, sendNotification);
                                        }
                                        te::PluginRenderContext rc (&blk, 0, n, nullptr, 0.0, te::TimeRange (te::TimePosition::fromSeconds (t), te::TimePosition::fromSeconds (t + n / sr)), true, false, false, false);
                                        v->applyToBuffer (rc);
                                        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, blk, c, 0, n);
                                        pos += n; t += n / sr;
                                    }
                                    auto f = in.getSiblingFile ("Plug " + String (m + 1) + " " + MaxVerb::modeName (m) + ".wav");
                                    f.deleteFile();
                                    WavAudioFormat wav;
                                    if (std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 2, 32, {}, 0)); w != nullptr)
                                        w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
                                    std::cout << "VERBPLUG " << f.getFullPathName() << " cpu " << String (100.0 * (Time::getMillisecondCounterHiRes() - t0) / (1000.0 * len / sr), 1) << " % of real time" << std::endl;
                                }
                            }
                    JUCEApplication::getInstance()->systemRequestedQuit();
                }
                if (shot.contains ("thall"))          // every Track Header button on
                    for (auto k : { "th.onoff", "th.freeze", "th.input" }) Prefs::S().set (k, true);
                if (shot.contains ("thpanel"))        // the Track Header Configuration panel
                    Timer::callAfterDelay (1500, [this] { HeaderConfig::showPanel (arrange); });
                if (shot.contains ("maxverb"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            if (auto* v = dynamic_cast<MaxVerbPlugin*> (pl.get())) { v->loadPreset (1); v->echoLevel->setParameter (0.35f, sendNotification); v->echoSyncV = 7;
                                                                                   if (shot.contains ("verbgate")) { v->setMode (MaxVerb::shimmer); v->gateOnV = true; v->duck->setParameter (-12.0f, sendNotification); } }
                            pl->showWindowExplicitly();
                        }
                if (shot.contains ("plugwin"))
                    if (auto at = project.selectedAudioTrack())
                        if (auto pl = project.getEdit().getPluginCache().createNewPlugin (te::CompressorPlugin::xmlTypeName, {}))
                        {
                            at->pluginList.insertPlugin (pl, 0, nullptr);
                            pl->setSidechainSourceID (te::getAudioTracks (project.getEdit()).getFirst()->itemID);
                            pl->showWindowExplicitly();
                        }
                if (shot.contains ("importtest"))
                    Timer::callAfterDelay (300, [this]
                    {
                        auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("Deep House Demo.maxs");
                        te::EditFileOperations (project.getEdit()).writeToFile (f, false);
                        project.newProject (false);
                        auto* panel = new ImportProjectPanel (project, [] (const String& m) { std::cout << "IMPORTTEST " << m << std::endl; });
                        panel->load (f);
                        showInWindow ("Import from Project", panel, this, true);
                    });
                if (shot.contains ("cliptest"))
                    Timer::callAfterDelay (300, [this]
                    {
                        auto& e = project.getEdit();
                        Array<te::Track*> sel;
                        for (auto t : te::getAllTracks (e)) if (t->getParentFolderTrack() == nullptr && (dynamic_cast<te::FolderTrack*> (t) || dynamic_cast<te::AudioTrack*> (t))) sel.add (t);
                        int clipsBefore = 0; for (auto t : te::getAudioTracks (e)) clipsBefore += t->getClips().size();
                        auto n = MaxClipboard::copyTracks (project, sel);
                        auto pats = project.getPatterns().numPatterns();
                        project.newProject (false);
                        auto root = MaxClipboard::get();
                        std::cout << "CLIPTEST copied " << n << " valid " << root.isValid() << " text " << SystemClipboard::getTextFromClipboard().length() << std::endl;
                        auto m = MaxClipboard::pasteTracks (project, root, MaxClipboard::PluginMode::builtInOnly);
                        int clipsAfter = 0; for (auto t : te::getAudioTracks (project.getEdit())) clipsAfter += t->getClips().size();
                        std::cout << "CLIPTEST pasted " << m << " tracks, clips " << clipsBefore << " -> " << clipsAfter
                                  << ", patterns " << pats << " -> " << project.getPatterns().numPatterns()
                                  << ", drum channels " << project.getPatterns().getChannelTracks().size() << std::endl;
                    });
                if (shot.contains ("warptest"))
                {
                    // synthetic loops: kick on every beat + a chord pad, then follow the project
                    auto make = [] (const File& f, double bpm, double seconds, int rootMidi, bool minor)
                    {
                        const double sr = 44100; auto n = (int) (sr * seconds);
                        AudioBuffer<float> b (1, n); b.clear();
                        auto spb = 60.0 / bpm;
                        for (double t = 0; t < seconds; t += spb)
                            for (int i = 0; i < (int) (sr * 0.12) && (int) (t * sr) + i < n; ++i)
                            {
                                auto x = i / sr;
                                b.addSample (0, (int) (t * sr) + i, 0.8f * (float) (std::sin (2 * MathConstants<double>::pi * (55 + 90 * std::exp (-x * 40)) * x) * std::exp (-x * 18)));
                            }
                        for (int k : { 0, minor ? 3 : 4, 7, 12 })
                        {
                            auto f0 = 440.0 * std::pow (2.0, (rootMidi + k - 69) / 12.0);
                            for (int i = 0; i < n; ++i) b.addSample (0, i, 0.06f * (float) std::sin (2 * MathConstants<double>::pi * f0 * i / sr));
                        }
                        f.deleteFile();
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 16, {}, 0));
                        w->writeFromAudioSampleBuffer (b, 0, n);
                    };
                    auto dir = File::getSpecialLocation (File::tempDirectory);
                    auto f1 = dir.getChildFile ("ms_loop1.wav"), f2 = dir.getChildFile ("ms_loop2.wav");
                    make (f1, 100.0, 4 * 4 * 60.0 / 100.0, 57, true);     // 4 bars, 100 BPM, A minor
                    make (f2, 93.0, 3.3, 62, false);                      // not bar-aligned, 93 BPM, D major
                    auto& e = project.getEdit();
                    e.tempoSequence.getTempo (0)->setBpm (120.0);
                    e.state.setProperty ("maxKey", "Cm", nullptr);
                    for (auto f : { f1, f2 })
                    {
                        auto info = Warp::analyse (project.engine, f);
                        std::cout << "WARPTEST " << f.getFileName() << ": " << Warp::describe (info) << " conf " << info.keyConfidence << std::endl;
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        if (auto c = t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { te::TimePosition(), te::TimeDuration::fromSeconds (te::AudioFile (e.engine, f).getLength()) }, {} }, false))
                        {
                            {
                        std::vector<float> m0; double r0 = 0; Warp::readMono (project.engine, f, m0, r0);
                        for (int k = 0; k < 4; ++k) { auto hm = Warp::harmonyOf (m0, r0, k * 2.0, k * 2.0 + 2.0); std::cout << "CHORDFOLLOW source bar " << (k + 1) << " plays " << (hm.root >= 0 ? Warp::names[hm.root] : "?") << (hm.minor ? "m" : "") << std::endl; }
                    }
                    auto msg = Warp::autoFollowOnInsert (*c);
                            std::cout << "WARPTEST " << msg << " | length " << c->getPosition().getLength().inSeconds() << " pitch " << c->getPitchChange() << std::endl;
                        }
                    }
                    Chords::add (e, 0, 4, "F"); Chords::add (e, 4, 4, "G");
                    auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    if (auto c = t->insertWaveClip ("chordtest", f1, { { te::TimePosition(), te::TimeDuration::fromSeconds (4.0) }, {} }, false))
                    {
                        auto n = Warp::followChords (*c, Warp::analyse (project.engine, f1));
                        std::cout << "WARPTEST chords parts " << n;
                        for (auto cc : t->getClips()) if (auto w = dynamic_cast<te::WaveAudioClip*> (cc)) std::cout << " [" << w->getPosition().getStart().inSeconds() << " " << w->getPitchChange() << "]";
                        std::cout << std::endl;
                    }
                    if (auto c = dynamic_cast<te::WaveAudioClip*> (t->getClips().getFirst()))
                        std::cout << "WARPTEST warp markers " << Warp::warpToGrid (*c, 0.25, 1.0f) << std::endl;
                }
                if (shot.contains ("region"))
                    Timer::callAfterDelay (500, [this]
                    {
                        te::Clip* pick = nullptr;
                        for (auto t : te::getAudioTracks (project.getEdit()))
                            for (auto c : t->getClips())
                                if (pick == nullptr || (dynamic_cast<te::WaveAudioClip*> (c) != nullptr && dynamic_cast<te::WaveAudioClip*> (pick) == nullptr)) pick = c;
                        if (pick) { project.getSelection().selectOnly (pick); Settings::get().setValue ("regionInspectorMore", true); }
                    });
                if (shot.contains ("chords"))
                {
                    arrange.setShowChords (true);
                    int b = 0;
                    for (auto n : { "C", "Am", "F", "G", "Dm7", "Bb", "Fmaj7", "E" }) { Chords::add (project.getEdit(), b, 4.0, n); b += 4; }
                    if (shot.contains ("players"))
                    {
                        auto l = Chords::list (project.getEdit(), false);
                        l.getChild (3).setProperty (Chords::nameID, "G/B", nullptr);
                        l.getChild (5).setProperty (Chords::confID, 0.4, nullptr);
                        Players::create (project.getEdit(), ChordPlay::Role::bass, 4);
                        Players::create (project.getEdit(), ChordPlay::Role::piano, 2);
                        Players::create (project.getEdit(), ChordPlay::Role::arp, 2);
                    }
                }
                if (shot.contains ("tempo"))
                {
                    arrange.setShowTempo (true);
                    auto& ts = project.getEdit().tempoSequence;
                    ts.insertTempo (te::BeatPosition::fromBeats (16.0), 120.0, 1.0f);
                    ts.insertTempo (te::BeatPosition::fromBeats (32.0), 150.0, 0.0f);
                    if (auto sig = ts.insertTimeSig (te::BeatPosition::fromBeats (32.0))) sig->setStringTimeSig ("6/8");
                }
                if (shot.contains ("marquee")) { arrange.view.marqueeStart = 2.0; arrange.view.marqueeEnd = 5.0; for (auto t : te::getAudioTracks (project.getEdit())) if (t->getName().startsWith ("H") || t->getName() == "Snare") arrange.view.marqueeTracks.insert (t->itemID); arrange.view.changed(); }
                if (shot.contains ("takeenv"))
                    for (auto t : te::getAudioTracks (project.getEdit()))
                        if (t->getName() == "Synth")
                            for (auto c : t->getClips())
                            {
                                Take::show (*c, Take::Kind::vol);
                                if (auto m = Take::modifierFor (*c, Take::Kind::vol, true))
                                {
                                    auto& cv = m->getCurve (te::CurveModifierType::scale).curve;
                                    for (int i = 0; i <= 8; ++i) cv.addPoint (te::EditPosition (te::BeatPosition::fromBeats (i * 2.0)), 0.5f + 0.45f * (float) std::sin (i * 0.8), 0.0f, nullptr);
                                }
                            }
                if (shot.contains ("specdemo"))
                {
                    // keeps feeding pink-ish noise + a tone so the shot shows live bars
                    static std::function<void()> feed;
                    feed = []
                    {
                        std::vector<float> buf (4096); static Random rnd; static float b0 = 0; static int k = 0;
                        for (size_t i = 0; i < buf.size(); ++i) { b0 = 0.97f * b0 + 0.03f * (rnd.nextFloat() * 2 - 1); buf[i] = 2.5f * b0 + 0.05f * (rnd.nextFloat() * 2 - 1) + 0.3f * std::sin ((float) (k * 4096 + (int) i) * 0.0131f); }
                        ++k;
                        SpectrumAnalyzer::get().push (buf.data(), nullptr, (int) buf.size());
                        Timer::callAfterDelay (40, [] { feed(); });
                    };
                    feed();
                }
                if (shot.contains ("toolbar")) commands.invokeDirectly (Cmd::toggleToolbar, true);
                if (shot.contains ("smart")) commands.invokeDirectly (Cmd::toggleSmart, true);
                if (shot.contains ("slot")) showSlotSearch (project.selectedTrack.get(), 1, &sideStrip);
                if (shot.contains ("about")) commands.invokeDirectly (Cmd::about, true);
            });
    }

    //==============================================================================
    // File > Export MIDI: the selected MIDI clips (or all of them), one MIDI track per Max track, with the tempo
    bool writeMidiFile (const File& dest, bool selectedOnly)
    {
        auto& e = project.getEdit();
        const int ppq = 960;
        MidiFile mf;
        mf.setTicksPerQuarterNote (ppq);
        MidiMessageSequence meta;
        auto& ts = e.tempoSequence;
        // (2026-11-14, review Q2 / Q3) the engine counts beats in the time signature's note (an eighth in 6/8); a MIDI file
        // counts quarter notes - so beats x 4 / denominator (a 6/8 song came out twice as long)
        const double qPerBeat = 4.0 / jmax (1, ts.getTimeSig (0) != nullptr ? ts.getTimeSig (0)->denominator.get() : 4);
        for (int i = 0; i < ts.getNumTempos(); ++i)
            if (auto* t = ts.getTempo (i))
            {
                auto m = MidiMessage::tempoMetaEvent ((int) (60000000.0 / (t->getBpm() * qPerBeat)));
                m.setTimeStamp (t->getStartBeat().inBeats() * qPerBeat * ppq);
                meta.addEvent (m);
            }
        if (auto* sig = ts.getTimeSig (0)) meta.addEvent (MidiMessage::timeSignatureMetaEvent (sig->numerator, sig->denominator));
        mf.addTrack (meta);
        auto selected = project.getSelection().getItemsOfType<te::MidiClip>();
        int notes = 0;
        for (auto at : te::getAudioTracks (e))
        {
            MidiMessageSequence seq;
            seq.addEvent (MidiMessage::textMetaEvent (3, at->getName()));
            for (auto c : at->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                {
                    if (selectedOnly && ! selected.contains (mc)) continue;
                    if (mc->isMuted()) continue;
                    const int ch = jlimit (1, 16, mc->getMidiChannel().getChannelNumber());
                    // where the notes really play: from the clip's content start (a clip trimmed on the left was exported a
                    // bar late, with the hidden notes too) and only inside the clip
                    const double clipStart = mc->getStartBeat().inBeats(), clipEnd = mc->getEndBeat().inBeats();
                    const double offset = ts.toBeats (mc->getTimeOfContentBeat (te::BeatPosition())).inBeats();
                    for (auto n : mc->getSequence().getNotes())
                    {
                        auto s = jmax (clipStart, n->getStartBeat().inBeats() + offset);
                        auto en = jmin (clipEnd, n->getEndBeat().inBeats() + offset);
                        if (en <= s) continue;
                        auto on = MidiMessage::noteOn (ch, n->getNoteNumber(), (uint8) jlimit (1, 127, n->getVelocity()));
                        on.setTimeStamp (s * qPerBeat * ppq);
                        auto off = MidiMessage::noteOff (ch, n->getNoteNumber());
                        off.setTimeStamp (en * qPerBeat * ppq);
                        seq.addEvent (on); seq.addEvent (off);
                        ++notes;
                    }
                }
            if (seq.getNumEvents() > 1) { seq.sort(); seq.updateMatchedPairs(); mf.addTrack (seq); }
        }
        if (notes == 0) return false;
        dest.deleteFile();
        FileOutputStream out (dest);
        return out.openedOk() && mf.writeTo (out, 1);
    }

    void exportMidi()
    {
        const bool sel = ! project.getSelection().getItemsOfType<te::MidiClip>().isEmpty();
        auto name = project.getFile() != File() ? project.getFile().getFileNameWithoutExtension() : String ("Max Studio");
        midiChooser = std::make_unique<FileChooser> (sel ? "Export the selected MIDI clips" : "Export every MIDI clip",
                                                     File::getSpecialLocation (File::userDesktopDirectory).getChildFile (name + ".mid"), "*.mid");
        midiChooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, sel] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File()) return;
            f = f.withFileExtension ("mid");
            setStatus (writeMidiFile (f, sel) ? "MIDI exported: " + f.getFileName() : String ("No MIDI notes to export"));
        });
    }
    std::unique_ptr<FileChooser> midiChooser;
    struct FnTimer : public Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } };
    bool spaceWasDown = false;
    double lastSpaceToggle = 0;
    // one Space press = one play / stop, whichever way it arrived (key event, window-server poll, Intel helper).
    // A press is known by WHEN it happened (seconds since boot, the same clock in every process): the key event a
    // plugin held back until the mouse was released is recognised as the press the poll already played / stopped
    void spacePressed (double at)
    {
        if (std::abs (at - lastSpaceToggle) < 0.12) { spaceLog ("  same press: ignored"); return; }
        lastSpaceToggle = at;
        spaceLog ("  PLAY / STOP");
        top.togglePlay();                                   // (directly: no command routing in between)
        Timer::callAfterDelay (60, [this] { spaceLog (String ("  transport now ") + (project.getEdit().getTransport().isPlaying() ? "PLAYING" : "stopped")); });
    }
    // what happens to Space, for finding out why it does not play somewhere: Max Studio drive / Logs / space.log
    // (the first 400 lines of a run)
    int spaceLogLines = 0;
    void spaceLog (const String& s)
    {
       #if JUCE_MAC
        if (++spaceLogLines > 400) return;
        File dir ("/Volumes/T9/Max Studio/Logs");
        if (! dir.getParentDirectory().isDirectory()) return;
        dir.createDirectory();
        auto f = dir.getChildFile ("space.log");
        if (spaceLogLines == 1) f.replaceWithText ("Max Studio " + String (JUCE_APPLICATION_VERSION_STRING) + " " + Time::getCurrentTime().toString (true, true) + "\n");
        f.appendText (Time::getCurrentTime().formatted ("%H:%M:%S") + String::formatted (".%03d ", Time::getCurrentTime().getMilliseconds()) + s + "\n");
       #else
        ignoreUnused (s);
       #endif
    }

    //==============================================================================
    // Track templates: a track with its plugins, sends and settings (no clips), in Music / Max Studio / Track Templates
    static File trackTemplatesDir() { auto d = Settings::userDir().getChildFile ("Track Templates"); d.createDirectory(); return d; }

    static ValueTree templateStateOf (te::Track& t)
    {
        auto v = t.state.createCopy();
        for (int i = v.getNumChildren(); --i >= 0;)
        {
            auto type = v.getChild (i).getType().toString();
            if (type.containsIgnoreCase ("CLIP") || type == "TAKES") v.removeChild (i, nullptr);
        }
        return v;
    }

    bool saveTrackTemplateTo (te::Track& t, const File& f)
    {
        if (auto xml = templateStateOf (t).createXml()) return xml->writeTo (f);
        return false;
    }

    te::Track* insertTrackTemplate (const File& f)
    {
        auto xml = parseXML (f);
        if (xml == nullptr) { setStatus ("Not a track template: " + f.getFileName()); return nullptr; }
        auto& e = project.getEdit();
        auto v = ValueTree::fromXml (*xml);
        te::EditItemID::remapIDs (v, nullptr, e);
        e.getUndoManager().beginNewTransaction ("Insert track from template");
        auto after = project.selectedTrack != nullptr ? te::TrackInsertPoint (*project.selectedTrack, false) : te::TrackInsertPoint::getEndOfTracks (e);
        auto t = e.insertTrack (after, v, nullptr);
        if (t == nullptr) { setStatus ("The template could not be inserted"); return nullptr; }
        project.selectTrack (t.get());
        setStatus ("Track inserted from template: " + f.getFileNameWithoutExtension());
        return t.get();
    }

    // a template onto a track that is there: its plugins, sends, volume and pan become the template's; the track keeps
    // its name, colour and clips (Smart Inspector > From Template)
    bool applyTrackTemplate (te::Track& t, const File& f)
    {
        auto xml = parseXML (f);
        if (xml == nullptr) { setStatus ("Not a track template: " + f.getFileName()); return false; }
        auto& e = project.getEdit();
        auto v = ValueTree::fromXml (*xml);
        te::EditItemID::remapIDs (v, nullptr, e);
        e.getUndoManager().beginNewTransaction ("Load template " + f.getFileNameWithoutExtension());
        Array<te::Plugin*> old;
        for (auto p : t.pluginList) old.add (p);
        for (auto* p : old) p->deleteFromParent();
        int n = 0;
        for (auto c : v)
            if (c.hasType (te::IDs::PLUGIN)) { t.pluginList.insertPlugin (c.createCopy(), -1); ++n; }
        setStatus ("Template " + f.getFileNameWithoutExtension() + " loaded onto " + t.getName() + " (" + String (n) + " plugins)");
        return true;
    }

    void showTemplateMenu (Component* origin)
    {
        te::Track::Ptr t = project.selectedTrack;
        if (t == nullptr) { setStatus ("Select a track first"); return; }
        auto files = trackTemplatesDir().findChildFiles (File::findFiles, false, "*.maxtrack");
        files.sort();
        PopupMenu m, asNew;
        m.addSectionHeader ("Load onto " + t->getName() + " (its clips stay)");
        for (auto f : files)
        {
            m.addItem (f.getFileNameWithoutExtension(), [this, t, f] { applyTrackTemplate (*t, f); });
            asNew.addItem (f.getFileNameWithoutExtension(), [this, f] { insertTrackTemplate (f); });
        }
        if (files.isEmpty()) m.addItem ("(no track templates yet: Save as Template makes one)", false, false, [] {});
        m.addSeparator();
        m.addSubMenu ("Insert as a new track", asNew, ! files.isEmpty());
        m.addItem ("Show templates folder", [] { trackTemplatesDir().revealToUser(); });
        m.showMenuAsync (origin != nullptr ? PopupMenu::Options().withMousePosition() : PopupMenu::Options());
    }

    void saveTrackTemplate()
    {
        auto t = project.selectedTrack;
        if (t == nullptr) { setStatus ("Select a track first"); return; }
        auto* aw = new AlertWindow ("Save Track as Template", "Name of the template (plugins, sends and settings are kept, clips are not):", MessageBoxIconType::NoIcon);
        aw->addTextEditor ("n", t->getName());
        aw->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        te::Track::Ptr keep (t.get());
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, keep] (int r)
        {
            auto name = File::createLegalFileName (aw->getTextEditorContents ("n").trim());
            if (r == 1 && name.isNotEmpty())
            {
                auto f = trackTemplatesDir().getChildFile (name + ".maxtrack");
                setStatus (saveTrackTemplateTo (*keep, f) ? "Track template saved: " + name : String ("The template could not be saved"));
            }
        }), true);
    }

    //==============================================================================
    // Track > Find Track (Option+Cmd+F): type part of a name, the first match is selected and scrolled into view
    void findTrack()
    {
        auto* aw = new AlertWindow ("Find Track", "Part of the track's name:", MessageBoxIconType::NoIcon);
        aw->addTextEditor ("n", lastTrackSearch);
        aw->addButton ("Find", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int r)
        {
            if (r != 1) return;
            lastTrackSearch = aw->getTextEditorContents ("n").trim();
            if (auto* t = findTrackNamed (lastTrackSearch))
            {
                project.selectTrack (t);
                arrange.scrollToTrack (t);
                setStatus ("Found: " + t->getName());
            }
            else setStatus ("No track named like \"" + lastTrackSearch + "\"");
        }), true);
    }
    te::Track* findTrackNamed (const String& q)
    {
        if (q.isEmpty()) return nullptr;
        // the next match after the selected track, so pressing it again walks through all matches
        auto all = te::getAllTracks (project.getEdit());
        auto start = all.indexOf (project.selectedTrack.get()) + 1;
        for (int k = 0; k < all.size(); ++k)
        {
            auto* t = all[(start + k) % all.size()];
            if (! t->isMasterTrack() && ! t->isTempoTrack() && ! t->isMarkerTrack() && ! t->isChordTrack() && ! t->isArrangerTrack()
                && t->getName().containsIgnoreCase (q))
                return t;
        }
        return nullptr;
    }
    String lastTrackSearch;

    //==============================================================================
    // File > Collect Media: every audio file used from outside the project folder is copied into <project>/Audio
    // and the clips point to the copy (Undo points them back; the copies stay). -1 = the project is not saved yet.
    // File > Clean Unused Audio...: the project folder's audio that nothing refers to, listed first, then moved to the
    // Trash (see UnusedAudio.h for what counts as used)
    void cleanUnusedAudio()
    {
        if (! project.hasFile()) { setStatus ("Save the project first, then clean its unused audio"); return; }
        const auto folder = project.getFile().getParentDirectory();
        String refs;
        UnusedAudio::collectStrings (project.getEdit().state, refs);
        Array<File> also { project.recoveryFile() };
        auto result = std::make_shared<UnusedAudio::Result>();
        Component::SafePointer<MainComponent> safe (this);
        runInBackground ("Looking for unused audio", [folder, refs, also, result] { *result = UnusedAudio::scan (folder, refs, also); },
                         [this, folder, result]
        {
            auto& r = *result;
            if (r.unused.isEmpty())
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Clean Unused Audio",
                    "Every audio file in the project folder is used (" + String (r.used) + " files"
                    + (r.keptRecent > 0 ? ", " + String (r.keptRecent) + " changed today are kept" : String()) + ").");
                return;
            }
            String list;
            for (int i = 0; i < jmin (40, r.unused.size()); ++i)
                list << r.unused[i].getRelativePathFrom (folder) << "   " << File::descriptionOfSizeInBytes (r.unused[i].getSize()) << "\n";
            if (r.unused.size() > 40) list << "... and " << (r.unused.size() - 40) << " more\n";
            auto* aw = new AlertWindow ("Clean Unused Audio",
                String (r.unused.size()) + " audio files (" + File::descriptionOfSizeInBytes (r.unusedBytes) + ") are used by no project file in this folder "
                "(this project, its versions, its backups, the recovery copy). They go to the Trash - nothing is deleted - and a list of them "
                "is written next to the project.\n\nKept: " + String (r.used) + " used files"
                + (r.keptRecent > 0 ? ", " + String (r.keptRecent) + " changed in the last 24 hours" : String()) + ".\n"
                "A sample loaded into another maker's sampler from this folder cannot be seen here: check the list.",
                MessageBoxIconType::QuestionIcon);
            aw->addTextBlock (list);
            aw->addButton ("Move to Trash", 1);
            aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            auto files = r.unused;
            aw->enterModalState (true, ModalCallbackFunction::create ([this, folder, files] (int res)
            {
                if (res != 1) return;
                StringArray failed;
                const int n = UnusedAudio::moveToTrash (folder, files, failed);
                setStatus (String (n) + " unused audio files moved to the Trash" + (failed.isEmpty() ? String() : " - could not move: " + failed.joinIntoString (", ")));
            }), true);
        });
        (void) safe;
    }

    // (2026-11-14, review D11) after a crash: takes recorded after the last saved / recovery copy are on disk but not in
    // the project - offered back on new tracks (their place in the song was not saved: they start at the beginning)
    void offerOrphanedRecordings (Time since)
    {
        Component::SafePointer<MainComponent> safe (this);
        Timer::callAfterDelay (1200, [safe, since]
        {
            if (safe == nullptr) return;
            auto files = safe->project.orphanedRecordings (since);
            if (files.isEmpty()) return;
            String names;
            for (int i = 0; i < jmin (12, files.size()); ++i) names << files[i].getFileName() << "\n";
            if (files.size() > 12) names << "... and " << (files.size() - 12) << " more\n";
            AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Recordings found",
                String (files.size()) + " audio file" + (files.size() > 1 ? "s were" : " was") + " recorded after the last saved copy and "
                + (files.size() > 1 ? "are" : "is") + " not in the project:\n\n" + names
                + "\nAdd them on new tracks? (Their place in the song was not saved: they start at the beginning - move them where they belong.)",
                "Add on new tracks", "Not now", nullptr,
                ModalCallbackFunction::create ([safe, files] (int r)
                {
                    if (r != 1 || safe == nullptr) return;
                    auto& e = safe->project.getEdit();
                    e.getUndoManager().beginNewTransaction ("Recovered recordings");
                    for (auto& f : files)
                    {
                        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        if (t == nullptr) continue;
                        t->setName (f.getFileNameWithoutExtension());
                        te::AudioFile af (e.engine, f);
                        t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { te::TimePosition(), te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);
                    }
                    safe->setStatus (String (files.size()) + " recovered recording(s) added on new tracks");
                }));
        });
    }

    int collectMedia()
    {
        auto pf = project.getFile();
        if (! pf.existsAsFile()) return -1;
        auto folder = pf.getParentDirectory();
        auto audio = folder.getChildFile ("Audio");
        auto& e = project.getEdit();
        e.getUndoManager().beginNewTransaction ("Collect media");
        std::map<String, File> copied;
        int n = 0;
        // one file into Audio/ (once, however many clips / takes use it); File() when it could not be copied
        auto copyIn = [&] (const File& f) -> File
        {
            auto& dest = copied[f.getFullPathName()];
            if (dest == File())
            {
                audio.createDirectory();
                dest = audio.getChildFile (f.getFileName());
                // (2026-11-14, review D4 / Q4 / C7) a file of the same name there is used only if its CONTENT is the
                // same - two different "Vocal.wav" of the same length (same size) were swapped silently before
                if (dest.existsAsFile() && ! dest.hasIdenticalContentTo (f)) dest = audio.getNonexistentChildFile (f.getFileNameWithoutExtension(), f.getFileExtension());
                if (! dest.existsAsFile() && ! f.copyFileTo (dest)) { dest = File(); return {}; }
                ++n;
            }
            return dest;
        };
        for (auto t : te::getAudioTracks (e))
            for (auto c : t->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    auto f = w->getOriginalFile();
                    if (f.existsAsFile() && ! f.isAChildOf (folder))
                        if (auto dest = copyIn (f); dest != File())
                            w->getSourceFileReference().setToFile (dest, te::SourceFileReference::PathStyle::alwaysRelative, false);
                    // (review D5) the takes too: comp lanes and Match's take 1 were left outside the project
                    for (auto take : w->state.getChildWithName (te::IDs::TAKES))
                        if (take.hasProperty (te::IDs::source))
                        {
                            te::SourceFileReference sfr (e, take, te::IDs::source);
                            auto tf = sfr.getFile();
                            if (tf.existsAsFile() && ! tf.isAChildOf (folder))
                                if (auto dest = copyIn (tf); dest != File()) sfr.setToFile (dest, te::SourceFileReference::PathStyle::alwaysRelative, false);
                        }
                }
        return n;
    }

    //==============================================================================
    // Item > Bounce in Place (Option+Cmd+B): the selected clips (or the selected track) are rendered with the
    // track's plugins to a new audio track; the original track is muted (Undo brings it back)
    // (2026-11-14, review W7) every track that has selected clips is bounced (only the first was before); only the
    // clips that were rendered are muted - the rest of the source track keeps playing (the whole track was muted);
    // the new track goes where the source went (its output routing). A track selected with no clips selected: the
    // whole track, muted as before.
    te::Track* bounceInPlace()
    {
        auto& e = project.getEdit();
        std::vector<std::pair<te::ClipTrack*, te::TimeRange>> jobs;
        bool clipsChosen = false;
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
            if (auto ct = dynamic_cast<te::ClipTrack*> (c->getTrack()))
            {
                clipsChosen = true;
                auto it = std::find_if (jobs.begin(), jobs.end(), [ct] (auto& j) { return j.first == ct; });
                if (it == jobs.end()) jobs.push_back ({ ct, c->getPosition().time });
                else it->second = it->second.getUnionWith (c->getPosition().time);
            }
        if (jobs.empty() && project.selectedTrack != nullptr)
            if (auto ct = dynamic_cast<te::ClipTrack*> (project.selectedTrack.get()))
            {
                te::TimeRange range; bool any = false;
                for (auto c : ct->getClips()) { range = any ? range.getUnionWith (c->getPosition().time) : c->getPosition().time; any = true; }
                if (any) jobs.push_back ({ ct, range });
            }
        if (jobs.empty()) { setStatus ("Select clips (or a track with clips) to bounce"); return nullptr; }

        auto dir = (project.getFile().existsAsFile() ? project.getFile().getParentDirectory() : Settings::userDir()).getChildFile ("Bounced");
        dir.createDirectory();
        te::Track* lastNew = nullptr;
        int done = 0;
        for (auto& [src, range] : jobs)
        {
            te::Renderer::Parameters p (e);
            p.destFile = dir.getNonexistentChildFile (File::createLegalFileName (src->getName()) + " bounce", ".wav");
            p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
            p.bitDepth = 24;
            p.sampleRateForAudio = project.engine.getDeviceManager().getSampleRate() > 0 ? project.engine.getDeviceManager().getSampleRate() : 44100.0;
            p.time = range;
            BigInteger only; only.setBit (te::getAllTracks (e).indexOf (src));
            p.tracksToDo = only;
            String err;
            auto out = RenderView::render (p, err);
            if (! out.existsAsFile()) { setStatus ("Bounce failed on " + src->getName() + ": " + err); continue; }

            auto& um = e.getUndoManager();
            um.beginNewTransaction ("Bounce in place");
            auto nt = e.insertNewAudioTrack (te::TrackInsertPoint (*src, false), nullptr);
            if (nt == nullptr) continue;
            nt->setName (src->getName() + " (bounced)");
            nt->setColour (src->getColour());
            nt->insertWaveClip (src->getName() + " bounce", out, { { range.getStart(), range.getLength() }, {} }, false);
            if (auto sat = dynamic_cast<te::AudioTrack*> (src))                       // the same destination as the source
            {
                auto& so = sat->getOutput();
                if (auto* dst = so.getDestinationTrack()) nt->getOutput().setOutputToTrack (dst);
                else if (so.outputsToNone()) nt->getOutput().setOutputToNone();
                else if (! so.usesDefaultAudioOut()) nt->getOutput().setOutputToDeviceID (so.getOutputDeviceID());
            }
            if (clipsChosen)
            {
                for (auto c : src->getClips())                                        // the clips that were rendered
                    if (c->getPosition().time.overlaps (range)) c->state.setProperty (te::IDs::mute, true, &um);
            }
            else src->state.setProperty (te::IDs::mute, true, &um);                   // (through Undo, unlike setMute)
            lastNew = nt.get();
            ++done;
        }
        if (lastNew == nullptr) return nullptr;
        project.selectTrack (lastNew);
        setStatus (String (done) + (done == 1 ? " track" : " tracks") + " bounced to new tracks; " + (clipsChosen ? "the bounced clips are muted" : "the original is muted") + " (Cmd+Z undoes it)");
        return lastNew;
    }

    //==============================================================================
    // Item > Auto FX... (AutoFxDialog.h): the selected vocal clips (or the selected track) are rendered as they sound,
    // its phrases found, and the dialog shows what would go where on the project's tempo; Create puts each FX as a clip
    // on FX tracks in an "AUTO FX" bus folder under the vocal (made again: the old one is replaced; one Undo step).
    // The folder keeps what it was made from (the vocal's id, the range, the settings), so a clip's right-click
    // "Auto FX: another FX here" can make that one place again.
    struct AutoFxJob { std::shared_ptr<AutoFxUI::Source> source; te::Track::Ptr track; double start = 0, end = 0; };

    // the dialog's Listen: the project plays as usual and this adds the FX mix of the preview to the output (its own
    // sample counter from the same start, so it stays with the song; another rate is read through)
    struct AutoFxPlayer : public AudioIODeviceCallback
    {
        SpinLock lock;
        std::shared_ptr<AudioBuffer<float>> buf;
        double srcRate = 44100.0, devRate = 44100.0, pos = 0.0;
        void set (std::shared_ptr<AudioBuffer<float>> b, double rate, double fromSeconds)
        {
            const SpinLock::ScopedLockType sl (lock);
            buf = std::move (b); srcRate = rate; pos = fromSeconds * rate;
        }
        void clear() { const SpinLock::ScopedLockType sl (lock); buf.reset(); }
        // where it is (seconds on the vocal's time line), < 0 when idle
        double seconds() { const SpinLock::ScopedLockType sl (lock); return buf ? pos / srcRate : -1.0; }
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&) override
        {
            for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
            const SpinLock::ScopedTryLockType sl (lock);
            if (! sl.isLocked() || buf == nullptr) return;
            const double step = srcRate / devRate;
            const int len = buf->getNumSamples();
            for (int i = 0; i < n; ++i, pos += step)
            {
                const int j = (int) pos; const float f = (float) (pos - j);
                if (j < 0 || j + 1 >= len) continue;
                for (int c = 0; c < jmin (2, numOut); ++c)
                    if (out[c] != nullptr) { const float a = buf->getSample (c, j), b2 = buf->getSample (c, j + 1); out[c][i] = a + (b2 - a) * f; }
            }
        }
        void audioDeviceAboutToStart (AudioIODevice* d) override { if (d != nullptr && d->getCurrentSampleRate() > 0) devRate = d->getCurrentSampleRate(); }
        void audioDeviceStopped() override {}
    };
    AutoFxPlayer autoFxPlayer;
    bool autoFxPlayerOn = false;
    te::Track::Ptr autoFxMutedFolder;              // the old AUTO FX of the vocal, quiet while the preview plays

    void autoFxListen (const AutoFxJob& job, std::shared_ptr<AudioBuffer<float>> mix, double sr, double from)
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        if (! autoFxPlayerOn) { project.engine.getDeviceManager().deviceManager.addAudioCallback (&autoFxPlayer); autoFxPlayerOn = true; }
        // the AUTO FX already made for this vocal would play twice: muted for the preview (not an Undo step)
        if (autoFxMutedFolder == nullptr)
            for (auto t : te::getAllTracks (e))
                if (job.track != nullptr && t->state.getProperty ("maxAutoFx").toString() == job.track->itemID.toString() && ! t->isMuted (false))
                { t->state.setProperty (te::IDs::mute, true, nullptr); autoFxMutedFolder = t; }
        tr.stop (false, false);
        tr.setPosition (te::TimePosition::fromSeconds (job.start + from));
        autoFxPlayer.set (std::move (mix), sr, from);
        project.wakeForPlay();
        tr.play (false);
        // (278) the preview plays only with the transport: stopped anywhere else (Space in the main window, the end
        // of the song...), it is cleared - before, it played on by itself next to the project, twice with the FX tracks
        autoFxWatch.idle = 0;
        autoFxWatch.f = [this]
        {
            if (autoFxPlayer.seconds() < 0.0) { autoFxWatch.stopTimer(); return; }
            if (project.getEdit().getTransport().isPlaying()) { autoFxWatch.idle = 0; return; }
            if (++autoFxWatch.idle >= 2) autoFxStopListening (false);
        };
        autoFxWatch.startTimerHz (20);
    }
    void autoFxStopListening (bool stopTransport = true)
    {
        const bool was = autoFxPlayer.seconds() >= 0.0;
        autoFxPlayer.clear();
        autoFxWatch.stopTimer();
        if (was && stopTransport) project.getEdit().getTransport().stop (false, false);
        if (autoFxMutedFolder != nullptr) { autoFxMutedFolder->state.setProperty (te::IDs::mute, false, nullptr); autoFxMutedFolder = nullptr; }
    }
    struct AutoFxWatch : Timer { std::function<void()> f; int idle = 0; void timerCallback() override { if (f) f(); } } autoFxWatch;
    std::map<String, AutoFxJob> autoFxJobs;      // by the vocal track's id (the analysis, while the app runs)

    // "Cm", "F#", "Bbm" ... -> a key (tonic -1 when there is none)
    static maxdsp::autofx::Key parseKey (const String& k)
    {
        maxdsp::autofx::Key key;
        auto t = k.trim();
        if (t.isEmpty()) return key;
        static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 };   // A B C D E F G
        const auto c = CharacterFunctions::toUpperCase (t[0]);
        if (c < 'A' || c > 'G') return key;
        int pc = base[c - 'A'], i = 1;
        if (t.length() > 1 && (t[1] == '#' || t[1] == 0x266f)) { ++pc; ++i; }
        else if (t.length() > 1 && (t[1] == 'b' || t[1] == 0x266d)) { --pc; ++i; }
        key.tonic = (pc + 12) % 12;
        key.minor = t.substring (i).trim().startsWithIgnoreCase ("m") && ! t.substring (i).trim().startsWithIgnoreCase ("maj");
        return key;
    }

    std::optional<AutoFxJob> prepareAutoFxFor (te::Track* src, te::TimeRange range)
    {
        auto& e = project.getEdit();
        if (src == nullptr || range.getLength().inSeconds() <= 0.0) return {};
        const double rate = project.engine.getDeviceManager().getSampleRate() > 0 ? project.engine.getDeviceManager().getSampleRate() : 44100.0;
        // the vocal read from its clips themselves (user, 19:47: no render - the dry recording, with the clip's gain and
        // fades); a clip that is stretched, warped, reversed, looped or pitched is rendered as it sounds instead
        std::optional<AudioBuffer<float>> direct = readClipsDry (*src, range, rate);
        if (direct) return makeAutoFxJob (*direct, rate, src, range);
        auto dir = (project.getFile().existsAsFile() ? project.getFile().getParentDirectory() : Settings::userDir()).getChildFile ("Auto FX");
        dir.createDirectory();
        te::Renderer::Parameters p (e);
        p.destFile = dir.getChildFile (File::createLegalFileName (src->getName()) + " (source).wav");
        p.destFile.deleteFile();
        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 24;
        p.sampleRateForAudio = project.engine.getDeviceManager().getSampleRate() > 0 ? project.engine.getDeviceManager().getSampleRate() : 44100.0;
        p.time = range;
        BigInteger only; only.setBit (te::getAllTracks (e).indexOf (src));
        p.tracksToDo = only;
        String err;
        auto out = RenderView::render (p, err);
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (out.existsAsFile() ? fm.createReaderFor (out) : nullptr);
        if (r == nullptr) { setStatus ("Auto FX: the vocal could not be rendered " + err); return {}; }
        AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        return makeAutoFxJob (b, r->sampleRate, src, range);
    }

    // the clips of `track` in `range`, mixed onto one buffer from the files (nothing rendered); none when a clip needs
    // its processing (stretch, warp, reverse, loop, pitch)
    std::optional<AudioBuffer<float>> readClipsDry (te::Track& track, te::TimeRange range, double rate)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&track);
        if (at == nullptr) return {};
        const double t0 = range.getStart().inSeconds(), len = range.getLength().inSeconds();
        AudioBuffer<float> out (1, (int) std::ceil (len * rate));
        out.clear();
        AudioFormatManager fm; fm.registerBasicFormats();
        int used = 0;
        for (auto c : at->getClips())
        {
            auto* w = dynamic_cast<te::WaveAudioClip*> (c);
            if (w == nullptr) continue;
            const auto pos = w->getPosition();
            const double cs = pos.getStart().inSeconds(), ce = pos.getEnd().inSeconds();
            if (ce <= t0 || cs >= t0 + len) continue;
            if (w->getAutoTempo() || w->getWarpTime() || w->getIsReversed() || w->isLooping() || std::abs (w->getPitchChange()) > 1e-4f
                || std::abs (w->getSpeedRatio() - 1.0) > 1e-6 || w->isMuted()) return {};
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (w->getOriginalFile()));
            if (r == nullptr || r->sampleRate <= 0) return {};
            const double from = std::max (cs, t0), to = std::min (ce, t0 + len);
            const double srcFrom = pos.getOffset().inSeconds() + (from - cs);
            const int64 a = (int64) std::floor (srcFrom * r->sampleRate) - 1;
            const int64 n = (int64) std::ceil ((to - from) * r->sampleRate) + 4;
            AudioBuffer<float> b ((int) r->numChannels, (int) n);
            b.clear();
            r->read (&b, 0, (int) n, a, true, true);
            const float gain = Decibels::decibelsToGain (w->getGainDB());
            const double fi = w->getFadeIn().inSeconds(), fo = w->getFadeOut().inSeconds();
            const int i0 = (int) std::lround ((from - t0) * rate), i1 = (int) std::lround ((to - t0) * rate);
            for (int i = jmax (0, i0); i < jmin (out.getNumSamples(), i1); ++i)
            {
                const double t = t0 + i / rate;                                   // time on the edit
                const double sp = (srcFrom + (t - from)) * r->sampleRate - (double) a; // its sample in `b`
                const int j = (int) sp; const float f = (float) (sp - j);
                if (j < 0 || j + 1 >= b.getNumSamples()) continue;
                float v = 0;
                for (int ch = 0; ch < b.getNumChannels(); ++ch) v += b.getSample (ch, j) + (b.getSample (ch, j + 1) - b.getSample (ch, j)) * f;
                v /= (float) b.getNumChannels();
                float g = gain;
                if (fi > 0 && t - cs < fi) g *= (float) ((t - cs) / fi);
                if (fo > 0 && ce - t < fo) g *= (float) ((ce - t) / fo);
                out.addSample (0, i, v * g);
            }
            ++used;
        }
        if (used == 0) return {};
        return out;
    }

    // the analysis of a vocal (one buffer, any channels) on the edit from range.start
    std::optional<AutoFxJob> makeAutoFxJob (const AudioBuffer<float>& b, double rate, te::Track* src, te::TimeRange range)
    {
        auto& e = project.getEdit();
        auto s = std::make_shared<AutoFxUI::Source>();
        s->sampleRate = rate;
        s->mono.assign ((size_t) b.getNumSamples(), 0.0f);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i) s->mono[(size_t) i] += b.getSample (ch, i) / (float) b.getNumChannels();
        s->length = (double) b.getNumSamples() / rate;
        s->phrases = maxdsp::autofx::findPhrases (s->mono.data(), s->mono.size(), s->sampleRate);
        s->name = src->getName();
        auto* ep = &e;
        const double t0 = range.getStart().inSeconds();
        s->tempo.toBeats = [ep, t0] (double t) { return ep->tempoSequence.toBeats (te::TimePosition::fromSeconds (t0 + t)).inBeats(); };
        s->tempo.toSeconds = [ep, t0] (double bt) { return ep->tempoSequence.toTime (te::BeatPosition::fromBeats (bt)).inSeconds() - t0; };
        auto& sig = e.tempoSequence.getTimeSigAt (range.getStart());
        s->tempo.beatsPerBar = jmax (1, (int) sig.numerator.get());
        s->tempoText = "Tempo " + String (e.tempoSequence.getBpmAt (range.getStart()), 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM  "
                       + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (sig.numerator.get()) + "/" + String (sig.denominator.get()) + "  (project)";
        // the song's sections (the arranger): a phrase that ends one gets a bigger FX; the chorus more FX, a verse fewer
        std::vector<double> ends;
        std::vector<std::tuple<double, double, double>> parts;     // start, end, weight
        for (auto t : te::getAllTracks (e))
            if (t->isArrangerTrack())
                if (auto ct = dynamic_cast<te::ClipTrack*> (t))
                    for (auto c : ct->getClips())
                    {
                        const double a = c->getPosition().getStart().inSeconds() - t0, z = c->getPosition().getEnd().inSeconds() - t0;
                        ends.push_back (z);
                        parts.emplace_back (a, z, maxdsp::autofx::sectionWeight (c->getName().toStdString()));
                    }
        s->sectionEnd = [ends] (double t) { for (auto x : ends) if (x - t > -0.25 && x - t < 2.0) return true; return false; };
        if (! parts.empty())
            s->sectionDensity = [parts] (double t) { for (auto& [a, z, w] : parts) if (t >= a && t < z) return w; return 1.0; };
        // the key: the project's, else found in the vocal (once, here - not at every change in the dialog)
        s->key = parseKey (e.state.getProperty ("maxKey").toString());
        if (s->key.tonic < 0) s->key = maxdsp::autofx::estimateKey (s->mono.data(), s->mono.size(), s->sampleRate);
        return AutoFxJob { s, src, t0, range.getEnd().inSeconds() };
    }

    std::optional<AutoFxJob> prepareAutoFx()
    {
        te::Track* src = nullptr;
        te::TimeRange range;
        bool any = false;
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
        {
            if (dynamic_cast<te::WaveAudioClip*> (c) == nullptr) continue;
            if (src == nullptr) src = c->getTrack();
            if (c->getTrack() != src) continue;
            range = any ? range.getUnionWith (c->getPosition().time) : c->getPosition().time;
            any = true;
        }
        if (! any && project.selectedTrack != nullptr)
            if (auto at = dynamic_cast<te::AudioTrack*> (project.selectedTrack.get()))
                for (auto c : at->getClips())
                {
                    src = at;
                    range = any ? range.getUnionWith (c->getPosition().time) : c->getPosition().time;
                    any = true;
                }
        // an AUTO FX folder, one of its tracks or clips selected: its vocal, over the range it was made for
        te::Track* afxFolder = nullptr;
        if (project.selectedTrack != nullptr && project.selectedTrack->state.hasProperty ("maxAutoFx")) afxFolder = project.selectedTrack.get();
        if (src != nullptr && src->getParentFolderTrack() != nullptr && src->getParentFolderTrack()->state.hasProperty ("maxAutoFx")) afxFolder = src->getParentFolderTrack();
        if (afxFolder == nullptr && src == nullptr && project.selectedTrack != nullptr && project.selectedTrack->getParentFolderTrack() != nullptr
            && project.selectedTrack->getParentFolderTrack()->state.hasProperty ("maxAutoFx")) afxFolder = project.selectedTrack->getParentFolderTrack();
        if (afxFolder != nullptr)
        {
            src = nullptr;
            for (auto t : te::getAllTracks (project.getEdit())) if (t->itemID.toString() == afxFolder->state.getProperty ("maxAutoFx").toString()) src = t;
            if (src == nullptr) { setStatus ("Auto FX: the vocal this AUTO FX was made from is gone"); return {}; }
            range = afxFolderRange (*afxFolder);
            any = true;
        }
        if (! any || src == nullptr) { setStatus ("Auto FX: select a vocal clip (or a vocal track)"); return {}; }
        // made before for this vocal, and the selection inside that range: the same range (so it opens as it was made)
        if (auto* f = autoFxFolderOf (*src))
        {
            const auto fr = afxFolderRange (*f);
            if (range.getStart() >= fr.getStart() - te::TimeDuration::fromSeconds (0.01) && range.getEnd() <= fr.getEnd() + te::TimeDuration::fromSeconds (0.01)) range = fr;
        }
        return prepareAutoFxFor (src, range);
    }

    te::Track* autoFxFolderOf (te::Track& vocal)
    {
        for (auto t : te::getAllTracks (project.getEdit())) if (t->state.getProperty ("maxAutoFx").toString() == vocal.itemID.toString()) return t;
        return nullptr;
    }
    static te::TimeRange afxFolderRange (te::Track& f)
    {
        return { te::TimePosition::fromSeconds ((double) f.state.getProperty ("maxAfxStart")), te::TimePosition::fromSeconds ((double) f.state.getProperty ("maxAfxEnd")) };
    }
    // the FX as they are now on an AUTO FX folder's tracks (moved, deleted, made again by hand - as they are), on the
    // job's time line
    std::vector<maxdsp::autofx::Event> eventsFromFolder (te::Track& folder, const AutoFxJob& job)
    {
        namespace af = maxdsp::autofx;
        std::vector<af::Event> out;
        auto* ft = dynamic_cast<te::FolderTrack*> (&folder);
        if (ft == nullptr) return out;
        AudioFormatManager fm; fm.registerBasicFormats();
        const double sr = job.source->sampleRate;
        for (auto sub : ft->getAllSubTracks (false))
            if (auto at = dynamic_cast<te::AudioTrack*> (sub))
            {
                const int kind = (int) at->state.getProperty ("maxAfxKind", -1);
                if (kind < 0 || kind >= af::numKinds) continue;
                for (auto c : at->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && ! w->isMuted())
                    {
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (w->getOriginalFile()));
                        if (r == nullptr) continue;
                        const auto pos = w->getPosition();
                        const int n = (int) std::lround (pos.getLength().inSeconds() * sr);
                        AudioBuffer<float> b (2, jmax (1, n)); b.clear();
                        r->read (&b, 0, b.getNumSamples(), (int64) std::lround (pos.getOffset().inSeconds() * r->sampleRate), true, true);
                        af::Event e;
                        e.kind = (af::Kind) kind;
                        e.start = pos.getStart().inSeconds() - job.start;
                        e.label = w->getName().toStdString();
                        e.phrase = (int) w->state.getProperty ("maxAfxPhrase", -1);
                        const float g = Decibels::decibelsToGain (w->getGainDB());
                        e.left.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
                        e.right.assign (b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0), b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0) + b.getNumSamples());
                        if (g != 1.0f) { for (auto& v : e.left) v *= g; for (auto& v : e.right) v *= g; }
                        out.push_back (std::move (e));
                    }
            }
        std::sort (out.begin(), out.end(), [] (const af::Event& a, const af::Event& b) { return a.start < b.start; });
        return out;
    }

    void autoFx()
    {
        auto job = prepareAutoFx();
        if (! job) return;
        if (job->source->phrases.empty()) { setStatus ("Auto FX: no sung phrases found in \"" + job->source->name + "\""); return; }
        auto* dlg = new AutoFxUI::Dialog (job->source);
        // made before (the same vocal and range): it opens as it was left - its settings, its dice, and the FX as they
        // are on the AUTO FX tracks now
        if (auto* f = job->track != nullptr ? autoFxFolderOf (*job->track) : nullptr)
            if (std::abs ((double) f->state.getProperty ("maxAfxStart") - job->start) < 0.01)
            {
                bool live = (bool) f->state.getProperty ("maxAfxLive", true);
                auto st = AutoFxUI::fromVar (JSON::parse (f->state.getProperty ("maxAfxSettings").toString()), &live);
                st.seed = (uint32_t) (int) f->state.getProperty ("maxAfxSeed", (int) st.seed);
                dlg->restore (st, live, eventsFromFolder (*f, *job));
            }
        Component::SafePointer<MainComponent> safe (this);
        dlg->onCreate = [safe, j = *job] (const maxdsp::autofx::Settings& st, const std::vector<maxdsp::autofx::Event>& ev, bool live)
        {
            if (safe != nullptr) safe->autoFxStopListening();          // the preview off before the FX tracks are there
            if (safe != nullptr) safe->createAutoFx (j, st, ev, live);
        };
        dlg->onPlay = [safe, j = *job] (std::shared_ptr<AudioBuffer<float>> mix, double sr, double from) { if (safe != nullptr) safe->autoFxListen (j, std::move (mix), sr, from); };
        dlg->onStop = [safe] { if (safe != nullptr) safe->autoFxStopListening(); };
        dlg->playPos = [safe] { return safe != nullptr && safe->project.getEdit().getTransport().isPlaying() ? safe->autoFxPlayer.seconds() : -1.0; };
        showInWindow ("Auto FX", dlg, this, false);
    }

    // an FX's audio as a file (24-bit stereo)
    static bool writeAutoFxFile (const File& f, const maxdsp::autofx::Event& ev, double sr)
    {
        AudioBuffer<float> b (2, (int) ev.left.size());
        b.copyFrom (0, 0, ev.left.data(), b.getNumSamples()); b.copyFrom (1, 0, ev.right.data(), b.getNumSamples());
        WavAudioFormat wav;
        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 2, 24, {}, 0));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    File autoFxDir (const String& vocalName)
    {
        auto d = (project.getFile().existsAsFile() ? project.getFile().getParentDirectory() : Settings::userDir()).getChildFile ("Auto FX")
                     .getNonexistentChildFile (File::createLegalFileName (vocalName) + " " + Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), {});
        d.createDirectory();
        return d;
    }
    // the lane of a kind in an AUTO FX folder (made when it is not there yet, in the kinds' order)
    te::AudioTrack* autoFxLane (te::FolderTrack& folder, int kind)
    {
        namespace af = maxdsp::autofx;
        auto& e = project.getEdit();
        const auto name = "FX " + String (af::kindName ((af::Kind) kind));
        te::Track* prev = nullptr;
        for (auto sub : folder.getAllSubTracks (false))
            if (auto at = dynamic_cast<te::AudioTrack*> (sub))
            {
                if (at->getName() == name) return at;
                if ((int) at->state.getProperty ("maxAfxKind", -1) < kind) prev = at;
            }
        auto t = e.insertNewAudioTrack (te::TrackInsertPoint (&folder, prev), nullptr);
        if (t == nullptr) return nullptr;
        t->setName (name);
        t->setColour (AutoFxUI::kindColour (kind));
        t->state.setProperty ("maxAfxKind", kind, &e.getUndoManager());
        return t.get();
    }
    te::Clip* placeAutoFx (te::AudioTrack& t, const maxdsp::autofx::Event& ev, const File& f, double start, double sr)
    {
        const double len = (double) ev.left.size() / sr;
        auto c = t.insertWaveClip (String (ev.label), f, { { te::TimePosition::fromSeconds (start + ev.start), te::TimeDuration::fromSeconds (len) }, {} }, false);
        if (c == nullptr) return nullptr;
        c->state.setProperty ("maxAfxPhrase", ev.phrase, nullptr);
        c->state.setProperty ("maxAfxSlot", ev.slot(), nullptr);
        return c.get();
    }

    // returns the AUTO FX folder made (or nullptr); `ev`: the FX as the dialog showed them (locked ones included)
    te::Track* createAutoFx (const AutoFxJob& job, const maxdsp::autofx::Settings& st, std::vector<maxdsp::autofx::Event> ev, bool liveBus)
    {
        namespace af = maxdsp::autofx;
        auto& e = project.getEdit();
        auto* src = job.track.get();
        auto& s = *job.source;
        if (src == nullptr || ! te::getAllTracks (e).contains (src)) { setStatus ("Auto FX: the vocal track is gone"); return nullptr; }
        if (ev.empty()) { setStatus ("Auto FX: nothing to place - switch more FX on or raise the density"); return nullptr; }

        auto dir = autoFxDir (src->getName());
        std::vector<File> files;
        for (size_t i = 0; i < ev.size(); ++i)
        {
            auto f = dir.getChildFile (String::formatted ("%03d ", (int) i + 1) + File::createLegalFileName (String (ev[i].label)) + ".wav");
            if (! writeAutoFxFile (f, ev[i], s.sampleRate)) { setStatus ("Auto FX: cannot write " + f.getFullPathName()); return nullptr; }
            files.push_back (f);
        }

        auto& um = e.getUndoManager();
        um.beginNewTransaction ("Auto FX");
        const auto id = src->itemID.toString();
        // the previous Auto FX of this vocal is replaced (Undo brings it back)
        for (auto t : te::getAllTracks (e))
            if (t->state.getProperty ("maxAutoFx").toString() == id) { project.selectTrack (nullptr); e.deleteTrack (t); break; }
        auto folder = e.insertNewFolderTrack (te::TrackInsertPoint (*src, false), nullptr, true);
        auto* ft = dynamic_cast<te::FolderTrack*> (folder.get());
        if (ft == nullptr) return nullptr;
        folder->setName ("AUTO FX");
        folder->setColour (AutoFxUI::kindColour (af::delayThrow));
        folder->state.setProperty ("maxAutoFx", id, &um);
        folder->state.setProperty ("maxAfxStart", job.start, &um);
        folder->state.setProperty ("maxAfxEnd", job.end, &um);
        folder->state.setProperty ("maxAfxLive", liveBus, &um);
        folder->state.setProperty ("maxAfxSettings", JSON::toString (AutoFxUI::toVar (st, liveBus), true), &um);
        folder->state.setProperty ("maxAfxSeed", (int) st.seed, &um);
        int placed = 0;
        std::set<int> kinds;
        for (size_t i = 0; i < ev.size(); ++i)
            if (auto* t = autoFxLane (*ft, (int) ev[i].kind))
                if (placeAutoFx (*t, ev[i], files[i], job.start, s.sampleRate) != nullptr) { ++placed; kinds.insert ((int) ev[i].kind); }
        // the live bus: an EQ, a little reverb, and a compressor the vocal ducks (the FX step back while it sings)
        if (liveBus)
        {
            auto& pc = e.getPluginCache();
            if (auto eq = pc.createNewPlugin (ChannelEQPlugin::xmlTypeName, {})) folder->pluginList.insertPlugin (eq, -1, nullptr);
            // a glue compressor for the whole bus (Max Comp, its "Mix Glue": the bus character, gentle) - set here, not
            // by its preset (that would be an Undo step of its own)
            if (auto gc = pc.createNewPlugin (MaxCompPlugin::xmlTypeName, {}))
            {
                folder->pluginList.insertPlugin (gc, -1, nullptr);
                if (auto* mc = dynamic_cast<MaxCompPlugin*> (gc.get()))
                {
                    const auto& pr = MaxCompPlugin::presets()[3];
                    mc->characterV = pr.character; mc->ratioModeV = pr.ratioMode; mc->scHzV = pr.scHz;
                    mc->amount->setParameter (pr.amount, sendNotification); mc->output->setParameter (pr.output, sendNotification); mc->mix->setParameter (pr.mix, sendNotification);
                    mc->state.setProperty ("presetName", pr.name, nullptr);
                }
            }
            if (auto rv = pc.createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
            {
                folder->pluginList.insertPlugin (rv, -1, nullptr);
                if (auto* v = dynamic_cast<MaxVerbPlugin*> (rv.get())) v->mix->setParameter (0.12f, sendNotification);
            }
            if (auto cp = pc.createNewPlugin (te::CompressorPlugin::xmlTypeName, {}))
            {
                folder->pluginList.insertPlugin (cp, -1, nullptr);
                if (auto* c = dynamic_cast<te::CompressorPlugin*> (cp.get()))
                {
                    c->setThreshold (Decibels::decibelsToGain (-30.0f));
                    c->setRatio (0.25f);                                     // 4 : 1
                    c->attackMs.setParameter (5.0f, sendNotification);
                    c->releaseMs.setParameter (250.0f, sendNotification);
                    c->useSidechainTrigger = true;
                    c->setSidechainSourceID (src->itemID);
                    c->guessSidechainRouting();
                }
            }
        }
        autoFxJobs[id] = job;
        project.selectTrack (src);
        arrange.repaintClips();
        setStatus ("Auto FX: " + String (placed) + " FX on " + String ((int) kinds.size()) + " tracks in AUTO FX" + (liveBus ? " (live bus: EQ, reverb, ducking)" : "") + " - Cmd+Z undoes it");
        return folder.get();
    }

    // a clip's right-click "Auto FX: another FX here": the FX of its phrase and place made again (another kind or note
    // value, from the same settings); the clip is replaced. Returns the new clip.
    te::Clip* autoFxAnotherHere (te::Clip& clip)
    {
        namespace af = maxdsp::autofx;
        auto& e = project.getEdit();
        auto* lane = clip.getTrack();
        auto* folder = lane != nullptr ? lane->getParentFolderTrack() : nullptr;
        if (folder == nullptr || ! folder->state.hasProperty ("maxAutoFx") || ! clip.state.hasProperty ("maxAfxPhrase")) return nullptr;
        const auto id = folder->state.getProperty ("maxAutoFx").toString();
        te::Track* vocal = nullptr;
        for (auto t : te::getAllTracks (e)) if (t->itemID.toString() == id) vocal = t;
        if (vocal == nullptr) { setStatus ("Auto FX: the vocal it was made from is gone"); return nullptr; }
        auto it = autoFxJobs.find (id);
        if (it == autoFxJobs.end() || it->second.track.get() != vocal)
        {
            auto job = prepareAutoFxFor (vocal, { te::TimePosition::fromSeconds ((double) folder->state.getProperty ("maxAfxStart")),
                                                  te::TimePosition::fromSeconds ((double) folder->state.getProperty ("maxAfxEnd")) });
            if (! job) return nullptr;
            it = autoFxJobs.insert_or_assign (id, *job).first;
        }
        const auto& job = it->second;
        auto& s = *job.source;
        bool live = (bool) folder->state.getProperty ("maxAfxLive", false);
        auto st = AutoFxUI::fromVar (JSON::parse (folder->state.getProperty ("maxAfxSettings").toString()), &live);
        st.keyTonic = s.key.tonic; st.keyMinor = s.key.minor;
        st.duck = ! live;
        const int phrase = (int) clip.state.getProperty ("maxAfxPhrase"), slot = (int) clip.state.getProperty ("maxAfxSlot");
        st.onlyPhrase = phrase;
        st.density = slot == 0 ? 1.0 : 0.0; st.underDensity = slot == 1 ? 1.0 : 0.0;
        st.startDensity = slot == 2 ? 1.0 : 0.0; st.fillDensity = slot == 3 ? 1.0 : 0.0;
        if (slot == 0) st.variety = 7;
        if (slot == 1) st.underVariety = 6;
        std::optional<af::Event> pick;
        for (int tryN = 0; tryN < 40 && ! pick; ++tryN)
        {
            st.seed = (uint32_t) Random::getSystemRandom().nextInt (999999) + 1;
            for (auto& x : af::generate (s.mono.data(), s.mono.size(), s.sampleRate, s.phrases, s.tempo, st, s.sectionEnd, s.sectionDensity))
                if (x.slot() == slot && x.phrase == phrase && String (x.label) != clip.getName()) { pick = x; break; }
        }
        if (! pick) { setStatus ("Auto FX: no other FX fits there"); return nullptr; }
        auto f = autoFxDir (vocal->getName()).getChildFile (File::createLegalFileName (String (pick->label)) + ".wav");
        if (! writeAutoFxFile (f, *pick, s.sampleRate)) return nullptr;
        e.getUndoManager().beginNewTransaction ("Auto FX: another FX here");
        const auto old = clip.getName();
        clip.removeFromParent();
        te::Clip* made = nullptr;
        if (auto* ft = dynamic_cast<te::FolderTrack*> (folder))
            if (auto* t = autoFxLane (*ft, (int) pick->kind)) made = placeAutoFx (*t, *pick, f, job.start, s.sampleRate);
        if (made != nullptr) project.getSelection().selectOnly (made);
        arrange.repaintClips();
        setStatus ("Auto FX: " + old + "  ->  " + String (pick->label) + " (Cmd+Z undoes it)");
        return made;
    }

    // (user 2026-11-12 23:49-23:50) the small picture a save keeps for the Startup window's card (no Quick Look, no
    // sound): every track over the whole song - the view is fitted for the picture and put back at once
    Image arrangementPicture()
    {
        if (! isShowing() || arrange.getWidth() < 400) return {};
        auto& v = arrange.view;
        const auto oldStart = v.startSec, oldPx = v.pxPerSec;
        const auto oldScroll = v.scrollY;
        const auto oldH = v.defaultTrackH;
        const auto oldHeights = v.heights;
        auto len = jmax (4.0, project.getEdit().getLength().inSeconds());
        auto laneW = jmax (400, arrange.getWidth() - 300);
        v.startSec = 0.0;
        v.pxPerSec = (laneW - 10) / len;
        v.scrollY = 0;
        int n = 0;
        for (auto t : te::getAllTracks (project.getEdit()))
            if (! t->isMasterTrack() && ! t->isTempoTrack() && ! t->isMarkerTrack() && ! t->isChordTrack() && ! t->isArrangerTrack()) ++n;
        v.heights.clear();
        v.defaultTrackH = jlimit (28, 90, (arrange.getHeight() - 60) / jmax (1, n));
        v.changed();
        arrange.resized();
        auto area = arrange.getLocalBounds();
        area.setBottom (jlimit (area.getY() + 60, area.getBottom(), arrange.tracksBottom() + 2));
        area.setRight (jlimit (area.getX() + 300, area.getRight(), arrange.lanesLeft() + (int) std::ceil (v.secToX (len)) + 12));
        auto img = arrange.createComponentSnapshot (area, true, 1.0f);   // small: the card is about 250 points wide
        v.startSec = oldStart; v.pxPerSec = oldPx; v.scrollY = oldScroll; v.defaultTrackH = oldH; v.heights = oldHeights;
        v.changed();
        arrange.resized();
        return img;
    }

    // Settings (SettingsCore.h / SettingsCatalogue.h): what they need from the app, and the live reactions
    void connectSettings()
    {
        auto& c = Prefs::ctx();
        c.edit = [this] { return &project.getEdit(); };
        c.status = [this] (const String& t) { setStatus (t); };
        // the track header's buttons are set in the Settings window like everything else (one kind of window)
        c.trackHeaderPanel = [this]
        {
            auto* sw = new PrefsUI::SettingsWindow();
            showToolWindow ("Settings", sw, this, true, commands.getKeyMappings());
            MessageManager::callAsync ([sp = Component::SafePointer<PrefsUI::SettingsWindow> (sw)] { if (sp != nullptr) sp->showGroup ("Appearance", "Track Header"); });
        };
        c.backupsFolder = [this] { return project.backupDirForProject(); };
        c.clearCache = [this]
        {
            project.engine.getAudioFileManager().getAudioThumbnailCache().clear();
            int n = 0;
            for (auto& f : project.engine.getTemporaryFileManager().getThumbnailsFolder().findChildFiles (File::findFiles, true))
                if (f.deleteFile()) ++n;
            arrange.repaintClips();
            setStatus ("Waveform cache cleared (" + String (n) + " files); waveforms are drawn again as needed");
        };
        c.problems = [] (const String& page) -> String
        {
            // blocked plugins (they crashed while being scanned): a red count on the Plugins page
            if (page == "Plugins") if (const int n = BridgeSupport::blacklist().size(); n > 0) return String (n) + " !";
            return {};
        };
        c.testTone = [this] { playTestTone(); };
        c.resetLayout = [this]
        {
            for (auto k : { "sideW", "masterW", "browserH", "browserW", "pianoH", "araH" }) Settings::get().removeValue (k);
            sideW = 104; masterW = 250; browserH = 270; browserW = 340; pianoH = 360; araH = 380;
            resized();
            setStatus ("Panel sizes are back to the start");
        };
        c.diagnostics = [this]
        {
            auto& dm = project.engine.getDeviceManager().deviceManager;
            String t;
            t << "Max Studio diagnostics " << Time::getCurrentTime().toString (true, true) << "\n"
              << "OS: " << SystemStats::getOperatingSystemName() << ", CPU: " << SystemStats::getCpuModel() << " (" << SystemStats::getNumCpus() << " cores), RAM "
              << SystemStats::getMemorySizeInMegabytes() << " MB\n";
            if (auto* d = dm.getCurrentAudioDevice())
                t << "Audio: " << d->getTypeName() << " / " << d->getName() << ", " << d->getCurrentSampleRate() << " Hz, buffer " << d->getCurrentBufferSizeSamples()
                  << ", latency in " << d->getInputLatencyInSamples() << " out " << d->getOutputLatencyInSamples() << " samples\n";
            else t << "Audio: no device\n";
            t << "Plugins known: " << project.engine.getPluginManager().knownPluginList.getNumTypes() << "\n"
              << "Tracks: " << te::getAudioTracks (project.getEdit()).size() << "\n\nSettings (changed from default):\n";
            for (auto& d : Prefs::S().all())
                if (! Prefs::S().isDefault (d.key) && d.type != Prefs::Type::folder && d.type != Prefs::Type::text)
                    t << "  " << d.key << " = " << Prefs::S().get (d.key).toString() << "\n";
            return t;
        };
        c.repaintClips = [this] { arrange.repaintClips(); };
        HeaderConfig::freezeHook() = [this] (te::AudioTrack&) { toggleFreeze(); };    // the header's freeze button (the track is selected first)
        // Plugin Lab: a measuring request left on the drive is run by a background helper (never in a test run)
        if (! Settings::isTestRun())
        {
            labWatch.status = [this] (const String& m) { setStatus (m); };
            labWatch.startTimer (5000);
        }
        c.recolour = [this]
        {
            auto n = TrackHelpers::recolourByType (project.getEdit());
            arrange.repaint(); arrange.repaintClips();
            setStatus (n > 0 ? String (n) + " tracks re-coloured by type (Cmd+Z puts the old colours back)" : String ("Every track already has its type's colour"));
        };
        c.page = [this] (const String& page) -> std::unique_ptr<Component>
        {
            if (page == "audio")
                return std::make_unique<AudioDevicePanel> (project.engine.getDeviceManager().deviceManager);   // (2026-11-14, approved mockup)
            if (page == "plugins")
                return std::make_unique<PluginListComponent> (project.engine.getPluginManager().pluginFormatManager, project.engine.getPluginManager().knownPluginList,
                                                              project.engine.getTemporaryFileManager().getTempFile ("PluginScanDeadMansPedal"),
                                                              std::addressof (project.engine.getPropertyStorage().getPropertiesFile()));
            if (page == "theme") return std::make_unique<SettingsPanel::Appearance> (project);
            if (page == "controllers") return std::make_unique<ControllersPanel> (project);
            if (page == "shortcuts") return std::make_unique<KeyMappingEditorComponent> (*commands.getKeyMappings(), true);
            if (page == "palette") return std::make_unique<PrefsUI::PaletteEditor>();
            if (page == "midiInputs") return std::make_unique<PrefsUI::MidiInputsPanel> (project.engine);
            if (page == "latency") return std::make_unique<PrefsUI::LatencyPanel> (project.engine);
            if (page == "preview") return std::make_unique<PrefsUI::ThemePreview>();
            return {};
        };
        auto& st = Prefs::S();
        auto applyView = [this]
        {
            arrange.view.autoScroll = Prefs::flag ("view.follow");
            arrange.view.defaultTrackH = (int) Prefs::number ("track.height");
            arrange.view.changed();
        };
        auto applyGrid = [this]
        {
            arrange.view.snap = Prefs::flag ("edit.snap");
            arrange.view.gridBeats = Prefs::gridBeatsFor (Prefs::choice ("edit.grid"));
            arrange.view.changed();
        };
        applyView(); applyGrid();
        for (auto k : { "view.follow", "track.height" }) st.listen (k, applyView);
        for (auto k : { "edit.snap", "edit.grid" }) st.listen (k, applyGrid);
        auto applyTips = [this]
        {
            if (Prefs::flag ("tooltips.show")) tooltips = std::make_unique<MaxTooltipWindow> ((int) Prefs::number ("tooltips.delay"));
            else tooltips = nullptr;
            commands.commandStatusChanged();
        };
        applyTips();
        for (auto k : { "tooltips.show", "tooltips.delay" }) st.listen (k, applyTips);
        st.listen ("masterVisible", [this] { masterVisible = Prefs::flag ("masterVisible"); resized(); commands.commandStatusChanged(); });
        st.listen ("tempoAtBottom", [this] { arrange.resized(); });
        st.listen ("flexView", [this] { arrange.syncFlexButton(); arrange.repaintClips(); });
        st.listen ("view.scrollInPlay", [this] { if (arrange.view.scrollInPlay != Prefs::flag ("view.scrollInPlay")) arrange.setScrollInPlay (Prefs::flag ("view.scrollInPlay")); commands.commandStatusChanged(); });
        st.listen ("rec.bits", [this] { applyRecordingBits(); });
        applyRecordingBits();
        st.listen ("plugins.prefer", [this] { BrowserIndex::Index::get().rebuild(); });
        for (auto k : { "prGhost", "prScaleLock" }) st.listen (k, [this] { piano.syncOptions(); });
        for (auto k : { "browserAuto", "browserLoop" }) st.listen (k, [this] { browser.syncOptions(); });
        st.listen ("kk.on", [this] { if (kk != nullptr) kk->reconnect(); });
        st.listen ("fp.on", [this] { if (faderPort != nullptr) faderPort->reconnect(); });
        for (auto k : { "smartTool", "rippleMode", "lcdPosMode" }) st.listen (k, [this] { commands.commandStatusChanged(); top.repaint(); arrange.repaintClips(); });
        st.applyAll();
    }

    ~MainComponent() override
    {
        PluginFrame::automateParam = nullptr; PluginFrame::lastTouchedParam = nullptr;
        ClipMenuExtras::add = nullptr;
        GlobalDrop::dropped = nullptr;
        if (autoFxPlayerOn) project.engine.getDeviceManager().deviceManager.removeAudioCallback (&autoFxPlayer);
        if (testToneOn) project.engine.getDeviceManager().deviceManager.removeAudioCallback (&testTone);
        QuickFXPalette::newInstrumentTrack = nullptr;
        MediaBrowser::makeInstrumentTrack = nullptr;
        TrackHeader::trackAction = nullptr;
        TrackHeader::shortcutOf = nullptr;
        BrowserIndex::Index::get().onChanged = nullptr;
        RenderView::Window::kept().reset();               // (a finished render window still open)
       #if MAXSTUDIO_GPU
        if (gpu != nullptr) gpu->detach();
       #endif
        commands.setFirstCommandTarget (nullptr);
        BridgeSupport::SparePool::get().shutdown();
        ClipView::itemMenu = nullptr;
        MasterDash::get().isPlaying = nullptr;
        ThemeManager::get().removeChangeListener (this);
        project.removeChangeListener (this);
        project.selectionChanged.removeChangeListener (this);
    }

    ApplicationCommandManager commands;

    const char* drawingPrev = nullptr;
    void paintOverChildren (Graphics&) override { PerfLog::current().store (drawingPrev); }

    //==============================================================================
    void paint (Graphics& g) override
    {
        if (static bool first = true; first) { first = false; if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_STARTUP", {}).isNotEmpty()) std::cout << "FIRSTPAINT " << Time::currentTimeMillis() << std::endl; }
        // (291) a stop of the screen while the main window is drawn is named so in perf.log (set here, cleared
        // in paintOverChildren, after every child was drawn)
        drawingPrev = PerfLog::current().exchange ("drawing the main window");
        g.fillAll (P().bg0);
        auto sb = getLocalBounds().removeFromBottom (statusH);
        g.setColour (ThemeManager::get().isLogicTheme() ? Colour (0xff3a3a3a) : P().bg1);
        g.fillRect (sb);
        g.setColour (P().line); g.fillRect (sb.withHeight (1));
        g.setColour (P().text3);
        g.setFont (FontOptions (UI::fs (11.0f)));
        auto& dm = project.engine.getDeviceManager().deviceManager;
        String left;
        if (auto* d = dm.getCurrentAudioDevice())
            left << String (d->getCurrentSampleRate() / 1000.0, 1) << String (juce::CharPointer_UTF8 (" kHz \xc2\xb7 buffer ")) << d->getCurrentBufferSizeSamples()
                 << String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) << String (1000.0 * d->getCurrentBufferSizeSamples() / jmax (1.0, d->getCurrentSampleRate()), 1) << " ms";
        else left << "No audio device";
        left << "     Plugins " << project.engine.getPluginManager().knownPluginList.getNumTypes();
        // (review DS1) no output device: said in red, it is not a detail
        if (dm.getCurrentAudioDevice() == nullptr) g.setColour (UI::vivid (P().red));
        g.drawText (left, sb.reduced (14, 0), Justification::centredLeft);
        g.setColour (P().text3);
        const String device = dm.getCurrentAudioDevice() ? String (juce::CharPointer_UTF8 ("CoreAudio \xc2\xb7 ")) + dm.getCurrentAudioDevice()->getName() : String();
        auto rr = sb.reduced (14, 0);
        g.drawText (device, rr, Justification::centredRight);
        rr.removeFromRight (GlyphArrangement::getStringWidthInt (g.getCurrentFont(), device) + 24);
        if (statusMessage.isNotEmpty())
        {
            g.setColour (statusIsError ? UI::vivid (P().red) : P().text3);
            if (statusIsError) g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (statusMessage, rr, Justification::centredRight, true);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (aiPanel != nullptr) layoutMaxAI();
        jobsOverlay.setBounds (r);
        jobsOverlay.topInset = topH + (toolbarVisible ? 34 : 0) + 14;
        top.setBounds (r.removeFromTop (topH));
        if (toolbarVisible) toolbar->setBounds (r.removeFromTop (34));
        r.removeFromBottom (statusH);
        // the mixer covers everything except the master column (the master stays the main window's one)
        auto mixArea = r.withTrimmedRight (masterVisible ? masterW + 5 : 0);
        if (mixerOwnWindow == nullptr) mixer.setBounds (mixerVisible ? mixArea : mixArea.translated (0, mixArea.getHeight()));   // (309) else it lives in its own window
        shownInspectorHasTracks = hasTracksForInspector();
        // (291) what the open mixer covers is hidden: still shown, its meters, playhead and timers repainted the
        // mixer above them every frame while playing (measured: 2179 strip paints a second, 129 ms/s of paint() with
        // 16 tracks, against 141 with the mixer's area left alone)
        const bool covered = mixerCovers();
        arrange.setVisible (! rackVisible && ! covered);
        rack.setVisible (rackVisible && ! covered);
        const bool showInspector = inspectorVisible && shownInspectorHasTracks && ! covered;   // no tracks: nothing to inspect, no "Master" strip
        // the Smart Inspector (SmartInspector.h, 2026-11-08) has the column; "inspector.smart" off: the old region
        // inspector over the channel strip
        const bool smartInsp = true;           // (2026-11-09: the old region inspector is not shown any more)
        smartInspector.setVisible (showInspector && smartInsp);
        sideStrip.setVisible (showInspector);
        if (sideFolder != nullptr) sideFolder->setVisible (false);     // (shown below when the column is there)
        sideSplit.setVisible (showInspector);
        regionInspector.setVisible (showInspector && ! smartInsp);
        if (showInspector && smartInsp)
        {
            // (user, 21:58: "the mixer panel underneath") the Smart Inspector on top, as tall as what it shows (at most
            // 60 % of the column), the selected track's channel strip under it
            auto col = r.removeFromLeft (jmax (sideW, 236));
            // (2026-11-10 20:29: the strip has its plug-in and send slots again: ~410 px of controls + ~230 px of slots
            // stay the strip's; the inspector scrolls when it shows more)
            smartInspector.setBounds (col.removeFromTop (smartInspector.heightAtRowEnd (jlimit (160, jmax (160, col.getHeight() - 640), smartInspector.idealHeight()))));
            sideStrip.setBounds (col);
            if (sideFolder != nullptr) { sideFolder->setBounds (col.reduced (3, 2)); sideFolder->setVisible (true); sideStrip.setVisible (false); }
            sideSplit.setBounds (r.removeFromLeft (5));
        }
        else if (showInspector)
        {
            // the region inspector widens the column while it is open (closed = narrow strip)
            auto colW = regionInspector.isOpen() ? jmax (sideW, (int) RegionInspector::minWidth) : sideW;
            auto col = r.removeFromLeft (colW);
            regionInspector.setBounds (col.removeFromTop (jmin (regionInspector.idealHeight(), col.getHeight() / 2)));
            sideStrip.setBounds (col);
            if (sideFolder != nullptr) { sideFolder->setBounds (col.reduced (3, 2)); sideFolder->setVisible (true); sideStrip.setVisible (false); }
            sideSplit.setBounds (r.removeFromLeft (5));
        }
        masterStrip.setVisible (masterVisible);
        masterSplit.setVisible (masterVisible);
        if (masterVisible)
        {
            masterStrip.setBounds (r.removeFromRight (masterW));
            masterSplit.setBounds (r.removeFromRight (5));
        }
        auto centre = r;
        browserSplit.setVisible (browserVisible && browser.isBottom());
        browserSideSplit.setVisible (browserVisible && ! browser.isBottom());
        if (browserVisible)
        {
            if (browser.isBottom())
            {
                browser.setBounds (centre.removeFromBottom (jmin (browserH, centre.getHeight() - 160)));
                browserSplit.setBounds (centre.removeFromBottom (5));
            }
            else
            {
                // docked on the right of the arrange, full height
                browser.setBounds (centre.removeFromRight (jlimit (240, jmax (240, centre.getWidth() - 300), browserW)));
                browserSideSplit.setBounds (centre.removeFromRight (5));
            }
        }
        if (smartVisible)   smart.setBounds (centre.removeFromBottom (150));
        pianoSplit.setVisible (pianoVisible);
        araSplit.setVisible (araVisible);
        araPanel.setVisible (araVisible);
        if (araVisible) { araPanel.setBounds (centre.removeFromBottom (jmin (araH, centre.getHeight() - 160))); araSplit.setBounds (centre.removeFromBottom (5)); }
        if (pianoVisible)   { piano.setBounds (centre.removeFromBottom (jmin (pianoH, centre.getHeight() - 160))); pianoSplit.setBounds (centre.removeFromBottom (5)); }
        if (audioEdVisible) { audioEd.setBounds (centre.removeFromBottom (jmin (jmax (260, pianoH), centre.getHeight() - 160))); pianoSplit.setVisible (true); pianoSplit.setBounds (centre.removeFromBottom (5)); }
        arrange.setBounds (centre);
        rack.setBounds (centre);
    }

    //==============================================================================
    // Panels open at once, as in Logic (Settings > Appearance: "Slide panels in" for the old slide)
    static bool slidePanels() { return Settings::get().getBoolValue ("ui.slidePanels", false); }
    static void slideIn (Component& c, Rectangle<int> target, Rectangle<int> from)
    {
        if (! slidePanels()) { c.setBounds (target); return; }
        c.setBounds (from);
        Desktop::getInstance().getAnimator().animateComponent (&c, target, 1.0f, 110, false, 0.0, 1.0);
    }

    // the mixer is open and in place (not sliding): what it covers (the arrange or the rack, the inspector column) is hidden
    bool mixerSliding = false;
    bool mixerCovers() const { return mixerVisible && ! mixerSliding; }

    void toggleMixer()
    {
        if (mixerOwnWindow != nullptr) { mixerOwnWindow->toFront (true); return; }      // (309) in its own window: to the front
        mixerVisible = ! mixerVisible;
        auto area = getLocalBounds().withTrimmedTop (topH).withTrimmedBottom (statusH).withTrimmedRight (masterVisible ? masterW + 5 : 0);
        if (toolbarVisible) area.removeFromTop (34);
        if (! slidePanels())
        {
            mixerSliding = false;
            mixer.setBounds (area);
            mixer.setVisible (mixerVisible);
            if (mixerVisible) mixer.toFront (false);
            resized();                              // (shows / hides what the mixer covers)
            if (! mixerVisible) grabKeyboardFocus();
            return;
        }
        mixerSliding = true;
        resized();                                  // (what it covers is seen while it slides)
        if (mixerVisible) { mixer.setBounds (area.translated (0, area.getHeight())); mixer.setVisible (true); mixer.toFront (false); }
        // slide a picture of the mixer (not dozens of live strips): smooth even with many plugins
        mixer.setBufferedToImage (true);
        Desktop::getInstance().getAnimator().animateComponent (&mixer, mixerVisible ? area : area.translated (0, area.getHeight()),
                                                               1.0f, 120, false, 0.0, 1.0);
        Timer::callAfterDelay (140, [sp = SafePointer<MixerView> (&mixer), self = SafePointer<MainComponent> (this), vis = mixerVisible]
        {
            if (sp == nullptr) return;
            sp->setBufferedToImage (false);
            if (! vis) sp->setVisible (false);
            if (self != nullptr && self->mixerVisible == vis) { self->mixerSliding = false; self->resized(); }
        });
    }

    void toggleBrowser()
    {
        browserVisible = ! browserVisible;
        browser.setVisible (browserVisible);
        resized();
        if (browserVisible)
        {
            auto target = browser.getBounds();
            slideIn (browser, target, browser.isBottom() ? target.translated (0, target.getHeight()) : target.translated (target.getWidth(), 0));
        }
    }

    void togglePiano()
    {
        pianoVisible = ! pianoVisible;
        piano.setVisible (pianoVisible);
        resized();
        if (pianoVisible)
        {
            auto target = piano.getBounds();
            slideIn (piano, target, target.translated (0, target.getHeight()));
            piano.grabKeyboardFocus();
        }
        else grabKeyboardFocus();
    }

    void openAudioEditor (te::WaveAudioClip* c)
    {
        if (rackVisible) toggleRack();
        if (pianoVisible) { pianoVisible = false; piano.setVisible (false); }
        audioEd.setClip (c);
        if (! audioEdVisible)
        {
            audioEdVisible = true;
            audioEd.setVisible (true);
            resized();
            auto target = audioEd.getBounds();
            slideIn (audioEd, target, target.translated (0, target.getHeight()));
        }
        audioEd.grabKeyboardFocus();
    }

    void closeAudioEditor()
    {
        audioEdVisible = false;
        audioEd.setVisible (false);
        audioEd.setClip (nullptr);
        resized();
        grabKeyboardFocus();
    }

    void openPianoRoll (te::MidiClip* c)
    {
        if (audioEdVisible) closeAudioEditor();
        if (rackVisible) toggleRack();
        piano.setClip (c);
        if (! pianoVisible) togglePiano();
        else piano.grabKeyboardFocus();
    }

    // F7: selected MIDI clip, else first non-pattern MIDI clip on the selected track
    void showPianoForSelection()
    {
        if (pianoVisible) { togglePiano(); return; }
        for (auto c : project.getSelection().getItemsOfType<te::MidiClip>())
            if (c->getTrack() != nullptr) { openPianoRoll (c); return; }      // (a clip taken off its track can still be selected)
        if (auto t = project.selectedAudioTrack())
            for (auto c : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    if (! mc->state.hasProperty (IDs::patternId)) { openPianoRoll (mc); return; }
        if (auto t = project.selectedAudioTrack())
        {
            // nothing to edit yet: create a 1-bar clip at the playhead (step-style "just start drawing")
            auto& e = project.getEdit();
            auto pos = e.getTransport().getPosition();
            auto b = std::floor (e.tempoSequence.toBeats (pos).inBeats() / 4.0) * 4.0;
            auto start = e.tempoSequence.toTime (BeatPosition::fromBeats (b));
            auto end = e.tempoSequence.toTime (BeatPosition::fromBeats (b + 4.0));
            if (auto mc = t->insertMIDIClip (te::TimeRange (start, end), nullptr)) { mc->setName (t->getName()); openPianoRoll (mc.get()); return; }
        }
        piano.setClip (nullptr);
        togglePiano();
    }

    void openFirstMidiClip()
    {
        for (auto t : te::getAudioTracks (project.getEdit()))
            for (auto c : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    if (! mc->state.hasProperty (IDs::patternId)) { project.selectTrack (t); openPianoRoll (mc); return; }
    }

    void toggleRack()
    {
        rackVisible = ! rackVisible;
        rack.setVisible (rackVisible && ! mixerCovers());
        arrange.setVisible (! rackVisible && ! mixerCovers());
        if (rackVisible) rack.refresh();
    }

    //==============================================================================
    // Ctrl+F / the Quick FX button: show the floating Quick FX window, or hide it when it is already in front
    void showQuickFx()
    {
        if (quickFxWindow == nullptr)
        {
            quickFxWindow = std::make_unique<QuickFxWindow> (project, [this] { return project.masterSelected ? (te::Track*) nullptr : project.selectedTrack.get(); });
            if (Settings::get().getIntValue ("quickFxWinX", -1) < 0)
            {
                auto tb = top.getScreenBounds();
                quickFxWindow->setTopLeftPosition (tb.getRight() - quickFxWindow->getWidth() - 20, tb.getBottom() + 8);
            }
        }
        if (quickFxWindow->isVisible() && quickFxWindow->isActiveWindow()) { quickFxWindow->hide(); return; }
        quickFxWindow->showAndFocus();
    }
    std::unique_ptr<QuickFxWindow> quickFxWindow;

    // Quick Actions with a second page, Quick Instrument (Ctrl+Left / Ctrl+Right or the tabs switch pages)
    struct QuickBox : public Component, private KeyListener
    {
        QuickBox (std::unique_ptr<Component> actions, std::unique_ptr<Component> instruments)
        {
            pages.add (actions.release()); pages.add (instruments.release());
            for (auto* p : pages) addChildComponent (p);
            for (int i = 0; i < 2; ++i)
            {
                auto* b = tabs.add (new UI::FlatButton (i == 0 ? "Actions" : "Instruments"));
                b->setClickingTogglesState (false);
                b->onClick = [this, i] { show (i); };
                addAndMakeVisible (b);
            }
            int w = 0, h = 0;
            for (auto* p : pages) { w = jmax (w, p->getWidth()); h = jmax (h, p->getHeight()); }
            setSize (w, h + 34);
            hook (*this);
            show (Settings::get().getIntValue ("quickBoxPage", 0));
        }
        ~QuickBox() override { for (auto& e : hooked) if (auto* c = e.getComponent()) c->removeKeyListener (this); }

        void show (int i)
        {
            page = jlimit (0, 1, i);
            Settings::get().setValue ("quickBoxPage", page);
            for (int k = 0; k < 2; ++k) { pages[k]->setVisible (k == page); tabs[k]->setToggleState (k == page, dontSendNotification); }
            MessageManager::callAsync ([sp = SafePointer<QuickBox> (this)]
            {
                if (sp == nullptr) return;
                std::function<TextEditor* (Component&)> find = [&] (Component& c) -> TextEditor* { if (auto* t = dynamic_cast<TextEditor*> (&c)) return t; for (auto* ch : c.getChildren()) if (auto* f = find (*ch)) return f; return nullptr; };
                if (auto* t = find (*sp->pages[sp->page])) t->grabKeyboardFocus();
            });
        }
        void resized() override
        {
            auto r = getLocalBounds();
            auto bar = r.removeFromTop (34).reduced (8, 5);
            for (auto* b : tabs) { b->setBounds (bar.removeFromLeft (110)); bar.removeFromLeft (6); }
            for (auto* p : pages) p->setBounds (r);
        }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x8c\x83\xe2\x86\x90 / \xe2\x8c\x83\xe2\x86\x92 switch")), getLocalBounds().removeFromTop (34).reduced (10, 0), Justification::centredRight);
        }
    private:
        OwnedArray<Component> pages;
        OwnedArray<UI::FlatButton> tabs;
        Array<Component::SafePointer<Component>> hooked;
        int page = 0;
        void hook (Component& c)
        {
            if (dynamic_cast<TextEditor*> (&c) != nullptr) { c.addKeyListener (this); hooked.add (&c); }
            for (auto* ch : c.getChildren()) hook (*ch);
        }
        bool keyPressed (const KeyPress& k, Component*) override
        {
            if (k.getModifiers().isCtrlDown() && (k.getKeyCode() == KeyPress::leftKey || k.getKeyCode() == KeyPress::rightKey))
            { show (page == 0 ? 1 : 0); return true; }
            return false;
        }
    };

    void showQuickActions()
    {
        auto actions = std::make_unique<QuickActionsPalette> (commands, [this] { commands.registerAllCommandsForTarget (this); });
        auto* target = project.masterSelected ? nullptr : project.selectedTrack.get();
        auto inst = std::make_unique<QuickFXPalette> (project, QuickFXPalette::Mode::slot, target, 0);   // slot 0 = instruments
        auto* instRaw = inst.get();
        auto box = std::make_unique<QuickBox> (std::move (actions), std::move (inst));
        auto& cb = CallOutBox::launchAsynchronously (std::move (box), top.getScreenBounds().removeFromRight (300).removeFromBottom (10), nullptr);
        instRaw->onClose = [&cb] { cb.dismiss(); };
    }

    // Settings > Recording > Bit depth: every audio input records at it (when its file format has that depth)
    void applyRecordingBits()
    {
        const int bits[] = { 16, 24, 32 };
        const int want = bits[jlimit (0, 2, Prefs::choice ("rec.bits"))];
        auto& dm = project.engine.getDeviceManager();
        for (int i = 0; i < dm.getNumWaveInDevices(); ++i)
            if (auto* w = dm.getWaveInDevice (i))
                if (w->getAvailableBitDepths().contains (want)) w->setBitDepth (want);
    }

    // Settings > Audio > Test tone: one second of 1 kHz at -18 dBFS (10 ms fades) on every output channel
    struct TestTone : public AudioIODeviceCallback
    {
        std::atomic<int> left { 0 };
        double sr = 44100.0, phase = 0.0;
        int total = 0;
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&) override
        {
            for (int i = 0; i < n; ++i)
            {
                float v = 0.0f;
                if (const int k = left.load(); k > 0)
                {
                    const int done = total - k, fade = (int) (0.01 * sr);
                    const float g = jmin (1.0f, (float) jmin (done, k) / (float) jmax (1, fade));
                    v = 0.125893f * g * (float) std::sin (phase);       // -18 dBFS peak
                    phase += MathConstants<double>::twoPi * 1000.0 / sr;
                    left.store (k - 1);
                }
                for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) out[c][i] = v;
            }
        }
        void audioDeviceAboutToStart (AudioIODevice* d) override { sr = d->getCurrentSampleRate(); }
        void audioDeviceStopped() override {}
    };
    TestTone testTone;
    bool testToneOn = false;
    void playTestTone()
    {
        auto& dm = project.engine.getDeviceManager().deviceManager;
        auto* dev = dm.getCurrentAudioDevice();
        if (dev == nullptr) { setStatus ("No audio device: pick one in Settings > Audio & Performance"); return; }
        testTone.sr = dev->getCurrentSampleRate();
        testTone.total = (int) testTone.sr;
        testTone.phase = 0.0;
        testTone.left = testTone.total;
        if (! testToneOn) { dm.addAudioCallback (&testTone); testToneOn = true; }
        setStatus ("Test tone on " + dev->getName());
        Timer::callAfterDelay (1300, [sp = Component::SafePointer<MainComponent> (this)]
        {
            if (sp == nullptr || ! sp->testToneOn) return;
            sp->project.engine.getDeviceManager().deviceManager.removeAudioCallback (&sp->testTone);
            sp->testToneOn = false;
        });
    }

    // the Startup window's drop place: a song or stems -> each file on its own track from bar 1; the project's tempo and
    // key are read from the longest file first, so the files do not have to follow a wrong tempo
    std::function<void()> showStartup;          // (set by the app) File > Startup Window...
    void startFromFiles (const StringArray& files)
    {
        auto& e = project.getEdit();
        File longest; double len = 0;
        for (auto& f : files) { const auto l = te::AudioFile (project.engine, File (f)).getLength(); if (l > len) { len = l; longest = File (f); } }
        if (longest.existsAsFile())
        {
            const auto info = Warp::analyse (project.engine, longest);
            if (info.bpm >= 50 && info.bpm <= 220) if (auto* t = e.tempoSequence.getTempo (0)) TempoEdit::setBpm (e, *t, info.bpm);
            if (info.root >= 0 && info.keyConfidence > 0.5f) e.state.setProperty ("maxKey", String (Warp::names[info.root]) + (info.minor ? "m" : ""), nullptr);
        }
        e.getUndoManager().beginNewTransaction ("Song from files");
        // the empty first track of a new project is used for the first file
        te::AudioTrack* first = nullptr;
        for (auto t : te::getAudioTracks (e)) if (t->getClips().isEmpty() && first == nullptr) first = t;
        int n = 0;
        for (auto& path : files)
        {
            File f (path);
            auto t = (n == 0 && first != nullptr) ? first : e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr).get();
            if (t == nullptr) continue;
            t->setName (f.getFileNameWithoutExtension());
            if (n > 0 || first == nullptr) TrackHelpers::addDefaultEq (e, t);
            t->setColour (TrackPalette::forNewTrack (t->getName(), n));
            const auto l = te::AudioFile (project.engine, f).getLength();
            if (auto c = t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { te::TimePosition(), te::TimeDuration::fromSeconds (l) }, {} }, false))
                c->setAutoTempo (false);
            ++n;
        }
        arrange.repaint();
        setStatus (String (n) + " file" + (n == 1 ? "" : "s") + " on their own tracks, tempo " + String (e.tempoSequence.getBpmAt (te::TimePosition()), 1) + " BPM"
                   + (e.state.hasProperty ("maxKey") ? ", key " + e.state.getProperty ("maxKey").toString() : String()));
    }

    // a MIDI clip's chords (notes played together) onto the chord track, in place of the chords that were there
    void midiToChordTrack (te::MidiClip& mc)
    {
        auto& e = project.getEdit();
        std::vector<std::pair<double, int>> ns;
        for (auto n : mc.getSequence().getNotes()) ns.push_back ({ n->getStartBeat().inBeats(), n->getNoteNumber() });
        auto chords = BrowserIndex::chordsOfNotes (ns);
        if (chords.empty()) { setStatus ("No chords in " + mc.getName() + " (three or more notes played together make one)"); return; }
        const double off = mc.getStartBeat().inBeats() - mc.getOffsetInBeats().inBeats(), endBeat = mc.getEndBeat().inBeats();
        e.getUndoManager().beginNewTransaction ("Chords from " + mc.getName());
        // the chords already in this range go
        if (auto list = Chords::list (e, false); list.isValid())
            for (int i = list.getNumChildren(); --i >= 0;)
            {
                const double b = list.getChild (i).getProperty (Chords::beatID);
                if (b >= mc.getStartBeat().inBeats() - 1.0e-6 && b < endBeat) list.removeChild (i, &e.getUndoManager());
            }
        int added = 0;
        for (size_t i = 0; i < chords.size(); ++i)
        {
            const double b = jmax (mc.getStartBeat().inBeats(), chords[i].first + off);
            const double next = i + 1 < chords.size() ? chords[i + 1].first + off : endBeat;
            if (b >= endBeat) break;
            Chords::add (e, b, jmax (0.25, jmin (next, endBeat) - b), chords[i].second);
            ++added;
        }
        if (! (arrange.showChords && GlobalLanes::isOpen())) arrange.setShowChords (true);
        setStatus (String (added) + " chord" + (added == 1 ? "" : "s") + " from " + mc.getName() + " on the chord track");
    }

    // Quantize (the Komplete Kontrol button): the selected MIDI clips' notes and audio clips' hits go to the grid
    void quantizeSelection()
    {
        auto& e = project.getEdit();
        auto& um = e.getUndoManager();
        const double gb = arrange.view.gridBeats;
        int notes = 0, hits = 0;
        um.beginNewTransaction ("Quantize");
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
        {
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            {
                const double off = mc->getStartBeat().inBeats() - mc->getOffsetInBeats().inBeats();
                for (auto* n : mc->getSequence().getNotes())
                {
                    const double start = std::round ((n->getStartBeat().inBeats() + off) / gb) * gb - off;
                    if (std::abs (start - n->getStartBeat().inBeats()) > 1.0e-6) { n->setStartAndLength (te::BeatPosition::fromBeats (jmax (0.0, start)), n->getLengthBeats(), &um); ++notes; }
                }
            }
            else if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) hits += Tools::quantizeAudio (*w, gb, 1.0f);
        }
        setStatus ("Quantize: " + String (notes) + " notes, " + String (hits) + " audio hits to the grid");
        arrange.repaintClips();
    }

    void showSlotSearch (te::Track* t, int slot, Component* origin)
    {
        // slot 0 is the instrument slot: a folder bus has none (user, 22:37: "why can't I put Max Glow on the AUTO FX
        // bus?" - its "+ insert" opened the instrument search), so there and for "+ Add FX" it is the next free slot
        if (slot <= 0 && (t == nullptr || t->isFolderTrack())) slot = TrackHelpers::nextSlot (project.getEdit(), t);
        auto pal = std::make_unique<QuickFXPalette> (project, QuickFXPalette::Mode::slot, t, slot);
        auto* raw = pal.get();
        auto pos = origin->getScreenBounds();
        auto& box = CallOutBox::launchAsynchronously (std::move (pal), pos.withWidth (40).withY (getMouseXYRelative().y + getScreenY() - 10).withHeight (20), nullptr);
        raw->onClose = [&box] { box.dismiss(); };
    }

    // Clip FX: the plugin search, but the pick goes onto the clip's own plugin list
    void showClipFxSearch (te::Clip& c)
    {
        auto ac = dynamic_cast<te::AudioClipBase*> (&c);
        if (ac == nullptr || ac->getPluginList() == nullptr) return;
        te::Clip::Ptr keep (&c);
        auto pal = std::make_unique<QuickFXPalette> (project, QuickFXPalette::Mode::slot, c.getTrack(), 1);
        pal->onChoose = [this, keep] (const PluginChoice& choice)
        {
            auto a = dynamic_cast<te::AudioClipBase*> (keep.get());
            if (a == nullptr) return;
            auto& edit = project.getEdit();
            edit.getUndoManager().beginNewTransaction ("Add clip FX");
            if (auto p = choice.create (edit))
            {
                a->getPluginList()->insertPlugin (p, -1, nullptr);
                p->showWindowExplicitly();
                setStatus ("Clip FX on " + keep->getName() + ": " + p->getName());
            }
            arrange.repaintClips();
        };
        auto* raw = pal.get();
        auto& box = CallOutBox::launchAsynchronously (std::move (pal), Rectangle<int> (getMouseXYRelative().x + getScreenX() - 20, getMouseXYRelative().y + getScreenY() - 10, 40, 20), nullptr);
        raw->onClose = [&box] { box.dismiss(); };
    }

    // Sample chop: the selected audio clip is cut at its transients, each slice becomes
    // its own Step Rack channel (sampler playing only that slice), ready for the steps
    //==============================================================================
    // Glue (Cmd+J): the selected clips that sit on one track become a single clip.
    //  audio: the span is rendered to one new file (clip gain, fades and gaps included, no track FX)
    //  MIDI : the notes of all the clips are merged into one MIDI clip
    void glueSelected()
    {
        auto& edit = project.getEdit();
        std::map<te::ClipTrack*, Array<te::Clip*>> byTrack;
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
            if (auto ct = dynamic_cast<te::ClipTrack*> (c->getTrack())) byTrack[ct].add (c);
        int glued = 0;
        String problem;
        for (auto& [ct, clips] : byTrack)
        {
            Array<te::WaveAudioClip*> audio; Array<te::MidiClip*> midi;
            for (auto c : clips)
            {
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) audio.add (w);
                else if (auto m = dynamic_cast<te::MidiClip*> (c)) midi.add (m);
            }
            if (midi.size() >= 2) { if (glueMidi (*ct, midi)) ++glued; }
            if (audio.size() >= 2) { auto r = glueAudio (*ct, audio); if (r.isEmpty()) ++glued; else problem = r; }
        }
        if (glued > 0) setStatus ("Glued into " + String (glued) + " clip" + (glued > 1 ? "s" : ""));
        else setStatus (problem.isNotEmpty() ? "Glue: " + problem : String ("Glue: select two or more clips on the same track"));
        arrange.repaintClips();
        (void) edit;
    }

    bool glueMidi (te::ClipTrack& ct, Array<te::MidiClip*> clips)
    {
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        auto start = clips.getFirst()->getPosition().getStart();
        auto end = start;
        for (auto c : clips) end = jmax (end, c->getPosition().getEnd());
        struct N { int pitch, vel; double beat, len; };
        struct CC { int type, value, meta; double beat; };
        std::vector<N> notes;
        std::vector<CC> ccs;
        std::vector<std::pair<double, MidiMessage>> sysex;
        auto at = dynamic_cast<te::AudioTrack*> (&ct);
        if (at == nullptr) return false;                       // (checked before anything is removed)
        // (2026-11-14, review W8) muted clips are silent: their notes are left out (all of them muted: the notes are kept
        // and the glued clip is muted, so nothing starts sounding)
        bool allMuted = true;
        for (auto c : clips) allMuted = allMuted && c->isMuted();
        for (auto c : clips)
        {
            if (c->isMuted() && ! allMuted) continue;
            auto from = ts.toBeats (c->getPosition().getStart()).inBeats(), to = ts.toBeats (c->getPosition().getEnd()).inBeats();
            auto content = c->getContentStartBeat().inBeats();
            // a looped clip: every pass of the loop as it plays (not only the first one)
            auto& seq = c->isLooping() ? c->getSequenceLooped() : c->getSequence();
            for (auto n : seq.getNotes())
            {
                auto b0 = content + n->getStartBeat().inBeats();
                auto b1 = jmin (to, b0 + n->getLengthBeats().inBeats());
                if (b0 < from - 1.0e-6 || b0 >= to) continue;      // hidden by the clip's edges
                notes.push_back ({ n->getNoteNumber(), n->getVelocity(), b0, b1 - b0 });
            }
            // controllers (CC, pitch bend, aftertouch...) and sysex come along too
            for (auto e : seq.getControllerEvents())
            {
                auto b = content + e->getBeatPosition().inBeats();
                if (b < from - 1.0e-6 || b >= to) continue;
                ccs.push_back ({ e->getType(), e->getControllerValue(), e->getMetadata(), b });
            }
            for (auto e : seq.getSysexEvents())
            {
                auto b = content + e->getBeatPosition().inBeats();
                if (b < from - 1.0e-6 || b >= to) continue;
                sysex.push_back ({ b, e->getMessage() });
            }
        }
        auto name = clips.getFirst()->getName();
        auto col = clips.getFirst()->getColour();
        edit.getUndoManager().beginNewTransaction ("Glue");
        for (auto c : clips) c->removeFromParent();
        auto mc = at->insertMIDIClip (name, { start, end }, nullptr);
        if (mc == nullptr) return false;
        mc->setColour (col);
        if (allMuted) mc->setMuted (true);
        auto startBeat = ts.toBeats (start).inBeats();
        for (auto& n : notes)
            mc->getSequence().addNote (n.pitch, te::BeatPosition::fromBeats (n.beat - startBeat), te::BeatDuration::fromBeats (jmax (0.01, n.len)), n.vel, 0, nullptr);
        for (auto& e : ccs)
            mc->getSequence().addControllerEvent (te::BeatPosition::fromBeats (e.beat - startBeat), e.type, e.value, e.meta, nullptr);
        for (auto& [b, m] : sysex)
            mc->getSequence().addSysExEvent (m, te::BeatPosition::fromBeats (b - startBeat), nullptr);
        project.getSelection().selectOnly (mc.get());
        return true;
    }

    // The render plays the clips without the track's fader and pan, which is where a mono file is spread over both
    // sides - so a mono clip came out on the left channel only (2026-11-08, a glued vocal). All the clips mono: the
    // result is written mono (it plays exactly as the clips did). Mono and stereo mixed: the left side of each mono
    // clip's stretch is copied to the right.
    void fixMonoGlue (const File& out, const Array<te::WaveAudioClip*>& clips, te::TimePosition start, double rate)
    {
        auto isMono = [] (te::WaveAudioClip* c) { return c->getAudioFile().getNumChannels() == 1; };
        bool anyMono = false, allMono = true;
        for (auto c : clips) { anyMono |= isMono (c); allMono &= isMono (c); }
        if (! anyMono) return;
        AudioFormatManager fm; fm.registerBasicFormats();
        AudioBuffer<float> buf; double sr = rate;
        {
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (out));
            if (r == nullptr || r->numChannels < 2) return;
            sr = r->sampleRate;
            buf.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&buf, 0, buf.getNumSamples(), 0, true, true);
        }
        AudioBuffer<float> result;
        if (allMono)
        {
            result.setSize (1, buf.getNumSamples());
            result.copyFrom (0, 0, buf, 0, 0, buf.getNumSamples());
        }
        else
        {
            result.makeCopyOf (buf);
            for (auto c : clips)
                if (isMono (c))
                {
                    const int a = jlimit (0, buf.getNumSamples(), (int) std::round ((c->getPosition().getStart() - start).inSeconds() * sr));
                    const int b = jlimit (a, buf.getNumSamples(), (int) std::round ((c->getPosition().getEnd() - start).inSeconds() * sr));
                    bool stereoOverlaps = false;
                    for (auto o : clips) if (! isMono (o) && o->getPosition().time.overlaps (c->getPosition().time)) stereoOverlaps = true;
                    if (! stereoOverlaps && b > a) result.copyFrom (1, a, buf, 0, a, b - a);
                }
        }
        auto tmp = out.getSiblingFile (out.getFileNameWithoutExtension() + ".tmp.wav");
        {
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (tmp), sr, (unsigned int) result.getNumChannels(), 32, {}, 0));
            if (w == nullptr) { tmp.deleteFile(); return; }
            w->writeFromAudioSampleBuffer (result, 0, result.getNumSamples());
        }
        if (! tmp.moveFileTo (out)) tmp.deleteFile();
    }

    String glueAudio (te::ClipTrack& ct, Array<te::WaveAudioClip*> clips)
    {
        auto& edit = project.getEdit();
        std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        auto start = clips.getFirst()->getPosition().getStart();
        auto end = start;
        for (auto c : clips) end = jmax (end, c->getPosition().getEnd());
        auto dir = project.hasFile() ? project.getFile().getParentDirectory().getChildFile ("Audio Files")
                                     : Settings::appDataDir().getChildFile ("Glued");
        dir.createDirectory();
        auto name = clips.getFirst()->getName();
        auto file = dir.getNonexistentChildFile (File::createLegalFileName (name + " glued"), ".wav", false);

        te::Renderer::Parameters p (edit);
        p.destFile = file;
        p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 32;
        // the highest rate among the clips' files and the device: gluing never lowers the audio's sample rate
        double rate = jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
        for (auto c : clips) rate = jmax (rate, c->getAudioFile().getSampleRate());
        p.sampleRateForAudio = rate;
        p.time = { start, end };
        juce::BigInteger tracks; tracks.setBit (ct.getIndexInEditTrackList());
        p.tracksToDo = tracks;
        for (auto c : clips) p.allowedClips.add (c);
        p.usePlugins = false;           // the clips as they sound, without the track's effects or fader
        p.useClipPlugins = true;        // (2026-11-14, review W8) ...but with each clip's own effects, which the glued clip replaces
        p.useMasterPlugins = false;
        p.canRenderInMono = false;
        p.checkNodesForAudio = false;
        auto out = te::Renderer::renderToFile ("Glue", p);
        if (! out.existsAsFile()) return "the render failed";
        fixMonoGlue (out, clips, start, rate);

        auto col = clips.getFirst()->getColour();
        edit.getUndoManager().beginNewTransaction ("Glue");
        for (auto c : clips) c->removeFromParent();
        auto nc = ct.insertWaveClip (name, out, { { start, end }, {} }, false);
        if (nc == nullptr) return "could not add the glued clip";
        nc->setColour (col);
        project.getSelection().selectOnly (nc.get());
        return {};
    }

    //==============================================================================
    // AI: what is on each track, then a fitting name, icon and colour
    // heavy work off the UI thread: `work` runs on its own thread (it must not touch the edit), `done` back on the
    // message thread - only if the same project is still open
    // done: only if the same project is still open; always: in any case (clearing "busy" flags, panels)
    // every background job shows in the progress panel (Jobs::Overlay); inside work, Jobs::updateCurrent (p, step)
    // moves its bar and Jobs::currentCancelled() says Cancel was pressed (cancellable jobs)
    void runInBackground (const String& what, std::function<void()> work, std::function<void()> done, std::function<void()> always = {},
                          bool cancellable = false, const String& firstStep = {})
    {
        setStatus (what + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6 (in the background)")));
        const auto editAtStart = project.editSerial;
        Component::SafePointer<MainComponent> safe (this);
        const int job = Jobs::start (what, firstStep.isNotEmpty() ? firstStep : String ("Working") + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")), cancellable);
        std::thread ([work, done, always, safe, editAtStart, job]
        {
            Jobs::currentJob = job;
            work();
            Jobs::currentJob = 0;
            Jobs::finish (job);
            MessageManager::callAsync ([done, always, safe, editAtStart]
            {
                if (safe == nullptr) return;
                if (always) always();
                if (safe->project.editSerial == editAtStart) done();
            });
        }).detach();
    }

    void aiNameTracks (bool renameAll, bool selectedOnly)
    {
        Array<te::AudioTrack*> only;
        if (selectedOnly)
        {
            for (auto t : project.getSelection().getItemsOfType<te::AudioTrack>()) only.add (t);
            if (only.isEmpty()) if (auto t = project.selectedAudioTrack()) only.add (t);
            if (only.isEmpty()) { setStatus ("AI: select a track first"); return; }
        }
        // listening to every file is the slow part: it fills AI's cache on a background thread, then naming
        // (fast, cached) runs here
        Array<File> files;
        for (auto t : te::getAudioTracks (project.getEdit()))
            if (only.isEmpty() || only.contains (t))
                if (auto c = AI::mainClipOf (*t)) files.add (c->getOriginalFile());
        // (2026-11-14, review C2) ids, not Track::Ptr: a job's closure released after New Project / Open freed a track of a
        // project that was already gone (crash); the ids are looked up again when the job ends
        Array<te::EditItemID> keep;
        for (auto t : only) keep.add (t->itemID);
        auto& engine = project.engine;
        runInBackground ("AI: listening to " + String (files.size()) + " track(s)",
                         [files, &engine]
                         {
                             for (int i = 0; i < files.size(); ++i)
                             {
                                 Jobs::updateCurrent ((float) i / (float) jmax (1, files.size()), "Listening to " + files[i].getFileName());
                                 AI::classify (engine, files[i]);
                             }
                         },
                         [this, keep, renameAll]
                         {
                             Array<te::AudioTrack*> again;
                             for (auto id : keep) if (auto at = dynamic_cast<te::AudioTrack*> (te::findTrackForID (project.getEdit(), id))) again.add (at);
                             setStatus (AI::nameTracks (project.getEdit(), again, renameAll));
                             arrange.repaint();
                         });
    }

    void aiWhatIsThis()
    {
        auto t = project.selectedAudioTrack();
        auto c = t != nullptr ? AI::mainClipOf (*t) : nullptr;
        if (c == nullptr) { setStatus ("AI: select an audio track with a clip"); return; }
        auto r = AI::classify (project.engine, c->getOriginalFile());
        auto info = Warp::analyse (project.engine, c->getOriginalFile());
        String msg = "AI: " + t->getName() + " sounds like " + r.name + " (" + r.why + ", " + String (roundToInt (r.confidence * 100)) + "% sure)";
        const String dot (juce::CharPointer_UTF8 ("  \xc2\xb7  "));
        if (info.bpm > 0 && ! info.oneShot) msg << dot << String (info.bpm, 1) << " BPM";
        if (info.root >= 0) msg << dot << "key " << Warp::keyName (info.root, info.minor);
        setStatus (msg);
    }

    Random aiRandom { Time::currentTimeMillis() };

    void aiBeat (int style)
    {
        project.getEdit().getUndoManager().beginNewTransaction ("AI beat");
        setStatus (AI::Gen::drumBeat (project.getPatterns(), style, aiRandom));
        rack.refresh();
        arrange.repaintClips();
    }

    void aiChords()
    {
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("AI chords");
        auto [a, b] = AI::Gen::targetBeats (edit);
        auto msg = "AI chords: " + AI::Gen::chordProgression (edit, a, b, aiRandom);
        auto t = project.selectedAudioTrack();
        if (t != nullptr && TrackHelpers::findInstrument (t) != nullptr && TrackHelpers::roleOf (*t) != "rackChannel")
            msg << ", played on " << t->getName() << " (" << AI::Gen::chordsToPart (*t, a, b, aiRandom) << " chords)";
        else
            msg << " on the chord track (select an instrument track to get them as MIDI too)";
        setStatus (msg);
        if (! (arrange.showChords && GlobalLanes::isOpen())) arrange.setShowChords (true);
        arrange.repaint();
    }

    void aiMelody()
    {
        auto t = project.selectedAudioTrack();
        if (t == nullptr || TrackHelpers::findInstrument (t) == nullptr || TrackHelpers::roleOf (*t) == "rackChannel")
        { setStatus ("AI melody: select an instrument track (a lead, keys or a pluck) first"); return; }
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("AI melody");
        auto [a, b] = AI::Gen::targetBeats (edit);
        setStatus (AI::Gen::melody (*t, a, b, aiRandom));
        arrange.repaint();
    }

    void aiBass (int style)
    {
        auto t = project.selectedAudioTrack();
        if (t == nullptr || TrackHelpers::findInstrument (t) == nullptr || TrackHelpers::roleOf (*t) == "rackChannel")
        { setStatus ("AI bass: select an instrument track (a bass synth or an 808) first"); return; }
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("AI bass");
        auto [a, b] = AI::Gen::targetBeats (edit);
        setStatus (AI::Gen::bassLine (*t, project.getPatterns(), a, b, style, aiRandom));
        arrange.repaint();
    }

    void aiMix()
    {
        project.getEdit().getUndoManager().beginNewTransaction ("AI mix balance");
        setStatus (AI::Mix::balance (project.getEdit()));
        repaint();
    }

    void aiSong (int form)
    {
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("AI song structure");
        // (listening renders the song with a progress window, which runs its own message loop: the window - or the
        // app - may be closed meanwhile, so nothing of this component is touched afterwards unless it is still here)
        Component::SafePointer<MainComponent> self (this);
        const auto result = form < 0 ? AI::Song::detect (edit) : AI::Song::applyForm (edit, form);
        if (self == nullptr) return;
        setStatus (result);
        if (! (arrange.showArranger && GlobalLanes::isOpen())) arrange.setShowArranger (true);
        arrange.repaint();
    }

    PopupMenu aiTrackMenu()
    {
        PopupMenu m;
        m.addSectionHeader ("LISTENS TO THE AUDIO");
        m.addItem ("Name, icon & colour tracks (only ones with default names)", [this] { aiNameTracks (false, false); });
        m.addItem ("Rename every audio track from its sound", [this] { aiNameTracks (true, false); });
        m.addItem ("Name the selected tracks", [this] { aiNameTracks (true, true); });
        m.addItem ("What is on this track?", [this] { aiWhatIsThis(); });
        m.addSectionHeader ("IDEAS: WRITES MIDI (STYLE RULES, NOT A TRAINED MODEL)");
        {
            PopupMenu beats;
            for (int i = 0; i < (int) AI::Gen::styles().size(); ++i)
                beats.addItem (String (AI::Gen::styles()[(size_t) i].name) + "  (" + String (AI::Gen::styles()[(size_t) i].bpm) + " BPM feel)", [this, i] { aiBeat (i); });
            m.addSubMenu ("Drum beat into the Step Rack", beats);
        }
        m.addItem ("Chord progression in the project key", [this] { aiChords(); });
        {
            PopupMenu bass;
            bass.addItem ("808 on the kick, following the chords", [this] { aiBass (0); });
            bass.addItem ("Bass in 8ths", [this] { aiBass (1); });
            bass.addItem ("Root and fifth", [this] { aiBass (2); });
            m.addSubMenu ("Bass line on the selected track", bass);
        }
        m.addItem ("Melody on the selected track (follows the chords)", [this] { aiMelody(); });
        m.addSectionHeader ("MIX");
        m.addItem ("Balance the mix (faders and pans from the sound)", [this] { aiMix(); });
        m.addSectionHeader ("SONG STRUCTURE (ARRANGER TRACK)");
        m.addItem ("Find the parts of the song (listens: works on one stereo mix too)", [this] { aiSong (-1); });
        {
            PopupMenu forms;
            for (int i = 0; i < (int) AI::Song::forms().size(); ++i)
                forms.addItem (AI::Song::forms()[(size_t) i].name, [this, i] { aiSong (i); });
            m.addSubMenu ("Lay out a song form", forms);
        }
        m.addSeparator();
        auto onDrop = Settings::get().getBoolValue ("ai.nameOnDrop", true);
        m.addItem ("Name new tracks when audio is dropped", true, onDrop, [onDrop] { Settings::get().setValue ("ai.nameOnDrop", ! onDrop); });
        return m;
    }

    //==============================================================================
    // Cycle: the range to use = the marquee, else the selected clips, else the bar(s) under the playhead
    te::TimeRange cycleRangeFromSelection (bool allowCurrentLoop)
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        if (arrange.view.hasMarquee())
            return { te::TimePosition::fromSeconds (arrange.view.marqueeStart), te::TimePosition::fromSeconds (arrange.view.marqueeEnd) };
        auto clips = project.getSelection().getItemsOfType<te::Clip>();
        if (! clips.isEmpty())
        {
            auto a = clips.getFirst()->getPosition().getStart(), b = clips.getFirst()->getPosition().getEnd();
            for (auto c : clips) { a = jmin (a, c->getPosition().getStart()); b = jmax (b, c->getPosition().getEnd()); }
            return { a, b };
        }
        if (allowCurrentLoop && tr.getLoopRange().getLength().inSeconds() > 0.01) return tr.getLoopRange();
        auto& ts = edit.tempoSequence;
        auto bpb = (double) ts.getTimeSigAt (tr.getPosition()).numerator.get();
        auto start = std::floor (ts.toBeats (tr.getPosition()).inBeats() / bpb) * bpb;
        auto bars = allowCurrentLoop ? 4.0 : 1.0;
        return { ts.toTime (te::BeatPosition::fromBeats (start)), ts.toTime (te::BeatPosition::fromBeats (start + bars * bpb)) };
    }

    // P: the selection becomes the cycle (and the cycle goes on)
    void cycleToSelection()
    {
        auto& tr = project.getEdit().getTransport();
        auto r = cycleRangeFromSelection (false);
        if (r.getLength().inSeconds() < 0.01) return;
        tr.setLoopRange (r);
        tr.looping = true;
        auto& ts = project.getEdit().tempoSequence;
        auto b0 = ts.toBarsAndBeats (r.getStart()), b1 = ts.toBarsAndBeats (r.getEnd());
        setStatus ("Cycle: bar " + String (b0.bars + 1) + "." + String (b0.getWholeBeats() + 1) + " to " + String (b1.bars + 1) + "." + String (b1.getWholeBeats() + 1));
        arrange.repaint();
    }

    // the Cycle button: on / off; turning it on with no cycle drawn makes one (selection or 4 bars here)
    void toggleCycle()
    {
        auto& tr = project.getEdit().getTransport();
        if (! tr.looping.get() && tr.getLoopRange().getLength().inSeconds() < 0.01)
            tr.setLoopRange (cycleRangeFromSelection (true));
        tr.looping = ! tr.looping.get();
        setStatus (tr.looping.get() ? "Cycle on (drag in the top strip of the ruler to change it, P = cycle the selection)" : "Cycle off");
        arrange.repaint();
    }

    //==============================================================================
    void runSelfTest()
    {
        static bool ran = false; if (ran) return; ran = true;
        auto& e = project.getEdit();
        int failed = 0;
        // results go to stdout and, for CI, to the file named in MAXSTUDIO_SELFTEST_LOG
        auto logFile = File (SystemStats::getEnvironmentVariable ("MAXSTUDIO_SELFTEST_LOG", {}));
        auto out = [logFile] (const String& line)
        {
            std::cout << line << std::endl;
            if (logFile != File()) logFile.appendText (line + "\n");
        };
        auto check = [&failed, out] (bool ok, const String& what) { out ((ok ? "SELFTEST PASS  " : "SELFTEST FAIL  ") + what); if (! ok) ++failed; };
        out ("SELFTEST START");
        // (302) the project the test runs in is new, so it carries the new-project pan law; the level checks below were
        // written for the app-wide law (0 dB centre), so that one is used for the run - the new-project law is checked
        // in the pan-law block
        const bool startHadLaw = Prefs::S().hasProjectValue ("mix.panLaw");
        const int startLaw = Prefs::S().getInt ("mix.panLaw");
        Prefs::S().clearProjectValue ("mix.panLaw");

        // 1. many plugins on the master (the engine allowed only 4)
        {
            std::optional<PluginChoice> eq;
            for (auto& c : PluginChoice::all (project.engine, false)) if (c.name == "MS EQ") eq = c;
            int before = e.getMasterPluginList().size();
            if (eq) for (int slot = 1; slot <= 6; ++slot) TrackHelpers::addPluginToTrack (e, nullptr, *eq, slot, false);
            check (eq.has_value() && e.getMasterPluginList().size() >= before + 6, "6 plugins on the master");
            for (int i = e.getMasterPluginList().size(); --i >= 0;)
                if (auto p = e.getMasterPluginList()[i]; p != nullptr && p->getName().contains ("Equaliser")) p->deleteFromParent();
        }
        // 1a. Channel EQ: the measured response of the audio part matches the curve it draws
        {
            auto measure = [] (ChannelEQ::Core& core, double sr, double f)
            {
                core.reset();
                const int n = (int) sr;                    // 1 s of a sine, the last half measured
                std::vector<float> l ((size_t) n), r ((size_t) n);
                for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.25 * std::sin (MathConstants<double>::twoPi * f * i / sr));
                float* ch[2] = { l.data(), r.data() };
                for (int s = 0; s < n; s += 512) { float* c2[2] = { ch[0] + s, ch[1] + s }; core.process (c2, 2, jmin (512, n - s)); }
                double e = 0; for (int i = n / 2; i < n; ++i) e += (double) l[(size_t) i] * l[(size_t) i];
                return 20.0 * std::log10 (std::sqrt (e / (n / 2)) / (0.25 / std::sqrt (2.0)));
            };
            const double sr = 48000.0;
            ChannelEQ::Core core;
            std::array<ChannelEQ::BandParams, ChannelEQ::numBands> b;
            for (int i = 0; i < ChannelEQ::numBands; ++i) b[(size_t) i] = ChannelEQ::defaults (i);
            b[0].on = true; b[0].freq = 80.0f; b[0].slope = 2;            // 24 dB/oct high pass at 80 Hz
            b[3].gainDb = 9.0f; b[3].freq = 1000.0f; b[3].q = 1.4f;       // +9 dB bell at 1 kHz
            b[6].gainDb = -6.0f;                                           // -6 dB high shelf at 10 kHz
            for (int i = 0; i < ChannelEQ::numBands; ++i) core.setBand (i, b[(size_t) i]);
            core.prepare (sr);
            double worst = 0; String report;
            for (double f : { 30.0, 80.0, 300.0, 1000.0, 3000.0, 15000.0 })
            {
                auto got = measure (core, sr, f), want = ChannelEQ::magnitudeDb (b, f, sr);
                worst = jmax (worst, std::abs (got - want));
                report << String (f, 0) << " Hz " << String (got, 1) << "/" << String (want, 1) << "  ";
            }
            const bool shape = ChannelEQ::magnitudeDb (b, 1000.0, sr) > 8.5 && ChannelEQ::magnitudeDb (b, 30.0, sr) < -15.0
                            && std::abs (ChannelEQ::magnitudeDb (b, 300.0, sr)) < 1.5 && ChannelEQ::magnitudeDb (b, 15000.0, sr) < -5.0;
            check (worst < 0.3 && shape, "Channel EQ: measured = drawn curve within 0.3 dB (" + report.trim() + ")");
            // flat = nothing to do (no sections), so a fresh EQ costs no CPU
            ChannelEQ::Core flat; for (int i = 0; i < ChannelEQ::numBands; ++i) flat.setBand (i, ChannelEQ::defaults (i)); flat.prepare (sr);
            float x[64] {}; float* xc[2] = { x, x }; flat.process (xc, 1, 64);
            check (flat.activeSections() == 0, "Channel EQ: a flat EQ runs no filters");
            // the new parts: tone generator + RMS over the last half (after any latency)
            auto rmsDb = [] (ChannelEQ::Core& k, double rate, double f, float amp, bool stereoDiff = false, int skip = 0)
            {
                k.reset();
                const int n = (int) rate;
                std::vector<float> l ((size_t) n), r ((size_t) n);
                for (int i = 0; i < n; ++i)
                {
                    auto v = (float) (amp * std::sin (MathConstants<double>::twoPi * f * i / rate));
                    l[(size_t) i] = v; r[(size_t) i] = stereoDiff ? -v : v;
                }
                for (int st = 0; st < n; st += 480) { float* c2[2] = { l.data() + st, r.data() + st }; k.process (c2, 2, jmin (480, n - st)); }
                double e = 0; int cnt = 0;
                for (int i = n / 2 + skip; i < n; ++i) { e += (double) l[(size_t) i] * l[(size_t) i]; ++cnt; }
                return 20.0 * std::log10 (jmax (1.0e-12, std::sqrt (e / jmax (1, cnt)) / (amp / std::sqrt (2.0))));
            };
            auto flatBands = [] { std::array<ChannelEQ::BandParams, ChannelEQ::numBands> fb; for (int i = 0; i < ChannelEQ::numBands; ++i) fb[(size_t) i] = ChannelEQ::defaults (i); return fb; };
            auto load = [] (ChannelEQ::Core& k, const std::array<ChannelEQ::BandParams, ChannelEQ::numBands>& bb, double rate) { for (int i = 0; i < ChannelEQ::numBands; ++i) k.setBand (i, bb[(size_t) i]); k.prepare (rate); };
            {
                // Dynamic: a 1 kHz bell at 0 dB, threshold -30, range -12: a loud tone is pulled down, a quiet one is not
                auto bb = flatBands(); bb[3].freq = 1000.0f; bb[3].q = 1.0f; bb[3].mode = ChannelEQ::dynamicMode; bb[3].threshold = -30.0f; bb[3].range = -12.0f;
                ChannelEQ::Core k; load (k, bb, sr);
                const double loud = rmsDb (k, sr, 1000.0, 0.5f), quiet = rmsDb (k, sr, 1000.0, 0.003f), other = rmsDb (k, sr, 100.0, 0.5f);
                check (loud < -8.0 && loud > -12.5 && std::abs (quiet) < 0.5 && std::abs (other) < 1.0,
                       "Channel EQ Dynamic: loud 1 kHz " + String (loud, 1) + " dB, quiet " + String (quiet, 1) + " dB, 100 Hz " + String (other, 1) + " dB");
            }
            {
                // Spectral: nothing over the threshold = the signal comes back the same (only delayed); a loud resonance is turned down
                auto bb = flatBands(); bb[3].freq = 1000.0f; bb[3].q = 1.0f; bb[3].mode = ChannelEQ::spectralMode; bb[3].threshold = -10.0f; bb[3].range = -12.0f;
                ChannelEQ::Core k; load (k, bb, sr);
                const double quiet = rmsDb (k, sr, 1000.0, 0.01f, false, ChannelEQ::SpectralStage::latency);
                const double loud = rmsDb (k, sr, 1000.0, 0.7f, false, ChannelEQ::SpectralStage::latency);
                const double away = rmsDb (k, sr, 150.0, 0.7f, false, ChannelEQ::SpectralStage::latency);
                check (k.usesSpectral() && std::abs (quiet) < 0.3 && loud < -5.0 && std::abs (away) < 1.0,
                       "Channel EQ Spectral: quiet = same " + String (quiet, 2) + " dB, loud resonance " + String (loud, 1) + " dB, 150 Hz " + String (away, 2) + " dB");
            }
            {
                // Mid / Side: +9 dB on the Side does nothing to a mono (L = R) tone and lifts an L = -R one
                auto bb = flatBands(); bb[3].freq = 1000.0f; bb[3].gainDb = 9.0f; bb[3].stereo = ChannelEQ::side;
                ChannelEQ::Core k; load (k, bb, sr);
                const double mono = rmsDb (k, sr, 1000.0, 0.2f), wide = rmsDb (k, sr, 1000.0, 0.2f, true);
                check (std::abs (mono) < 0.2 && wide > 8.5, "Channel EQ Side band: mono " + String (mono, 2) + " dB, side " + String (wide, 1) + " dB");
            }
            {
                // Notch, Auto Gain
                auto bb = flatBands(); bb[3].freq = 1000.0f; bb[3].shape = ChannelEQ::notch; bb[3].q = 4.0f;
                ChannelEQ::Core k; load (k, bb, sr);
                const double n1 = rmsDb (k, sr, 1000.0, 0.3f);
                auto ag = flatBands(); ag[2].freq = 1000.0f; ag[2].gainDb = 6.0f; ag[2].q = 0.5f;
                const float agDb = ChannelEQ::autoGainFor (ag, sr);
                check (n1 < -30.0 && agDb < -1.0 && agDb > -6.0, "Channel EQ Notch " + String (n1, 1) + " dB at 1 kHz, Auto Gain for a wide +6 dB bell " + String (agDb, 1) + " dB");
            }
            // the plugin itself: on a track, its parameters and state
            if (auto t = te::getAudioTracks (e).getFirst())
            {
                auto p = e.getPluginCache().createNewPlugin (ChannelEQPlugin::xmlTypeName, {});
                t->pluginList.insertPlugin (p, 0, nullptr);
                auto* eqp = dynamic_cast<ChannelEQPlugin*> (p.get());
                bool ok = eqp != nullptr && eqp->getAutomatableParameters().size() >= 30;
                if (ok)
                {
                    eqp->params[3].gain->setParameter (6.0f, sendNotification);
                    ok = std::abs (eqp->values[3].gain.get() - 6.0f) < 0.01f && std::abs (eqp->band (3).gainDb - 6.0f) < 0.01f;
                }
                check (ok, "Channel EQ plugin on a track: 30+ automatable parameters, a change reaches its state");
                // both channels come out (Natural and Linear, with a band on): left a 440 Hz tone, right a 660 Hz tone
                if (eqp != nullptr)
                {
                    const double sr = 48000.0; const int blk = 512;
                    te::PluginInitialisationInfo info { te::TimePosition(), sr, blk };
                    eqp->initialise (info);
                    eqp->values[3].used = true;
                    eqp->params[3].gain->setParameter (0.0f, sendNotification);       // (the test above left +6 dB on it)
                    String rep; bool both = true;
                    for (int lin = 0; lin < 2; ++lin)
                    {
                        eqp->linearValue = lin == 1;
                        if (lin == 1) eqp->buildLinear (true);
                        double eL = 0, eR = 0, iL = 0, iR = 0, ph = 0, ph2 = 0;
                        AudioBuffer<float> buf (2, blk);
                        for (int k = 0; k < 60; ++k)
                        {
                            for (int i = 0; i < blk; ++i)
                            {
                                ph += MathConstants<double>::twoPi * 440.0 / sr; ph2 += MathConstants<double>::twoPi * 660.0 / sr;
                                buf.setSample (0, i, (float) (0.2 * std::sin (ph))); buf.setSample (1, i, (float) (0.2 * std::sin (ph2)));
                                if (k > 20) { iL += 0.04 * std::sin (ph) * std::sin (ph); iR += 0.04 * std::sin (ph2) * std::sin (ph2); }
                            }
                            te::PluginRenderContext rc (&buf, 0, blk, nullptr, 0.0, {}, true, false, true, false);
                            eqp->applyToBuffer (rc);
                            if (k > 20) for (int i = 0; i < blk; ++i) { eL += (double) buf.getSample (0, i) * buf.getSample (0, i); eR += (double) buf.getSample (1, i) * buf.getSample (1, i); }
                        }
                        const double dl = 10.0 * std::log10 (eL / iL + 1e-30), dr = 10.0 * std::log10 (eR / iR + 1e-30);
                        both = both && std::abs (dl) < 3.0 && std::abs (dr) < 3.0;
                        rep << (lin ? "Linear" : "Natural") << ": L " << String (dl, 1) << " dB, R " << String (dr, 1) << " dB; ";
                    }
                    eqp->linearValue = false;
                    // a mono track: one channel in, one out (the engine's pan then places it); Max Verb asks for stereo in
                    both = both && eqp->getNumOutputChannelsGivenInputs (1) == 1 && eqp->getNumOutputChannelsGivenInputs (2) == 2;
                    rep << "mono track -> " << eqp->getNumOutputChannelsGivenInputs (1) << " channel";
                    if (auto v = e.getPluginCache().createNewPlugin (MaxVerbPlugin::xmlTypeName, {}))
                    {
                        const auto bl = v->getBusses();
                        const bool stereoIn = ! bl.inputs.empty() && bl.inputs.front().getNumChannels() == 2;
                        both = both && stereoIn;
                        rep << ", Max Verb input " << (stereoIn ? "stereo" : "not stereo");
                    }
                    check (both, "Max EQ on a track: both channels come out (" + rep + ")");
                }
                if (p) p->deleteFromParent();
            }
        }
        // 1b1. Max EQ: a bell dragged across the frequencies (as with the mouse) - the sound never drops out
        for (int dragMode = 0; dragMode < 3; ++dragMode)
        {
            const double sr = 48000.0;
            ChannelEQ::Core core; core.prepare (sr);
            ChannelEQ::BandParams b; b.on = true; b.shape = ChannelEQ::bell; b.freq = 100; b.gainDb = 9; b.q = 2.0f; b.mode = dragMode; b.threshold = -40.0f; b.range = -6.0f;
            for (int i = 0; i < ChannelEQ::numBands; ++i) { auto x = ChannelEQ::defaults (i); x.on = false; core.setBand (i, x); }
            core.setBand (0, b);
            const int blk = 256, nBlocks = (int) (sr * 4 / blk);
            std::vector<float> l ((size_t) blk), r ((size_t) blk);
            double minDb = 0, phase = 0; bool finite = true; int quiet = 0; float worstJump = 0, prevOut = 0;
            const auto t0 = Time::getMillisecondCounterHiRes();
            for (int k = 0; k < nBlocks; ++k)
            {
                // the hand: up and down between 60 Hz and 12 kHz, the gain wobbling too (a bell dragged on the graph)
                const double u = (double) k / nBlocks;
                b.freq = (float) (60.0 * std::pow (200.0, 0.5 - 0.5 * std::cos (u * MathConstants<double>::twoPi * 3)));
                b.gainDb = (float) (9.0 * std::sin (u * 23.0));
                core.setBand (0, b);
                for (int i = 0; i < blk; ++i) { const float v = (float) (0.2 * std::sin (phase)); phase += MathConstants<double>::twoPi * 440.0 / sr; l[(size_t) i] = v; r[(size_t) i] = v; }
                float* ch[2] = { l.data(), r.data() };
                core.process (ch, 2, blk);
                double e = 0;
                for (int i = 0; i < blk; ++i)
                {
                    if (! std::isfinite (l[(size_t) i])) finite = false;
                    e += (double) l[(size_t) i] * l[(size_t) i];
                    if (k > 14) worstJump = jmax (worstJump, std::abs (l[(size_t) i] - prevOut));     // a click = a jump far bigger than the sine moves
                    prevOut = l[(size_t) i];
                }
                const double db = 10.0 * std::log10 (e / blk + 1e-30) - 10.0 * std::log10 (0.02);
                if (k > 14) { minDb = jmin (minDb, db); if (db < -30.0) ++quiet; }      // (after the spectral stage's delay)
            }
            const double ms = (Time::getMillisecondCounterHiRes() - t0) / 4.0;
            check (finite && quiet == 0 && ms < (dragMode == 2 ? 150.0 : 60.0) && worstJump < 0.06f, String ("Max EQ: a ") + ChannelEQ::modeName (dragMode) + " bell dragged 60 Hz - 12 kHz with the gain moving: biggest step " + String (worstJump, 3) + ", lowest block " + String (minDb, 1)
                   + " dB, dropouts " + String (quiet) + ", " + String (ms, 1) + " ms per second");
        }
        // 1b2. Max EQ Linear Phase: the FIR has the curve's gain and no phase shift (a symmetric impulse, N/2 late)
        {
            const double sr = 48000.0;
            const int N = ChannelEQ::LinearStage::sizeFor (sr);
            ChannelEQ::BandParams bell; bell.on = true; bell.shape = ChannelEQ::bell; bell.freq = 1000; bell.gainDb = 6; bell.q = 1.0f;
            ChannelEQ::Coeffs c[4]; const int ns = ChannelEQ::sectionsFor (bell, sr, c);
            std::vector<float> mag ((size_t) N / 2 + 1);
            for (int k = 0; k <= N / 2; ++k)
            {
                std::complex<double> r (1.0, 0.0);
                for (int i = 0; i < ns; ++i) r *= ChannelEQ::responseOf (c[i], MathConstants<double>::twoPi * jmax (1, k) / N);
                mag[(size_t) k] = (float) std::abs (r);
            }
            ChannelEQ::LinearStage st; st.prepare (sr, 512);
            st.load (ChannelEQ::LinearStage::design ({ mag, mag }, N), nullptr, sr);
            const int lat = st.latency();
            const int len = N * 2;
            std::vector<float> x ((size_t) len, 0.0f), y ((size_t) len, 0.0f); x[0] = 1.0f; y[0] = 1.0f;
            for (int p0 = 0; p0 < len; p0 += 512) { float* ch[2] = { x.data() + p0, y.data() + p0 }; st.process (ch, 2, jmin (512, len - p0)); }
            int peak = 0; for (int i = 0; i < len; ++i) if (std::abs (x[(size_t) i]) > std::abs (x[(size_t) peak])) peak = i;
            double asym = 0, tot = 0;
            for (int d = 1; d < N / 2 - 1; ++d) { asym += std::abs (x[(size_t) (peak + d)] - x[(size_t) (peak - d)]); tot += std::abs (x[(size_t) (peak + d)]); }
            std::vector<float> xs ((size_t) N); for (int i = 0; i < N; ++i) xs[(size_t) i] = x[(size_t) (peak - N / 2 + i)];   // the filter itself
            auto gainAt = [&] (double f)
            {
                double re = 0, im = 0;
                for (int i = 0; i < N; ++i) { const double w = MathConstants<double>::twoPi * f * i / sr; re += xs[(size_t) i] * std::cos (w); im -= xs[(size_t) i] * std::sin (w); }
                return 20.0 * std::log10 (std::sqrt (re * re + im * im) + 1e-12);
            };
            const double g1k = gainAt (1000.0), g100 = gainAt (100.0), g10k = gainAt (10000.0);
            check (peak == lat && asym < tot * 0.01 + 1e-9 && std::abs (g1k - 6.0) < 0.3 && std::abs (g100) < 0.4 && std::abs (g10k) < 0.4,
                   "Max EQ Linear Phase: impulse centred at " + String (peak) + " (latency " + String (lat) + "), symmetric (" + String (asym / jmax (1e-9, tot) * 100.0, 3)
                   + " %), 1 kHz " + String (g1k, 2) + " dB, 100 Hz " + String (g100, 2) + " dB, 10 kHz " + String (g10k, 2) + " dB");
        }
        // 1b3. Max EQ Linear Phase while a band is dragged: the FIR is remade ~15 times a second - the sound must not drop out
        {
            const double sr = 48000.0;
            const int N = ChannelEQ::LinearStage::sizeFor (sr);
            ChannelEQ::LinearStage st; st.prepare (sr, 512);
            auto irFor = [&] (double f, double db)
            {
                ChannelEQ::BandParams bb; bb.on = true; bb.shape = ChannelEQ::bell; bb.freq = (float) f; bb.gainDb = (float) db; bb.q = 1.5f;
                ChannelEQ::Coeffs c[4]; const int ns = ChannelEQ::sectionsFor (bb, sr, c);
                std::vector<float> mag ((size_t) N / 2 + 1, 1.0f);
                for (int k = 0; k <= N / 2; ++k)
                {
                    std::complex<double> r (1.0, 0.0);
                    for (int i = 0; i < ns; ++i) r *= ChannelEQ::responseOf (c[i], MathConstants<double>::twoPi * jmax (1, k) / N);
                    mag[(size_t) k] = (float) std::abs (r);
                }
                return ChannelEQ::LinearStage::design ({ mag, mag }, N);
            };
            st.load (irFor (200, 6), nullptr, sr);
            std::vector<float> l (512), r (512);
            double phase = 0; int quiet = 0; double minDb = 0; float jump = 0, prevV = 0;
            for (int k = 0; k < 400; ++k)          // ~4.3 s
            {
                if (k % 6 == 0) st.load (irFor (100.0 * std::pow (2.0, (k % 60) / 10.0), 6.0 * std::sin (k * 0.1)), nullptr, sr);
                for (int i = 0; i < 512; ++i) { const float v = (float) (0.2 * std::sin (phase)); phase += MathConstants<double>::twoPi * 440.0 / sr; l[(size_t) i] = r[(size_t) i] = v; }
                float* ch[2] = { l.data(), r.data() }; st.process (ch, 2, 512);
                double e = 0; for (auto v : l) { e += (double) v * v; if (k > 30) jump = jmax (jump, std::abs (v - prevV)); prevV = v; }
                const double db = 10.0 * std::log10 (e / 512 + 1e-30) - 10.0 * std::log10 (0.02);
                if (k > 30) { minDb = jmin (minDb, db); if (db < -20.0) ++quiet; }
            }
            check (quiet == 0 && jump < 0.05f, "Max EQ Linear Phase while dragged (a new FIR every 64 ms): lowest block " + String (minDb, 1) + " dB, dropouts " + String (quiet) + ", biggest step " + String (jump, 3));
        }
        // 1c. Max Verb: measured decay, damping, mix, duck, freeze, stereo, CPU
        {
            const double vsr = 48000.0;
            auto run = [vsr] (MaxVerb::Settings st, std::function<float (int, int)> input, int samples, std::vector<float>& outL, std::vector<float>& outR,
                              std::function<void (MaxVerb::Core&, int)> during = {})
            {
                MaxVerb::Core core; core.set (st); core.prepare (vsr, 512);
                outL.assign ((size_t) samples, 0.0f); outR.assign ((size_t) samples, 0.0f);
                for (int i = 0; i < samples; ++i) { outL[(size_t) i] = input (i, 0); outR[(size_t) i] = input (i, 1); }
                for (int st0 = 0; st0 < samples; st0 += 512)
                {
                    if (during) during (core, st0);
                    float* ch[2] = { outL.data() + st0, outR.data() + st0 };
                    core.process (ch, 2, jmin (512, samples - st0));
                }
            };
            // RT60 from the energy decay (Schroeder), -5 .. -35 dB
            auto rt60 = [vsr] (const std::vector<float>& x)
            {
                std::vector<double> edc (x.size());
                double acc = 0;
                for (int i = (int) x.size() - 1; i >= 0; --i) { acc += (double) x[(size_t) i] * x[(size_t) i]; edc[(size_t) i] = acc; }
                const double e0 = edc[0];
                int i5 = -1, i35 = -1;
                for (int i = 0; i < (int) edc.size(); ++i)
                {
                    const double d = 10.0 * std::log10 (edc[(size_t) i] / e0 + 1e-30);
                    if (i5 < 0 && d <= -5.0) i5 = i;
                    if (i35 < 0 && d <= -35.0) { i35 = i; break; }
                }
                if (i5 < 0 || i35 < 0) return -1.0;
                return 2.0 * (i35 - i5) / vsr;          // 30 dB of fall, doubled
            };
            MaxVerb::Settings st;
            st.mix = 1.0f; st.early = 0.0f; st.predelayMs = 0; st.decay = 2.0f; st.bassMult = 1.0f; st.trebleMult = 1.0f;
            st.modDepth = 0.0f; st.lowCut = 20.0f; st.highCut = 20000.0f; st.mode = MaxVerb::hall;
            std::vector<float> l, r;
            auto impulse = [] (int i, int) { return i == 0 ? 1.0f : 0.0f; };
            run (st, impulse, (int) (vsr * 7), l, r);
            std::vector<float> mono (l.size()); for (size_t i = 0; i < l.size(); ++i) mono[i] = l[i] + r[i];
            const double rt = rt60 (mono);
            // stereo: left and right tails are different (a wide space), not one copy
            double sl = 0, sr2 = 0, slr = 0;
            for (size_t i = (size_t) (vsr * 0.2); i < (size_t) (vsr * 1.5); ++i) { sl += l[i] * l[i]; sr2 += r[i] * r[i]; slr += l[i] * r[i]; }
            const double corr = slr / std::sqrt (sl * sr2 + 1e-30);
            check (rt > 1.6 && rt < 2.4 && std::abs (corr) < 0.5, "Max Verb decay 2.0 s measures RT60 " + String (rt, 2) + " s, L/R correlation " + String (corr, 2));
            // damping: the top dies faster than the bottom
            {
                auto t2 = st; t2.trebleMult = 0.3f; t2.damping = 3000.0f;
                run (t2, impulse, (int) (vsr * 7), l, r);
                MaxVerb::Biquad lp, hp; lp.pass (400.0, vsr, false); hp.pass (8000.0, vsr, true);
                std::vector<float> lo (l.size()), hi (l.size());
                for (size_t i = 0; i < l.size(); ++i) { lo[i] = lp.run (l[i] + r[i]); hi[i] = hp.run (l[i] + r[i]); }
                const double rl = rt60 (lo), rh = rt60 (hi);
                check (rh > 0 && rl > 0 && rh < rl * 0.6, "Max Verb damping: 400 Hz decays in " + String (rl, 2) + " s, 8 kHz in " + String (rh, 2) + " s");
            }
            // mix 0 = exactly the dry signal
            {
                auto t3 = st; t3.mix = 0.0f;
                auto tone = [vsr] (int i, int c) { return (float) (0.3 * std::sin (MathConstants<double>::twoPi * (c ? 330.0 : 220.0) * i / vsr)); };
                run (t3, tone, (int) vsr, l, r);
                float worst = 0;
                for (int i = 0; i < (int) vsr; ++i) worst = jmax (worst, std::abs (l[(size_t) i] - tone (i, 0)), std::abs (r[(size_t) i] - tone (i, 1)));
                check (worst < 1.0e-6f, "Max Verb Mix 0 = the dry signal (" + String (worst, 9) + ")");
            }
            // duck: while the voice plays the wet is down, after it stops the tail comes up
            {
                auto t4 = st; t4.duckDb = -20.0f; t4.duckRelease = 200.0f;
                float during = 0, after = 0;
                auto burst = [vsr] (int i, int) { return i < (int) vsr ? (float) (0.4 * std::sin (MathConstants<double>::twoPi * 440.0 * i / vsr)) : 0.0f; };
                run (t4, burst, (int) (vsr * 2.5), l, r, [&] (MaxVerb::Core& k, int pos)
                {
                    if (pos == (int) (vsr * 0.8) - ((int) (vsr * 0.8) % 512)) during = k.duckNow();
                    if (pos == (int) (vsr * 2.0) - ((int) (vsr * 2.0) % 512)) after = k.duckNow();
                });
                check (during < -15.0f && after > -1.0f, "Max Verb duck -20 dB: " + String (during, 1) + " dB while playing, " + String (after, 1) + " dB 1 s after");
            }
            // freeze holds the tail
            {
                auto t5 = st; t5.decay = 1.0f;
                Random rnd (3);
                auto noise = [&rnd, vsr] (int i, int) { return i < (int) (vsr * 0.5) ? (rnd.nextFloat() - 0.5f) * 0.5f : 0.0f; };
                double eFreeze = 0, eEnd = 0;
                MaxVerb::Core core; core.set (t5); core.prepare (vsr, 512);
                std::vector<float> a ((size_t) 512), b ((size_t) 512);
                for (int pos = 0; pos < (int) (vsr * 4); pos += 512)
                {
                    if (pos >= (int) (vsr * 0.6)) { t5.freeze = true; core.set (t5); }
                    for (int i = 0; i < 512; ++i) { a[(size_t) i] = noise (pos + i, 0); b[(size_t) i] = a[(size_t) i]; }
                    float* ch[2] = { a.data(), b.data() };
                    core.process (ch, 2, 512);
                    double e = 0; for (int i = 0; i < 512; ++i) e += a[(size_t) i] * a[(size_t) i];
                    if (pos >= (int) (vsr * 0.7) && pos < (int) (vsr * 0.9)) eFreeze += e;
                    if (pos >= (int) (vsr * 3.6) && pos < (int) (vsr * 3.8)) eEnd += e;
                }
                const double dropDb = 10.0 * std::log10 ((eEnd + 1e-30) / (eFreeze + 1e-30));
                check (std::abs (dropDb) < 3.0, "Max Verb Freeze: the tail stays (" + String (dropDb, 2) + " dB in 3 s)");
            }
            // Clean Tail: the hiss and the mud of the tail go down, the body stays
            {
                Random rnd (9);
                auto noise = [&rnd, vsr] (int i, int) { return i < (int) (vsr * 0.3) ? (rnd.nextFloat() - 0.5f) * 0.8f : 0.0f; };
                auto bandDb = [vsr] (const std::vector<float>& x, double lo, double hi)
                {
                    MaxVerb::Biquad a, b; a.pass (lo, vsr, true); b.pass (hi, vsr, false);
                    double e = 0; for (size_t i = (size_t) (vsr * 0.4); i < x.size(); ++i) { auto v = b.run (a.run (x[i])); e += v * v; }
                    return 10.0 * std::log10 (e + 1e-30);
                };
                auto t7 = st; t7.decay = 2.5f;
                run (t7, noise, (int) (vsr * 2.5), l, r);
                const double hiOff = bandDb (l, 6000, 16000), mudOff = bandDb (l, 200, 450), midOff = bandDb (l, 1000, 2500);
                Random rnd2 (9);
                auto noise2 = [&rnd2, vsr] (int i, int) { return i < (int) (vsr * 0.3) ? (rnd2.nextFloat() - 0.5f) * 0.8f : 0.0f; };
                t7.cleanTail = true;
                run (t7, noise2, (int) (vsr * 2.5), l, r);
                const double hiOn = bandDb (l, 6000, 16000), mudOn = bandDb (l, 200, 450), midOn = bandDb (l, 1000, 2500);
                check (hiOn < hiOff - 2.0 && mudOn < mudOff - 1.5 && std::abs (midOn - midOff) < 2.0,
                       "Max Verb Clean Tail: hiss " + String (hiOn - hiOff, 1) + " dB, mud " + String (mudOn - mudOff, 1) + " dB, body " + String (midOn - midOff, 1) + " dB");
            }
            // every mode: stable (no blow-up), and fast enough
            {
                Random rnd (5);
                bool stable = true; double worstMs = 0;
                for (int m = 0; m < MaxVerb::numModes; ++m)
                {
                    auto t6 = st; t6.mode = m; t6.decay = 30.0f; t6.modDepth = 1.0f; t6.size = 1.0f; t6.echoLevel = 0.5f; t6.echoMs = 180; t6.echoFeedback = 0.9f;
                    const auto t0 = Time::getMillisecondCounterHiRes();
                    run (t6, [&rnd] (int, int) { return (rnd.nextFloat() - 0.5f) * 1.6f; }, (int) (vsr * 5), l, r);
                    worstMs = jmax (worstMs, (Time::getMillisecondCounterHiRes() - t0) / 5.0);
                    for (auto v : l) if (! std::isfinite (v) || std::abs (v) > 40.0f) { stable = false; break; }
                }
                check (stable && worstMs < 120.0, "Max Verb: all " + String (MaxVerb::numModes) + " modes stable at 30 s decay, " + String (worstMs, 1) + " ms per second of stereo audio");
            }
        }
        // 1c2. Max Verb voicings vs the measured references: bass and treble decay relative to 1 kHz, per character
        {
            const double vsr = 48000.0;
            auto rt60 = [vsr] (const std::vector<float>& x)
            {
                std::vector<double> edc (x.size()); double acc = 0;
                for (int i = (int) x.size() - 1; i >= 0; --i) { acc += (double) x[(size_t) i] * x[(size_t) i]; edc[(size_t) i] = acc; }
                int i5 = -1, i25 = -1;
                for (int i = 0; i < (int) edc.size(); ++i)
                {
                    const double d = 10.0 * std::log10 (edc[(size_t) i] / edc[0] + 1e-30);
                    if (i5 < 0 && d <= -5.0) i5 = i;
                    if (i25 < 0 && d <= -25.0) { i25 = i; break; }
                }
                return (i5 < 0 || i25 < 0) ? -1.0 : 3.0 * (i25 - i5) / vsr;       // T20
            };
            auto bandRt = [&] (const std::vector<float>& x, double f)
            {
                MaxVerb::Biquad h1, h2, l1, l2;
                h1.pass (f / 1.41, vsr, true); h2.pass (f / 1.41, vsr, true); l1.pass (f * 1.41, vsr, false); l2.pass (f * 1.41, vsr, false);
                std::vector<float> y (x.size());
                for (size_t i = 0; i < x.size(); ++i) y[i] = l2.run (l1.run (h2.run (h1.run (x[i]))));
                return rt60 (y);
            };
            String report; bool ok = true;
            for (int m = 0; m < MaxVerb::numModes; ++m)
            {
                if (m == MaxVerb::shimmer) continue;          // (its octave climbs on purpose: tested below)
                const auto vo = MaxVerb::voicingOf (m);
                MaxVerb::Settings st;
                st.mode = m; st.mix = 1.0f; st.early = 0.0f; st.predelayMs = 0; st.decay = 2.0f; st.size = 0.6f; st.modDepth = 0.2f;
                st.lowCut = 20.0f; st.highCut = 20000.0f; st.bassMult = vo.bass; st.damping = vo.damping; st.trebleMult = vo.treble;
                MaxVerb::Core core; core.set (st); core.prepare (vsr, 512);
                const int n = (int) (vsr * 8);
                std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f); l[0] = r[0] = 1.0f;
                for (int p0 = 0; p0 < n; p0 += 512) { float* ch[2] = { l.data() + p0, r.data() + p0 }; core.process (ch, 2, jmin (512, n - p0)); }
                std::vector<float> mono ((size_t) n); for (int i = 0; i < n; ++i) mono[(size_t) i] = l[(size_t) i] + r[(size_t) i];
                const double r1 = bandRt (mono, 1000.0), rb = bandRt (mono, 125.0) / r1, rt = bandRt (mono, 8000.0) / r1;
                const bool good = r1 > 1.5 && r1 < 2.6 && std::abs (rb / vo.bass - 1.0) < 0.25 && std::abs (rt / vo.treble - 1.0) < 0.3;
                ok = ok && good;
                report << MaxVerb::modeName (m) << " 1k " << String (r1, 2) << "s bass " << String (rb, 2) << "x (" << String (vo.bass, 2) << ") 8k "
                       << String (rt, 2) << "x (" << String (vo.treble, 2) << ")" << (good ? "" : " <-") << "; ";
            }
            check (ok, "Max Verb voicings match the measured references: " + report);
        }
        // 1c3. Max Verb Shimmer (the tail climbs an octave) and Gate (the steps cut the wet in rhythm)
        {
            const double vsr = 48000.0;
            auto render = [vsr] (MaxVerb::Settings st, std::function<float (int)> in, int n)
            {
                MaxVerb::Core core; core.set (st); core.prepare (vsr, 512);
                std::vector<float> l ((size_t) n), r ((size_t) n);
                for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = in (i);
                for (int p0 = 0; p0 < n; p0 += 512) { float* ch[2] = { l.data() + p0, r.data() + p0 }; core.process (ch, 2, jmin (512, n - p0)); }
                return l;
            };
            auto toneAt = [vsr] (const std::vector<float>& x, int from, int len, double f)
            {
                double re = 0, im = 0;
                for (int i = 0; i < len; ++i) { const double w = MathConstants<double>::twoPi * f * (from + i) / vsr; re += x[(size_t) (from + i)] * std::cos (w); im += x[(size_t) (from + i)] * std::sin (w); }
                return 10.0 * std::log10 (re * re + im * im + 1e-30);
            };
            MaxVerb::Settings st; st.mix = 1.0f; st.decay = 4.0f; st.size = 0.7f; st.predelayMs = 0; st.lowCut = 20; st.highCut = 20000; st.modDepth = 0.2f;
            auto burst = [vsr] (int i) { return i < (int) (vsr * 0.5) ? (float) (0.3 * std::sin (MathConstants<double>::twoPi * 440.0 * i / vsr)) : 0.0f; };
            const int n = (int) (vsr * 3);
            auto hall = st; hall.mode = MaxVerb::hall;
            auto shim = st; shim.mode = MaxVerb::shimmer;
            const auto a = render (hall, burst, n), b = render (shim, burst, n);
            const int from = (int) (vsr * 1.2), len = (int) (vsr * 0.8);
            const double octHall = toneAt (a, from, len, 880.0) - toneAt (a, from, len, 440.0), octShim = toneAt (b, from, len, 880.0) - toneAt (b, from, len, 440.0);
            float worst = 0; for (auto v : b) worst = jmax (worst, std::abs (v));
            check (octShim > octHall + 10.0 && std::isfinite (worst) && worst < 4.0f,
                   "Max Verb Shimmer: the octave in the tail " + String (octShim, 1) + " dB vs Hall " + String (octHall, 1) + " dB (peak " + String (worst, 2) + ")");
            // gate: levels on, off, on, off..., 1/16 at 120 BPM (125 ms a step), free clock
            auto gt = st; gt.mode = MaxVerb::hall; gt.decay = 6.0f; gt.gateOn = true; gt.gateStepBeats = 0.25f; gt.beatsPerSample = 2.0 / vsr;
            gt.gateLevels = { 1, 0, 1, 0, 1, 0, 1, 0 }; gt.gateAttackMs = 1.0f; gt.gateReleaseMs = 5.0f;
            Random rnd (3);
            const auto x = render (gt, [&rnd] (int) { return (rnd.nextFloat() - 0.5f) * 0.4f; }, (int) (vsr * 3));
            const int stepS = (int) (vsr * 0.125);
            double on = 0, off = 0;
            for (int k = 8; k < 22; ++k)
            {
                const int s0 = k * stepS + stepS / 4, s1 = k * stepS + stepS * 3 / 4;
                double e = 0; for (int i = s0; i < s1; ++i) e += (double) x[(size_t) i] * x[(size_t) i];
                (k % 2 == 0 ? on : off) += e;
            }
            const double depth = 10.0 * std::log10 ((on + 1e-30) / (off + 1e-30));
            check (depth > 30.0, "Max Verb Gate: on steps " + String (depth, 1) + " dB over off steps (1/16 at 120 BPM)");
        }
        // 1c1. peak files: made once, kept on disk, the same min / max as the samples at every level
        {
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_peaks.wav");
            const double psr = 44100.0; const int len = (int) psr * 20;
            AudioBuffer<float> b (2, len);
            Random rnd (7);
            for (int i = 0; i < len; ++i) { const float v = 0.8f * (float) std::sin (i * 0.013) * (float) std::sin (i * 0.00004) + 0.05f * (rnd.nextFloat() - 0.5f); b.setSample (0, i, v); b.setSample (1, i, -0.5f * v); }
            f.deleteFile();
            { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), psr, 2, 16, {}, 0)); if (w) w->writeFromAudioSampleBuffer (b, 0, len); }
            AudioFormatManager fm; fm.registerBasicFormats();
            const auto t0 = Time::getMillisecondCounterHiRes();
            auto pk = Peaks::Cache::get().makeNow (f, fm);
            const auto made = Time::getMillisecondCounterHiRes() - t0;
            float worst = 0; int checks = 0;
            if (pk != nullptr)
                for (double span : { 0.002, 0.02, 0.2, 2.0 })
                    for (double st = 0.37; st + span < 19.5; st += 3.1)
                        for (int c = 0; c < 2; ++c)
                        {
                            float mn, mx; pk->getMinMax (st, st + span, c, mn, mx);
                            const int a0 = (int) (st * psr), a1 = (int) ((st + span) * psr);
                            float tmn = 1, tmx = -1; for (int i = a0; i < a1; ++i) { tmn = jmin (tmn, b.getSample (c, i)); tmx = jmax (tmx, b.getSample (c, i)); }
                            // a peak level may reach a little outside the range (up to one peak), never less than the truth
                            worst = jmax (worst, jmax (0.0f, mn - tmn), jmax (0.0f, tmx - mx));
                            ++checks;
                        }
            const bool onDisk = Peaks::Cache::folder().findChildFiles (File::findFiles, false, "maxst_peaks-*.maxpeaks").size() > 0;
            // with a saved project: the peaks go into <project>/Peaks
            {
                auto pdir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_peakproj");
                pdir.deleteRecursively(); pdir.createDirectory();
                auto inside = pdir.getChildFile ("Audio").getChildFile ("take.wav");
                inside.getParentDirectory().createDirectory(); f.copyFileTo (inside);
                Peaks::Cache::get().setProjectFolder (pdir);
                auto pk2 = Peaks::Cache::get().makeNow (inside, fm);
                Peaks::Cache::get().setProjectFolder ({});
                const bool inProject = pdir.getChildFile ("Peaks").findChildFiles (File::findFiles, false, "take-*.maxpeaks").size() == 1;
                check (pk2 != nullptr && inProject, "Peak files of a saved project are kept in its own folder (Peaks): " + String (inProject ? "yes" : "no"));
                // housekeeping: a file no longer used by the project, then a deleted file, lose their peak files
                auto second = pdir.getChildFile ("Audio").getChildFile ("other.wav");
                f.copyFileTo (second);
                Peaks::Cache::get().setProjectFolder (pdir); Peaks::Cache::get().makeNow (second, fm); Peaks::Cache::get().setProjectFolder ({});
                auto peaksIn = [&] { return pdir.getChildFile ("Peaks").findChildFiles (File::findFiles, false, "*.maxpeaks").size(); };
                const int before = peaksIn();
                Peaks::Cache::get().tidyNow (pdir, StringArray { inside.getFullPathName() });      // only take.wav is used now
                const int afterUnused = peaksIn();
                inside.deleteFile();
                Peaks::Cache::get().tidyNow (pdir, {});
                const int afterDeleted = peaksIn();
                check (before == 2 && afterUnused == 1 && afterDeleted == 0,
                       "Waveform cache follows the files: " + String (before) + " -> " + String (afterUnused) + " (one no longer used) -> " + String (afterDeleted) + " (file deleted)");
            }
            check (pk != nullptr && worst < 0.002f && onDisk, "Peak files: 20 s stereo made in " + String (made, 0) + " ms, saved to disk " + String (onDisk ? "yes" : "no")
                   + ", " + String (checks) + " ranges cover the samples (worst " + String (worst, 4) + ")");
        }
        // 1c1b. Browser: relevance, synonyms, the chords of a MIDI file, a Drum Kit track
        {
            auto root = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_browser");
            root.deleteRecursively(); root.getChildFile ("Lofi Drums/Kicks").createDirectory();
            auto kick = root.getChildFile ("Lofi Drums/Kicks/Dusty Kick 01.wav");
            auto e1 = BrowserIndex::Index::makeEntry (kick, root);
            auto e2 = BrowserIndex::Index::makeEntry (root.getChildFile ("Lofi Drums/Snares/Snare Lofi.wav"), root);
            auto e3 = BrowserIndex::Index::makeEntry (root.getChildFile ("Piano/Grand C3.wav"), root);
            const auto q = BrowserIndex::queryWords ("lo-fi kick");
            const int s1 = BrowserIndex::score (e1, q), s2 = BrowserIndex::score (e2, q), s3 = BrowserIndex::score (e3, q);
            check (s1 > 0 && s2 == 0 && s3 == 0, "Browser search: \"lo-fi kick\" finds the kick in Lofi Drums (" + String (s1) + "), not the snare (" + String (s2) + ") or the piano (" + String (s3) + ")");
            // C - Am - F - G as block chords
            MidiMessageSequence seq; const int ch[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
            for (int c = 0; c < 4; ++c) for (int n : ch[c]) { seq.addEvent (MidiMessage::noteOn (1, n, (uint8) 100), c * 1920.0); seq.addEvent (MidiMessage::noteOff (1, n), c * 1920.0 + 1800.0); }
            MidiFile mf; mf.setTicksPerQuarterNote (480); mf.addTrack (seq);
            auto mid = root.getChildFile ("prog.mid");
            { FileOutputStream os (mid); mf.writeTo (os); }
            auto chords = BrowserIndex::midiChords (mid);
            check (chords.startsWith ("C") && chords.contains ("Am") && chords.contains ("F") && chords.contains ("G"), "Browser: the chords of a MIDI file: " + chords);
            // a Drum Kit track from three sounds: one per key from C1
            Array<File> kit;
            for (int i = 0; i < 3; ++i)
            {
                auto f = root.getChildFile ("hit" + String (i) + ".wav");
                AudioBuffer<float> b (1, 4800); for (int k = 0; k < 4800; ++k) b.setSample (0, k, 0.5f * std::exp (-k / 600.0f) * (float) std::sin (k * 0.05 * (i + 1)));
                { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 48000.0, 1, 16, {}, 0)); if (w) w->writeFromAudioSampleBuffer (b, 0, 4800); }
                kit.add (f);
            }
            auto& edit = project.getEdit();
            int sounds = 0, firstKey = -1; bool hasSampler = false;
            if (auto t = SamplerTracks::makeKit (edit, kit))
            {
                if (auto s = t->pluginList.findFirstPluginOfType<te::SamplerPlugin>())
                { hasSampler = true; sounds = s->getNumSounds(); firstKey = s->getKeyNote (0); }
                edit.deleteTrack (t);
            }
            check (hasSampler && sounds == 3 && firstKey == 36, "Browser: Drum Kit track from 3 sounds: " + String (sounds) + " sounds, first on key " + String (firstKey));
            root.deleteRecursively();
        }
        // 1c1c. Chord Pads: the voicing, the key's chords, a pad plays its chord and lets it go
        {
            auto am = ChordPad::voice (9, ChordPad::sets()[0][1], 60);
            const bool voiced = am.size() == 3 && am[0] == 57 && am[1] == 60 && am[2] == 64;
            const bool keyOk = ChordPad::inKey (9, ChordPad::sets()[0][1], 0, false) && ! ChordPad::inKey (1, ChordPad::sets()[0][0], 0, false)
                            && ChordPad::inKey (7, ChordPad::sets()[1][2], 0, false);
            ChordPad::Keyboard kb (project);
            int ons = 0, offs = 0; kb.onMidi = [&] (const MidiMessage& m) { if (m.isNoteOn()) ++ons; else if (m.isNoteOff()) ++offs; };
            kb.set = 1; kb.pressPad (7, 2);                       // G7
            const int held = kb.soundingNotes().size();
            kb.releasePad();
            check (voiced && keyOk && held == 4 && ons == 4 && offs == 4 && kb.soundingNotes().isEmpty(),
                   "Chord Pads: Am voiced " + String (am[0]) + " " + String (am[1]) + " " + String (am[2]) + ", key chords " + String (keyOk ? "ok" : "wrong")
                   + ", G7 pad: " + String (held) + " notes, " + String (ons) + " on / " + String (offs) + " off");
        }
        // 1c1d. Max Remix FX: untouched when idle, gate, reverse plays backwards, tape stop slows to silence
        {
            const double rsr = 48000.0; const int len = 48000;
            auto run = [&] (RemixFX::Settings st, std::vector<float>& sig, double bpm = 120.0)
            {
                RemixFX::Core c; c.prepare (rsr); c.set (st);
                std::vector<float> l = sig, r = sig;
                for (int pos = 0; pos < len; pos += 480)
                {
                    float* ch[2] = { l.data() + pos, r.data() + pos };
                    c.process (ch, 2, 480, bpm, pos / rsr * bpm / 60.0);
                }
                return l;
            };
            std::vector<float> ramp ((size_t) len);
            for (int i = 0; i < len; ++i) ramp[(size_t) i] = 0.5f * (float) std::sin (MathConstants<double>::twoPi * 220.0 * i / rsr);
            RemixFX::Settings idle;
            auto o = run (idle, ramp);
            float worst = 0; for (int i = 0; i < len; ++i) worst = jmax (worst, std::abs (o[(size_t) i] - ramp[(size_t) i]));
            // gate 1/16 at 120 bpm, every other step: the closed steps are quiet
            RemixFX::Settings gs; gs.gateOn = true; gs.gateSteps = 0x5555; gs.gateRate = 1;
            o = run (gs, ramp);
            auto rmsOf = [&] (int a, int b) { double e = 0; for (int i = a; i < b; ++i) e += (double) o[(size_t) i] * o[(size_t) i]; return std::sqrt (e / jmax (1, b - a)); };
            const int step = (int) (rsr * 0.125);                 // a 1/16 at 120 bpm
            const double openR = rmsOf (step * 4 + 600, step * 5 - 1600), closedR = rmsOf (step * 5 + 1200, step * 6 - 200);
            // reverse a rising ramp: the output goes down while it is held
            std::vector<float> rise ((size_t) len); for (int i = 0; i < len; ++i) rise[(size_t) i] = (float) i / len;
            RemixFX::Settings rs; rs.pads[RemixFX::reverse] = true; rs.sync = 1;
            o = run (rs, rise);
            const bool backwards = o[(size_t) 30000] > o[(size_t) 31000] && o[(size_t) 31000] > o[(size_t) 32000];
            // tape stop: after one beat it has stopped (silent)
            RemixFX::Settings ts; ts.pads[RemixFX::tapeStop] = true; ts.sync = 1;
            o = run (ts, ramp);
            const double endR = rmsOf (25000, 30000), startR = rmsOf (200, 3000);
            check (worst < 1.0e-6f && closedR < openR * 0.15 && backwards && endR < startR * 0.2,
                   "Max Remix FX: idle = dry (" + String (worst, 7) + "), gate open " + String (openR, 3) + " / closed " + String (closedR, 4)
                   + ", reverse " + String (backwards ? "backwards" : "WRONG") + ", tape stop " + String (startR, 3) + " -> " + String (endR, 4));
        }
        // 1c1e. Max Sampler: root from the name, a key an octave up plays an octave up, release ends the note, slices
        {
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_samp/Tone A3.wav");
            f.getParentDirectory().createDirectory();
            const double fsr = 44100.0; const int flen = 44100;
            {
                AudioBuffer<float> b (1, flen);
                for (int i = 0; i < flen; ++i) b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * 220.0 * i / fsr));
                WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), fsr, 1, 16, {}, 0));
                if (w) w->writeFromAudioSampleBuffer (b, 0, flen);
            }
            const int root = MaxSamp::rootFromName (f.getFileNameWithoutExtension());
            MaxSamp::Engine en; en.prepare (48000.0);
            en.setSound (0, MaxSamp::load (f));
            MaxSamp::Settings st; st.mode = MaxSamp::chromatic; st.layers[0].root = root; st.layers[0].release = 20; st.layers[0].attack = 0;
            en.set (st);
            en.noteOn (root + 12, 1.0f);
            std::vector<float> l (9600, 0.0f), r (9600, 0.0f);
            en.render (l.data(), r.data(), 9600, 0.0);
            int zc = 0; for (int i = 2400; i < 9600; ++i) if ((l[(size_t) i - 1] < 0) != (l[(size_t) i] < 0)) ++zc;
            const double hz = zc / 2.0 / (7200.0 / 48000.0);
            en.noteOff (root + 12);
            std::vector<float> l2 (9600, 0.0f), r2 (9600, 0.0f);
            en.render (l2.data(), r2.data(), 9600, 0.2);
            const bool ended = en.activeVoices() == 0;
            // slice: C1 = the first sixteenth of the sound, D1 = the third
            MaxSamp::Settings ss = st; ss.mode = MaxSamp::slice; en.set (ss);
            en.noteOn (38, 1.0f);
            std::vector<float> l3 (64, 0.0f), r3 (64, 0.0f);
            en.render (l3.data(), r3.data(), 16, 0.0);
            const float ph = en.playhead (0);
            check (root == 69 && std::abs (hz - 440.0) < 8.0 && ended && ph > 0.124f && ph < 0.13f,
                   "Max Sampler: root " + String (root) + " (69), a key an octave up plays " + String (hz, 1) + " Hz (440), release "
                   + String (ended ? "ends the note" : "HANGS") + ", slice D1 starts at " + String (ph, 3) + " (0.125)");
            // Voices: 2 = at most two at once (the oldest gives way); 1 with glide = one voice that glides
            {
                MaxSamp::Settings vs = st; vs.voices = 2; vs.mode = MaxSamp::chromatic; en.set (vs);
                en.allOff(); std::vector<float> z1 (48000, 0.0f), z2 (48000, 0.0f); en.render (z1.data(), z2.data(), 48000, 0.0);
                en.noteOn (60, 1.0f); en.noteOn (64, 1.0f); en.noteOn (67, 1.0f);
                std::vector<float> a1 (64, 0.0f), a2 (64, 0.0f); en.render (a1.data(), a2.data(), 64, 0.0);
                const int two = en.activeVoices();
                vs.voices = 1; vs.glideMs = 40.0f; en.set (vs);
                en.allOff(); en.render (z1.data(), z2.data(), 48000, 0.0);
                en.noteOn (60, 1.0f); en.render (a1.data(), a2.data(), 64, 0.0); en.noteOn (72, 1.0f); en.render (a1.data(), a2.data(), 64, 0.0);
                const int one = en.activeVoices();
                check (two == 2 && one == 1, "Max Sampler voices: limit 2 -> " + String (two) + " playing, mono glide -> " + String (one));
            }
            f.getParentDirectory().deleteRecursively();
        }
        // 1c2. Max Compressor: the static curve, the characters' speed, mono / stereo, no colour in Clean
        {
            const double csr = 48000.0;
            auto runComp = [csr] (MagicComp::Settings st, std::function<float (int)> sig, int len, std::vector<float>& out, int nch = 2)
            {
                MagicComp::Core c; c.set (st); c.prepare (csr);
                out.assign ((size_t) len, 0.0f);
                std::vector<float> l ((size_t) len), r ((size_t) len);
                for (int i = 0; i < len; ++i) l[(size_t) i] = r[(size_t) i] = sig (i);
                for (int pos = 0; pos < len; pos += 256)
                {
                    const int n = jmin (256, len - pos);
                    float* ch[2] = { l.data() + pos, nch > 1 ? r.data() + pos : nullptr };
                    c.process (ch, nch, n);
                }
                out = l;
            };
            auto rmsDb = [] (const std::vector<float>& v, int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) v[(size_t) i] * v[(size_t) i]; return 10.0 * std::log10 (s / jmax (1, b - a) + 1e-30); };
            auto sine = [csr] (float db) { const float a = Decibels::decibelsToGain (db); return [a, csr] (int i) { return a * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * i / csr); }; };
            // Clean, hard knee, ratio 4, amount 0.5 (threshold -18): a -6 dBFS sine (peak) comes out 9 dB lower
            MagicComp::Settings st; st.character = MagicComp::clean; st.amount = 0.5f; st.ratioMode = 3; st.softKnee = false; st.autoMakeup = false; st.scHz = 0;
            std::vector<float> o; const int len = (int) csr * 3;
            runComp (st, sine (-6.0f), len, o);
            const double drop = (-6.0 - 3.01) - rmsDb (o, len - 24000, len);
            check (std::abs (drop - 9.0) < 0.8, "Max Compressor static curve: -6 dBFS over -18 dB at 4:1 pulls " + String (drop, 2) + " dB (9.0 expected)");
            // amount 0 = no change
            {
                auto s0 = st; s0.amount = 0.0f; s0.character = MagicComp::clean;
                runComp (s0, sine (-12.0f), 24000, o);
                float worst = 0; auto sg = sine (-12.0f);
                for (int i = 0; i < 24000; ++i) worst = jmax (worst, std::abs (o[(size_t) i] - sg (i)));
                check (worst < 1.0e-4f, "Max Compressor Amount 0 = the dry signal (" + String (worst, 7) + ")");
            }
            // speed: the time to 2/3 of the reduction after a 20 dB step, per character
            String speeds; bool order = true; double last = 0;
            for (int c : { MagicComp::fet, MagicComp::clean, MagicComp::opto, MagicComp::tube })
            {
                auto s2 = st; s2.character = c; s2.softKnee = true; s2.amount = 0.6f;
                auto step = [csr] (int i) { return (i < (int) csr ? 0.03f : 0.3f) * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * i / csr); };
                runComp (s2, step, (int) csr * 3, o);
                // envelope after the step
                std::vector<float> env; for (int b = (int) csr; b < (int) csr * 3; b += 48) { float m = 0; for (int i = b; i < b + 48; ++i) m = jmax (m, std::abs (o[(size_t) i])); env.push_back (m); }
                const float top = env.front(), fin = env.back(), target = top - (top - fin) * 0.667f;
                int k = 0; while (k < (int) env.size() && env[(size_t) k] > target) ++k;
                const double ms = k * 1.0;
                speeds << MagicComp::charName (c) << " " << String (ms, 0) << " ms  ";
                if (c != MagicComp::fet && ms < last * 0.9) order = false;
                last = ms;
            }
            check (order, "Max Compressor attack (2/3 of the reduction): " + speeds);
            // Tube adds a second harmonic, Clean none
            {
                auto h2 = [&] (int c)
                {
                    auto s3 = st; s3.character = c; s3.amount = 0.8f; s3.softKnee = true;
                    runComp (s3, sine (-3.0f), (int) csr * 2, o);
                    double re1 = 0, im1 = 0, re2 = 0, im2 = 0;
                    for (int i = (int) csr; i < (int) csr * 2; ++i)
                    {
                        const double ph = MathConstants<double>::twoPi * 1000.0 * i / csr;
                        re1 += o[(size_t) i] * std::cos (ph); im1 += o[(size_t) i] * std::sin (ph);
                        re2 += o[(size_t) i] * std::cos (2 * ph); im2 += o[(size_t) i] * std::sin (2 * ph);
                    }
                    return 10.0 * std::log10 ((re2 * re2 + im2 * im2) / (re1 * re1 + im1 * im1 + 1e-30) + 1e-30);
                };
                const double tube = h2 (MagicComp::tube), clean = h2 (MagicComp::clean);
                check (tube > -70.0 && tube < -30.0 && clean < -90.0, "Max Compressor colour: Tube h2 " + String (tube, 1) + " dB, Clean h2 " + String (clean, 1) + " dB");
            }
            // mono in: one channel, the same reduction
            {
                runComp (st, sine (-6.0f), len, o, 1);
                const double dropM = (-6.0 - 3.01) - rmsDb (o, len - 24000, len);
                check (std::abs (dropM - drop) < 0.1, "Max Compressor on a mono track: " + String (dropM, 2) + " dB (stereo " + String (drop, 2) + ")");
            }
        }
        // 1d. Plugin Lab: a plugin measured (through the test gain plugin): every file written, the impulse is there
        {
            BridgedVST3Format fmt;
            OwnedArray<PluginDescription> found;
            fmt.findAllTypesForFile (found, "test:gain");
            bool ok = false; String what = "no test plugin";
            if (! found.isEmpty())
            {
                auto lab = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxlab_test");
                lab.deleteRecursively(); lab.createDirectory();
                setenv ("MAXSTUDIO_LAB", lab.getFullPathName().toRawUTF8(), 1);
                what = PluginLab::measure (project.engine, *found[0], {}, {});
                unsetenv ("MAXSTUDIO_LAB");
                auto d = lab.getChildFile (PluginLab::safeName (found[0]->name)).getChildFile ("default");
                AudioFormatManager fm; fm.registerBasicFormats();
                float peak = 0; int64 len = 0;
                if (std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (d.getChildFile ("ir.wav"))); rd != nullptr)
                {
                    len = rd->lengthInSamples;
                    AudioBuffer<float> b (2, (int) jmin ((int64) 4800, len)); rd->read (&b, 0, b.getNumSamples(), 0, true, true);
                    peak = b.getMagnitude (0, 0, b.getNumSamples());
                }
                ok = d.getChildFile ("sweep.wav").existsAsFile() && d.getChildFile ("burst.wav").existsAsFile() && d.getChildFile ("ir_left.wav").existsAsFile()
                  && len > 48000 * 11 && peak > 0.05f;
                what << ", impulse peak " << String (peak, 3);
            }
            check (ok, "Plugin Lab measures a plugin (" + what + ")");
        }
        // 1b. one switch bypasses every effect and puts back only the ones that were on
        {
            std::optional<PluginChoice> eq;
            for (auto& c : PluginChoice::all (project.engine, false)) if (c.name == "MS EQ") eq = c;
            auto& ml = e.getMasterPluginList();
            if (eq) for (int slot = 1; slot <= 3; ++slot) TrackHelpers::addPluginToTrack (e, nullptr, *eq, slot, false);
            Array<te::Plugin*> eqs;
            for (auto p : ml.getPlugins()) if (p->getName().contains ("Equaliser")) eqs.add (p);
            bool ok = eqs.size() >= 3;
            if (ok)
            {
                eqs[1]->setEnabled (false);                       // one the user had switched off
                TrackHelpers::toggleAllFx (ml, e);
                bool allOff = TrackHelpers::allFxBypassed (ml);
                for (auto* p : eqs) allOff = allOff && ! p->isEnabled();
                TrackHelpers::toggleAllFx (ml, e);
                ok = allOff && eqs[0]->isEnabled() && ! eqs[1]->isEnabled() && eqs[2]->isEnabled() && ! TrackHelpers::allFxBypassed (ml);
            }
            check (ok, "Bypass all effects: all off, then back on - the one switched off by hand stays off");
            for (int i = ml.size(); --i >= 0;)
                if (auto p = ml[i]; p != nullptr && p->getName().contains ("Equaliser")) p->deleteFromParent();
        }
        // 2. glue: two MIDI clips -> one, notes kept
        {
            te::AudioTrack* kick = nullptr;
            for (auto t : te::getAudioTracks (e)) if (t->getName() == "Kick") kick = t;
            int notes = 0, clipsBefore = 0;
            if (kick != nullptr)
            {
                project.getSelection().deselectAll();
                for (auto c : kick->getClips()) if (auto m = dynamic_cast<te::MidiClip*> (c)) { notes += m->getSequence().getNumNotes(); project.getSelection().addToSelection (c); ++clipsBefore; }
                glueSelected();
                int after = 0; for (auto c : kick->getClips()) if (auto m = dynamic_cast<te::MidiClip*> (c)) after += m->getSequence().getNumNotes();
                check (clipsBefore >= 2 && kick->getClips().size() == 1 && after == notes, "glue MIDI clips (" + String (clipsBefore) + " -> " + String (kick->getClips().size()) + ")");
            }
            else check (false, "demo Kick track");
        }
        // 3. P: the selected clip becomes the cycle
        {
            te::Clip* c = nullptr;
            for (auto t : te::getAudioTracks (e)) if (t->getName() == "Synth" && ! t->getClips().isEmpty()) c = t->getClips().getFirst();
            if (c != nullptr) { project.getSelection().selectOnly (c); cycleToSelection(); }
            auto& tr = e.getTransport();
            check (c != nullptr && tr.looping.get() && std::abs (tr.getLoopRange().getStart().inSeconds() - c->getPosition().getStart().inSeconds()) < 0.01
                   && std::abs (tr.getLoopRange().getEnd().inSeconds() - c->getPosition().getEnd().inSeconds()) < 0.01, "cycle to the selected clip");
        }
        // 4. AI: song form on the arranger, beat into the Step Rack
        {
            auto msg = AI::Song::applyForm (e, 1);
            check (Arranger::list (e, false).isValid() && Arranger::list (e, false).getNumChildren() >= 5, "AI song form: " + msg);
            Random rnd (7);
            auto beat = AI::Gen::drumBeat (project.getPatterns(), 0, rnd);
            check (beat.startsWith ("AI beat: Trap"), "AI drum beat");
        }
        // typed values: +3 / -3 change, =-6 sets
        {
            auto a = UI::parseValueEdit ("+3", 0.0, -100, 6), b = UI::parseValueEdit ("-6", -2.0, -100, 6), c = UI::parseValueEdit ("=-6", 0.0, -100, 6);
            check (a && *a == 3.0 && b && *b == -8.0 && c && *c == -6.0, "typed values (+3, -6, =-6)");
        }
        // arrows: Right = the next clip on the track
        {
            te::AudioTrack* clap = nullptr;
            for (auto t : te::getAudioTracks (e)) if (t->getName() == "Clap") clap = t;
            auto clips = sortedClips (clap);
            bool ok = false;
            if (clips.size() >= 2)
            {
                selectClip (clips[0]);
                stepClip (1);
                auto sel = project.getSelection().getItemsOfType<te::Clip>();
                ok = sel.size() == 1 && sel.getFirst() == clips[1];
            }
            check (ok, "Right arrow selects the next clip");
        }
        // 5. crossfade between two separate files placed end to end
        {
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxstudio_selftest");
            dir.createDirectory();
            auto writeTone = [] (const File& f, double hz)
            {
                f.deleteFile();
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                AudioBuffer<float> b (1, 88200);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * hz * i / 44100.0));
                if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            };
            auto f1 = dir.getChildFile ("a.wav"), f2 = dir.getChildFile ("b.wav");
            writeTone (f1, 220); writeTone (f2, 330);
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            auto c1 = t->insertWaveClip ("a", f1, { { te::TimePosition(), te::TimeDuration::fromSeconds (2.0) }, {} }, false);
            auto c2 = t->insertWaveClip ("b", f2, { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (2.0) }, {} }, false);
            bool done = c1 != nullptr && c2 != nullptr;
            if (done) ClipView::crossfade (*c1, *c2, c1->getPosition(), c2->getPosition(), 0.2);
            auto overlap = c1->getPosition().getEnd().inSeconds() - c2->getPosition().getStart().inSeconds();
            check (done && c1->getFadeOut().inSeconds() > 0.001 && c2->getFadeIn().inSeconds() > 0.001,
                   "crossfade between two files (overlap " + String (overlap, 3) + " s, fades " + String (c1->getFadeOut().inSeconds(), 3) + " s)");
            t->state.getParent().removeChild (t->state, nullptr);
        }
        // 6. render the first 4 seconds to a file that is not silent
        {
            te::Renderer::Parameters p (e);
            p.destFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxstudio_selftest.wav");
            p.destFile.deleteFile();
            p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
            p.bitDepth = 24; p.sampleRateForAudio = 44100;
            p.time = { te::TimePosition(), te::TimePosition::fromSeconds (4.0) };
            juce::BigInteger all; for (int i = 0; i < te::getAllTracks (e).size(); ++i) all.setBit (i);
            p.tracksToDo = all;
            String err;
            auto out = RenderView::render (p, err);
            check (out.existsAsFile() && out.getSize() > 10000, "render 4 s (" + (err.isNotEmpty() ? err : String (out.getSize() / 1024) + " KB") + ")");
        }
        // item stretch (Option + drag the end, as in Reaper): a 2 s 1 kHz tone stretched to 4 s must stay 1 kHz and last 4 s
        {
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_stretch"); dir.createDirectory();
            auto f = dir.getChildFile ("tone.wav"); f.deleteFile();
            {
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                AudioBuffer<float> b (1, 88200);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * i / 44100.0));
                if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            auto c = t->insertWaveClip ("tone", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (2.0) }, {} }, false);
            String info = "no clip";
            bool ok = false;
            if (c != nullptr)
            {
                ClipView::stretchTo (*c, 4.0);
                te::Renderer::Parameters p (e);
                p.destFile = dir.getChildFile ("stretched.wav"); p.destFile.deleteFile();
                p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                p.bitDepth = 24; p.sampleRateForAudio = 44100;
                p.time = { te::TimePosition(), te::TimePosition::fromSeconds (5.0) };
                juce::BigInteger only; only.setBit (te::getAllTracks (e).indexOf (t.get()));
                p.tracksToDo = only;
                String err;
                auto out = RenderView::render (p, err);
                AudioFormatManager fm; fm.registerBasicFormats();
                std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (out));
                double hz = 0, rmsLate = 0, rmsAfter = 0;
                if (r != nullptr)
                {
                    AudioBuffer<float> b (1, (int) r->lengthInSamples);
                    r->read (&b, 0, b.getNumSamples(), 0, true, false);
                    auto sr = r->sampleRate;
                    auto zc = [&] (double a, double z) { int n = 0; for (int i = (int) (a * sr) + 1; i < (int) (z * sr) && i < b.getNumSamples(); ++i) if (b.getSample (0, i - 1) < 0 && b.getSample (0, i) >= 0) ++n; return n / (z - a); };
                    auto rms = [&] (double a, double z) { double q = 0; int n = 0; for (int i = (int) (a * sr); i < (int) (z * sr) && i < b.getNumSamples(); ++i) { q += b.getSample (0, i) * b.getSample (0, i); ++n; } return std::sqrt (q / jmax (1, n)); };
                    hz = zc (1.0, 3.0);
                    rmsLate = rms (3.4, 3.8);
                    rmsAfter = rms (4.3, 4.9);
                }
                ok = std::abs (hz - 1000.0) < 15.0 && rmsLate > 0.1 && rmsAfter < 0.01;
                info = String (hz, 1) + " Hz, sound at 3.4-3.8 s " + String (rmsLate, 2) + ", after 4.3 s " + String (rmsAfter, 3)
                     + (err.isNotEmpty() ? " (" + err + ")" : String());
            }
            check (ok, "item stretch 2 s -> 4 s keeps the pitch (" + info + ")");
            // with an offset: source = 0.5 s silence, 0.5 s tone, 1 s silence; the clip starts at the tone (offset 0.5 s).
            // Stretched x2 it must still start with the tone, now 1 s long
            if (c != nullptr)
            {
                auto f2 = dir.getChildFile ("burst.wav"); f2.deleteFile();
                {
                    WavAudioFormat wav;
                    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f2), 44100, 1, 16, {}, 0));
                    AudioBuffer<float> b (1, 88200); b.clear();
                    for (int i = 22050; i < 44100; ++i) b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * i / 44100.0));
                    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
                c->removeFromParent();
                auto c2 = t->insertWaveClip ("burst", f2, { { te::TimePosition(), te::TimeDuration::fromSeconds (1.5) }, te::TimeDuration::fromSeconds (0.5) }, false);
                double a = 0, b2 = 0;
                if (c2 != nullptr)
                {
                    ClipView::stretchTo (*c2, 3.0);
                    te::Renderer::Parameters p (e);
                    p.destFile = dir.getChildFile ("burst_st.wav"); p.destFile.deleteFile();
                    p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                    p.bitDepth = 24; p.sampleRateForAudio = 44100;
                    p.time = { te::TimePosition(), te::TimePosition::fromSeconds (3.0) };
                    juce::BigInteger only; only.setBit (te::getAllTracks (e).indexOf (t.get()));
                    p.tracksToDo = only;
                    String err;
                    auto out = RenderView::render (p, err);
                    AudioFormatManager fm; fm.registerBasicFormats();
                    if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (out) })
                    {
                        AudioBuffer<float> bb (1, (int) r->lengthInSamples);
                        r->read (&bb, 0, bb.getNumSamples(), 0, true, false);
                        auto rms = [&] (double x, double z) { double q = 0; int n = 0; for (int i = (int) (x * 44100); i < (int) (z * 44100) && i < bb.getNumSamples(); ++i) { q += bb.getSample (0, i) * bb.getSample (0, i); ++n; } return std::sqrt (q / jmax (1, n)); };
                        a = jmin (rms (0.05, 0.45), rms (0.55, 0.9)); b2 = rms (1.4, 2.8);
                    }
                }
                check (a > 0.1 && b2 < 0.03, "item stretch keeps the clip's start in the audio (tone " + String (a, 2) + " for 1 s, then " + String (b2, 3) + ")");
            }
            t->state.getParent().removeChild (t->state, nullptr);
        }
        // track colours: by type from the curated palette, no random hues; same category = same colour;
        // palette edits persist; Re-colour Tracks by Type is undoable
        {
            struct F { const char* file; const char* colour; };
            const F files[] = { { "Kick_01", "Crimson" }, { "SNARE tight", "Crimson" }, { "hihat closed", "Teal" }, { "808 long", "Violet" },
                                { "Lead Vox comp", "Pink" }, { "piano chords", "Blue" }, { "acoustic gtr", "Green" }, { "take_17", "" } };
            bool ok = true; String got;
            // (the test is about "By type" with the default palette, whatever this Mac's settings say)
            auto savedMode = Settings::get().getValue ("colour.newTrack"), savedPreset = Settings::get().getValue ("colour.preset"),
                 savedCustom = Settings::get().getValue ("palette.custom");
            Settings::get().removeValue ("colour.newTrack"); Settings::get().removeValue ("colour.preset"); Settings::get().removeValue ("palette.custom");
            auto pal = TrackPalette::swatches();
            for (int i = 0; i < 8; ++i)
            {
                auto c = TrackPalette::forNewTrack (files[i].file, i);
                // (not recognised: any vivid palette colour, never a grey)
                // (not recognised: a deep colour from the colour panel's bottom row: saturation 0.8, brightness 0.6)
                bool good = String (files[i].colour).isEmpty() ? (std::abs (c.getSaturation() - 0.8f) < 0.02f && std::abs (c.getBrightness() - 0.6f) < 0.02f)
                                                               : c == TrackPalette::named (files[i].colour);
                ok = ok && good;
                got << files[i].file << "=" << (pal.contains (c) ? TrackPalette::names()[pal.indexOf (c)] : c.toDisplayString (false)) << " ";
            }
            // palette edit persists, reset puts the preset back
            TrackPalette::setSwatch (14, Colour (0xff123456));
            bool editOk = TrackPalette::swatches()[14] == Colour (0xff123456);
            TrackPalette::setSwatch (14, std::nullopt);
            editOk = editOk && TrackPalette::swatches()[14] == TrackPalette::preset (Settings::get().getIntValue ("colour.preset", 4))[14]
                     && Settings::get().getValue ("palette.custom").isEmpty();
            // re-colour by type, then undo
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            t->setName ("Bass DI");
            t->setColour (Colour (0xff00ff00));
            e.getUndoManager().beginNewTransaction();
            TrackHelpers::recolourByType (e);
            bool rec = t->getColour() == TrackPalette::named ("Violet");
            e.getUndoManager().undo();
            bool undone = t->getColour() == Colour (0xff00ff00);
            t->state.getParent().removeChild (t->state, nullptr);
            for (auto [k, v] : { std::pair<const char*, String> { "colour.newTrack", savedMode }, { "colour.preset", savedPreset }, { "palette.custom", savedCustom } })
                if (v.isNotEmpty()) Settings::get().setValue (k, v);
            check (ok && editOk && rec && undone, "track colours by type (" + got.trimEnd() + "), palette edit "
                                                  + String (editOk ? "persists" : "FAILS") + ", re-colour by type " + String (rec ? "works" : "FAILS")
                                                  + " and undoes " + String (undone ? "yes" : "NO"));
        }
        // Export MIDI, track templates, Find Track, Bounce in Place
        {
            auto tracks = te::getAudioTracks (e);
            String info; bool ok = tracks.size() >= 2;
            if (ok)
            {
                // MIDI: a clip with 3 notes -> a standard MIDI file with those notes at the right beats
                auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                t->setName ("MidiExportTest");
                auto mc = dynamic_cast<te::MidiClip*> (t->insertMIDIClip ({ e.tempoSequence.toTime (te::BeatPosition::fromBeats (4.0)),
                                                                             e.tempoSequence.toTime (te::BeatPosition::fromBeats (8.0)) }, nullptr).get());
                if (mc != nullptr)
                    for (int k = 0; k < 3; ++k) mc->getSequence().addNote (60 + k, te::BeatPosition::fromBeats (k), te::BeatDuration::fromBeats (0.5), 100, 0, nullptr);
                project.getSelection().selectOnly (mc);
                auto mid = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_export.mid");
                bool wrote = writeMidiFile (mid, true);
                MidiFile back; int notes = 0; double firstBeat = -1;
                if (FileInputStream in (mid); in.openedOk() && back.readFrom (in))
                    for (int tr = 0; tr < back.getNumTracks(); ++tr)
                        for (auto* ev : *back.getTrack (tr))
                            if (ev->message.isNoteOn()) { if (firstBeat < 0) firstBeat = ev->message.getTimeStamp() / back.getTimeFormat(); ++notes; }
                bool midiOk = wrote && notes == 3 && std::abs (firstBeat - 4.0) < 0.001;
                info << "MIDI " << notes << " notes from beat " << String (firstBeat, 2);

                // track template: save the track (with an EQ plugin), insert it again -> same plugins, no clips
                auto tf = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_test.maxtrack");
                auto src = tracks.getFirst();
                bool saved = saveTrackTemplateTo (*src, tf);
                project.selectTrack (src);
                auto* copy = insertTrackTemplate (tf);
                bool tplOk = saved && copy != nullptr && copy->getName() == src->getName() && copy->itemID != src->itemID
                             && copy->pluginList.size() == src->pluginList.size()
                             && dynamic_cast<te::ClipTrack*> (copy) != nullptr && dynamic_cast<te::ClipTrack*> (copy)->getClips().isEmpty();
                info << ", template " << (tplOk ? "ok" : "FAILS");

                // find: the test track by part of its name
                project.selectTrack (nullptr);
                bool findOk = findTrackNamed ("midiexport") == t.get();
                info << ", find " << (findOk ? "ok" : "FAILS");

                // bounce: an audio clip with a tone -> new audio track with the tone, original muted, undo restores
                auto bf = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_bounce_src.wav"); bf.deleteFile();
                {
                    WavAudioFormat wav;
                    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (bf), 44100, 1, 16, {}, 0));
                    AudioBuffer<float> b (1, 44100); for (int i = 0; i < 44100; ++i) b.setSample (0, i, 0.4f * (float) std::sin (MathConstants<double>::twoPi * 330.0 * i / 44100.0));
                    if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
                auto at = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                at->setName ("BounceSrc");
                auto wc = at->insertWaveClip ("tone", bf, { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (1.0) }, {} }, false);
                project.getSelection().selectOnly (wc.get());
                e.getUndoManager().beginNewTransaction();
                auto* bt = bounceInPlace();
                bool bOk = false;
                if (auto bat = dynamic_cast<te::AudioTrack*> (bt))
                    if (auto c = bat->getClips().getFirst())
                        if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                        {
                            AudioFormatManager fm; fm.registerBasicFormats();
                            float peak = 0;
                            if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (w->getOriginalFile()) })
                            {
                                AudioBuffer<float> rb ((int) r->numChannels, (int) r->lengthInSamples);
                                r->read (&rb, 0, rb.getNumSamples(), 0, true, true);
                                peak = rb.getMagnitude (0, 0, rb.getNumSamples());
                            }
                            // (2026-11-14) the bounced clip is muted, the source track itself stays on
                            bOk = std::abs (c->getPosition().getStart().inSeconds() - 2.0) < 0.01 && peak > 0.2f && wc->isMuted() && ! at->isMuted (false);
                            info << ", bounce peak " << String (peak, 2);
                        }
                e.getUndoManager().undo();
                bool undone = ! wc->isMuted();
                info << (undone ? " (undo ok)" : " (UNDO FAILS)");
                for (auto* x : { (te::Track*) t.get(), copy, (te::Track*) at.get() })
                    if (x != nullptr) x->state.getParent().removeChild (x->state, nullptr);
                ok = midiOk && tplOk && findOk && bOk && undone;
                // collect: a clip using a file outside the (saved) project folder -> copied into Audio, clip follows
                {
                    auto pdir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_collect"); pdir.deleteRecursively(); pdir.createDirectory();
                    auto oldFile = project.getFile();
                    auto pfile = pdir.getChildFile ("Collect.maxs");
                    bool collOk = false;
                    if (project.saveAs (pfile))
                    {
                        auto ct = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                        auto c = dynamic_cast<te::WaveAudioClip*> (ct->insertWaveClip ("ext", bf, { { te::TimePosition(), te::TimeDuration::fromSeconds (1.0) }, {} }, false).get());
                        auto n = collectMedia();
                        collOk = n >= 1 && c != nullptr && c->getOriginalFile().isAChildOf (pdir) && c->getOriginalFile().existsAsFile();
                        info << ", collect " << n << (collOk ? " ok" : " FAILS");
                        ct->state.getParent().removeChild (ct->state, nullptr);
                    }
                    else info << ", collect: save failed";
                    ok = ok && collOk;
                    ignoreUnused (oldFile);
                }
                // locators: Cut Section / Insert Silence move later clips; bars, markers and the song end move the playhead
                {
                    auto st = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    auto c = st->insertWaveClip ("late", bf, { { te::TimePosition::fromSeconds (6.0), te::TimeDuration::fromSeconds (1.0) }, {} }, false);
                    auto& trn = e.getTransport();
                    auto oldLoop = trn.getLoopRange();
                    trn.setLoopRange ({ te::TimePosition::fromSeconds (2.0), te::TimePosition::fromSeconds (3.0) });
                    sectionEdit (true);
                    bool cutOk = c != nullptr && std::abs (c->getPosition().getStart().inSeconds() - 5.0) < 0.001;
                    sectionEdit (false);
                    bool insOk = c != nullptr && std::abs (c->getPosition().getStart().inSeconds() - 6.0) < 0.001;
                    trn.setLoopRange (oldLoop);
                    auto endOk = songEnd().inSeconds() >= 7.0 - 0.001;
                    trn.setPosition (te::TimePosition());
                    moveBars (1);
                    auto bar = e.tempoSequence.toTime (te::BeatPosition::fromBeats (e.tempoSequence.getTimeSigAt (te::TimePosition()).numerator * 4.0
                                                                                   / e.tempoSequence.getTimeSigAt (te::TimePosition()).denominator)).inSeconds();
                    bool barOk = std::abs (trn.getPosition().inSeconds() - bar) < 0.001;
                    moveBars (-1);
                    barOk = barOk && trn.getPosition().inSeconds() < 0.001;
                    auto mk = e.getMarkerManager().createMarker (-1, te::TimePosition::fromSeconds (4.5), {}, nullptr);
                    goToMarker (1);
                    bool mkOk = std::abs (trn.getPosition().inSeconds() - 4.5) < 0.001;
                    goToMarker (-1);
                    mkOk = mkOk && trn.getPosition().inSeconds() < 0.001;
                    if (mk) mk->removeFromParent();
                    // tempo track shown: a tempo change starts at the playhead's beat, earlier tempo and clips stay
                    bool tempoOk = false;
                    {
                        auto& ts = e.tempoSequence;
                        const auto before0 = ts.getTempo (0)->getBpm();
                        const auto nBefore = ts.getNumTempos();
                        const auto clipAt = c != nullptr ? c->getPosition().getStart().inSeconds() : -1.0;
                        trn.setPosition (ts.toTime (te::BeatPosition::fromBeats (8.4)));
                        e.getUndoManager().beginNewTransaction ("Tempo test");
                        TempoEdit::trackShown = true;
                        TempoEdit::set (e, before0 + 20.0);
                        TempoEdit::trackShown = false;
                        tempoOk = ts.getNumTempos() == nBefore + 1 && std::abs (ts.getTempo (0)->getBpm() - before0) < 0.001
                                  && std::abs (ts.getTempoAt (te::BeatPosition::fromBeats (9.0)).getBpm() - (before0 + 20.0)) < 0.001
                                  && std::abs (ts.getTempoAt (te::BeatPosition::fromBeats (9.0)).getStartBeat().inBeats() - 8.0) < 0.001
                                  && (c == nullptr || std::abs (c->getPosition().getStart().inSeconds() - clipAt) < 0.0001);
                        info << " [n " << nBefore << "->" << ts.getNumTempos() << " t0 " << ts.getTempo (0)->getBpm() << " at9 " << ts.getTempoAt (te::BeatPosition::fromBeats (9.0)).getBpm()
                             << " start " << ts.getTempoAt (te::BeatPosition::fromBeats (9.0)).getStartBeat().inBeats() << " clip " << (c ? c->getPosition().getStart().inSeconds() : -1.0) << "/" << clipAt;
                        e.getUndoManager().undo();
                        info << " undo n " << ts.getNumTempos() << "]";
                        tempoOk = tempoOk && ts.getNumTempos() == nBefore;
                        trn.setPosition (te::TimePosition());
                    }
                    ok = ok && tempoOk;
                    info << ", tempo from playhead " << (tempoOk ? "ok" : "FAIL");
                    info << ", locators " << (cutOk && insOk ? "ok" : "FAIL") << " bars " << (barOk ? "ok" : "FAIL")
                         << " markers " << (mkOk ? "ok" : "FAIL") << " end " << (endOk ? "ok" : "FAIL");
                    ok = ok && cutOk && insOk && barOk && mkOk && endOk;
                    st->state.getParent().removeChild (st->state, nullptr);
                }
                // song structure from ONE stereo mix: Intro, Verse, Chorus, Verse, Chorus, Bridge, Chorus, Outro
                {
                    auto& ts = e.tempoSequence;
                    const double bpb = ts.getTimeSigAt (te::TimePosition()).numerator.get();
                    auto barSec = ts.toTime (te::BeatPosition::fromBeats (bpb)).inSeconds();
                    auto beatSec = barSec / bpb;
                    struct P { const char* name; int bars; float gain; int chords[4]; bool drums, hats; };
                    // chords as roots (semitones above C) + minor flag in the 2nd half of an int: 9 = Am, 102 = Dm...
                    const P form[] = { { "Intro", 4, 0.06f, { 0, 109, 0, 109 }, false, false },
                                       { "Verse", 8, 0.14f, { 0, 7, 109, 5 }, true, false },
                                       { "Chorus", 8, 0.30f, { 5, 7, 0, 109 }, true, true },
                                       { "Verse", 8, 0.14f, { 0, 7, 109, 5 }, true, false },
                                       { "Chorus", 8, 0.30f, { 5, 7, 0, 109 }, true, true },
                                       { "Bridge", 8, 0.09f, { 102, 104, 102, 104 }, false, false },
                                       { "Chorus", 8, 0.30f, { 5, 7, 0, 109 }, true, true },
                                       { "Outro", 4, 0.06f, { 0, 109, 0, 109 }, false, false } };
                    const double sr = 22050.0;
                    int totalBars = 0; for (auto& f : form) totalBars += f.bars;
                    AudioBuffer<float> song (1, (int) (totalBars * barSec * sr) + 10); song.clear();
                    Random rnd (7);
                    int bar0 = 0;
                    StringArray expected;
                    for (auto& f : form)
                    {
                        expected.add (f.name);
                        for (int b = 0; b < f.bars; ++b)
                        {
                            auto ch = f.chords[(size_t) ((b / 2) % 4)];          // two bars per chord
                            auto root = ch % 100; bool minor = ch >= 100;
                            int notes[] = { root, root + (minor ? 3 : 4), root + 7, root - 12 };
                            auto s0 = (int) ((bar0 + b) * barSec * sr), s1 = (int) ((bar0 + b + 1) * barSec * sr);
                            for (int i = s0; i < s1 && i < song.getNumSamples(); ++i)
                            {
                                double t = i / sr, v = 0;
                                for (auto n : notes) v += std::sin (MathConstants<double>::twoPi * 261.63 * std::pow (2.0, n / 12.0) * t);
                                v *= f.gain * 0.25;
                                auto inBeat = std::fmod (t, beatSec);
                                if (f.drums) v += 0.5 * f.gain * std::exp (-inBeat * 18.0) * std::sin (MathConstants<double>::twoPi * 55.0 * inBeat);
                                if (f.hats && std::fmod (t, beatSec * 0.5) < 0.03) v += 0.25 * f.gain * (rnd.nextFloat() * 2.0 - 1.0);
                                song.setSample (0, i, (float) v);
                            }
                        }
                        bar0 += f.bars;
                    }
                    auto sf = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_song.wav"); sf.deleteFile();
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (sf), sr, 1, 16, {}, 0));
                        if (w) w->writeFromAudioSampleBuffer (song, 0, song.getNumSamples());
                    }
                    auto st = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                    st->insertWaveClip ("song", sf, { { te::TimePosition(), te::TimeDuration::fromSeconds (totalBars * barSec) }, {} }, false);
                    auto secs = AI::Song::analyse (AI::Song::listen (e, { st.get() }, totalBars));
                    StringArray got;
                    for (auto& x : secs) got.add (x.name + " " + String (x.len));
                    StringArray want;
                    for (auto& f : form) want.add (String (f.name) + " " + String (f.bars));
                    bool songOk = got == want;
                    info << ", song parts " << (songOk ? "ok" : "FAIL [" + got.joinIntoString (", ") + "]");
                    ok = ok && songOk;
                    st->state.getParent().removeChild (st->state, nullptr);
                    sf.deleteFile();
                }
            }
            check (ok, "Export MIDI, track templates, Find Track, Bounce in Place: " + info);
        }
        // every setting: set to a non-default value, read back, reset to default (and the apply functions run)
        {
            auto& st = Prefs::S();
            int n = 0, bad = 0; String which;
            for (auto& d : st.all())
            {
                if (d.type == Prefs::Type::action || d.type == Prefs::Type::embed || d.type == Prefs::Type::folder || d.key == "theme2" || d.key == "ui.scale") continue;
                var v;
                switch (d.type)
                {
                    case Prefs::Type::toggle: v = ! (bool) d.def; break;
                    case Prefs::Type::choice: v = ((int) d.def + 1) % jmax (2, d.choices.size()); break;
                    case Prefs::Type::number: v = jlimit (d.min, d.max, (double) d.def + d.step) == (double) d.def ? d.min : jlimit (d.min, d.max, (double) d.def + d.step); break;
                    default: v = String ("test value"); break;
                }
                st.set (d.key, v);
                bool okSet = st.get (d.key) == v || (d.type == Prefs::Type::number && std::abs ((double) st.get (d.key) - (double) v) < 1.0e-9);
                st.reset (d.key);
                bool okReset = st.isDefault (d.key);
                if (! okSet || ! okReset) { ++bad; which << d.key << " "; }
                ++n;
            }
            // and a few behaviours: meter hold, wheel / follow read live
            st.set ("meter.peakHold", 0);
            bool meterOk = MeterPrefs::holdIndex.load() == 0;
            st.reset ("meter.peakHold");
            meterOk = meterOk && MeterPrefs::holdIndex.load() == 2;
            check (bad == 0 && n > 50 && meterOk, "all " + String (n) + " settings set / read / reset" + (bad > 0 ? ", failing: " + which : String())
                                                   + ", meter peak hold applied live: " + String (meterOk ? "yes" : "NO"));
        }
        // AI naming on drop: a finished song (drums + bass + a sung line) is NOT called "Drums" or "Keys"; a drum loop still is
        {
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_ai"); dir.createDirectory();
            auto write = [] (const File& f, double secs, std::function<float (int)> gen)
            {
                f.deleteFile();
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                AudioBuffer<float> b (1, (int) (secs * 44100));
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, jlimit (-0.99f, 0.99f, gen (i)));
                if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            };
            Random rnd (7);
            auto kick = [] (int i) { auto ph = i % 22050; return ph < 6000 ? 0.8f * std::exp (-ph / 1500.0f) * (float) std::sin (MathConstants<double>::twoPi * (50.0 + 80.0 * std::exp (-ph / 800.0)) * ph / 44100.0) : 0.0f; };
            auto hat = [&rnd] (int i) { auto ph = (i + 11025) % 11025; return ph < 2500 ? 0.6f * std::exp (-ph / 500.0f) * (rnd.nextFloat() * 2.0f - 1.0f) : 0.0f; };
            auto bass = [] (int i) { const double notes[] = { 41.2, 49.0, 55.0, 36.7 }; auto f = notes[(i / 88200) % 4]; return 0.35f * (float) std::sin (MathConstants<double>::twoPi * f * i / 44100.0); };
            auto voice = [] (int i)
            {
                const double notes[] = { 220.0, 246.9, 261.6, 293.7, 261.6, 246.9 };
                auto n = (i / 33075) % 6;
                auto f = notes[n] * (1.0 + 0.012 * std::sin (MathConstants<double>::twoPi * 5.5 * i / 44100.0));
                static double ph = 0; ph += f / 44100.0;
                return 0.25f * (float) (std::sin (MathConstants<double>::twoPi * ph) + 0.3 * std::sin (MathConstants<double>::twoPi * 2.0 * ph));
            };
            auto song = dir.getChildFile ("Summer Nights Final Master.wav");
            write (song, 40.0, [&] (int i) { return kick (i) + hat (i) + bass (i) + voice (i) + 0.05f * (rnd.nextFloat() * 2.0f - 1.0f); });   // + cymbal / air
            auto loop = dir.getChildFile ("groove_take3.wav");
            write (loop, 8.0, [&] (int i) { return kick (i) + hat (i) + (i % 22050 == 11025 ? 0.0f : 0.0f); });
            auto rs = AI::classify (project.engine, song), rl = AI::classify (project.engine, loop);



            // and through the drop path: the song's track keeps its own name
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            t->setName (song.getFileNameWithoutExtension());
            t->insertWaveClip ("song", song, { { te::TimePosition(), te::TimeDuration::fromSeconds (40.0) }, {} }, false);
            AI::nameTracks (e, { t.get() }, false);
            bool kept = t->getName() == song.getFileNameWithoutExtension();
            t->state.getParent().removeChild (t->state, nullptr);
            check (rs.kind == "audio" && rl.kind == "drums" && kept,
                   "AI naming: a song stays unnamed (" + rs.why + "), a drum loop is '" + rl.kind + "', the song track keeps its name: " + String (kept ? "yes" : "NO"));
        }
        // Word Stretch leaves one marker per moved word: unneeded helper anchors are removed
        {
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_flex").getChildFile ("words.wav");
            bool ok = false; String info;
            if (f.existsAsFile())
                if (auto c = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("w", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (3.0) }, {} }, false).get()))
                {
                    auto hits = Tools::sourceTransients (*c);
                    auto& wtm = c->getWarpTimeManager();
                    // a click that does not move anything: everything it added goes again
                    StretchMarkers::flexInsert (*c, 1.10, hits);
                    StretchMarkers::removeUnneeded (*c);
                    auto afterIdle = wtm.getMarkers().size();
                    // a moved word: it and its two anchors stay (one visible marker)
                    auto idx = StretchMarkers::flexInsert (*c, 1.10, hits);
                    wtm.moveMarker (idx, te::TimePosition::fromSeconds (1.2));
                    StretchMarkers::removeUnneeded (*c);
                    int moved = 0; for (auto* m : wtm.getMarkers()) if (StretchMarkers::isMoved (*m)) ++moved;
                    ok = afterIdle == 2 && moved == 1 && wtm.getMarkers().size() <= 5;
                    info = "idle click leaves " + String (afterIdle) + " (ends only), a moved word: " + String (moved) + " moved marker, " + String (wtm.getMarkers().size()) + " in all";
                }
            t->state.getParent().removeChild (t->state, nullptr);
            check (ok, "Word Stretch: one marker per word (" + info + ")");
        }
        // Option + mouse wheel up / down (as the OS sends it, through the window): the tracks get taller, also with
        // the pointer on a track header's volume slider (it must not turn the volume); left / right zooms in time
        if (arrange.isShowing())
        {
            auto& v = arrange.view;
            const int h0 = v.defaultTrackH; const double p0 = v.pxPerSec;
            const auto hs0 = v.heights;
            v.defaultTrackH = 60; v.heights.clear(); v.changed();
            arrange.resized();
            TrackHeader* hdr = nullptr;
            std::function<void (Component&)> find = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (hdr == nullptr) if (auto* h = dynamic_cast<TrackHeader*> (ch)) { if (h->isShowing()) hdr = h; } if (hdr == nullptr) find (*ch); } };
            find (arrange);
            Slider* vol = nullptr;
            if (hdr != nullptr) for (auto* ch : hdr->getChildren()) if (auto* sl = dynamic_cast<Slider*> (ch)) if (sl->getSliderStyle() == Slider::LinearHorizontal && sl->isShowing()) vol = sl;
            // straight to the component under that point, bubbling up as JUCE does (through the window, the OS
            // gives the event to whatever window is on top there - on the build Mac that is the Terminal)
            auto send = [&] (Component& over, float dx, float dy)
            {
                auto centre = over.getLocalBounds().getCentre();
                Component* target = over.getComponentAt (centre);
                if (target == nullptr) target = &over;
                MouseWheelDetails w; w.deltaX = dx; w.deltaY = dy; w.isReversed = false; w.isSmooth = true; w.isInertial = false;
                auto src = Desktop::getInstance().getMainMouseSource();
                for (int i = 0; i < 10; ++i)
                {
                    auto pos = target->getLocalPoint (&over, centre).toFloat();
                    MouseEvent me (src, pos, ModifierKeys (ModifierKeys::altModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                   target, target, Time::getCurrentTime(), pos, Time::getCurrentTime(), 0, false);
                    target->mouseWheelMove (me, w);
                }
            };
            const double volBefore = vol != nullptr ? vol->getValue() : 0;
            if (vol != nullptr) send (*vol, 0.0f, 0.05f);
            const int afterHeader = v.defaultTrackH;
            const bool volSame = vol != nullptr && vol->getValue() == volBefore;
            Component* lane = nullptr;
            for (auto* ch : arrange.getChildren()) if (ch->isShowing() && dynamic_cast<TrackHeader*> (ch) == nullptr && ch->getWidth() > 300 && ch->getHeight() > 100) { lane = ch; break; }
            const int beforeLane = v.defaultTrackH;
            if (lane != nullptr) send (*lane, 0.0f, -0.05f);
            const int afterLane = v.defaultTrackH;
            const double pBefore = v.pxPerSec;
            if (lane != nullptr) send (*lane, 0.05f, 0.0f);
            const bool hZoom = v.pxPerSec != pBefore;
            check (hdr != nullptr && vol != nullptr && afterHeader > 60 && volSame && lane != nullptr && afterLane < beforeLane && hZoom,
                   "Option + wheel: up/down on a track header " + String (60) + " -> " + String (afterHeader) + " px (volume " + String (volSame ? "untouched" : "CHANGED")
                   + "), on the tracks " + String (beforeLane) + " -> " + String (afterLane) + " px, left/right zooms in time " + String (hZoom ? "yes" : "NO"));
            v.defaultTrackH = h0; v.heights = hs0; v.pxPerSec = p0; v.changed();
        }
        // a save writes the project and its facts only: no picture, no sound (Quick Look taken out, 2026-11-11)
        {
            auto pv = project.takePreview();
            auto tree = project.getEdit().state.createCopy();
            ValueTree old (Project::previewID);
            old.setProperty ("image", "AAAA", nullptr); old.setProperty ("audio", "AAAA", nullptr);
            tree.appendChild (old, nullptr);                       // as an older project has it
            Project::putPreview (tree, pv);
            int n = 0; bool clean = true;
            for (auto c : tree) if (c.hasType (Project::previewID)) { ++n; clean = clean && ! c.hasProperty ("image") && ! c.hasProperty ("audio") && c.hasProperty ("tempo"); }
            check (n == 1 && clean, "Save: the facts only at the end of the file (an older picture and sound dropped) " + String (n == 1 && clean ? "yes" : "NO"));
            // (user 2026-11-12 23:49) a save the user makes keeps a small picture (JPEG, no sound), read back as the Startup card does
            {
                auto pv2 = project.takePreview (true);
                auto tree2 = project.getEdit().state.createCopy();
                Project::putPreview (tree2, pv2);
                auto pe = tree2.getChildWithName (Project::previewID);
                MemoryOutputStream jpg; Image back;
                if (pe.hasProperty ("image") && Base64::convertFromBase64 (jpg, pe.getProperty ("image").toString()))
                    back = ImageFileFormat::loadFrom (jpg.getData(), jpg.getDataSize());
                check (back.isValid() && back.getWidth() <= 900 && ! pe.hasProperty ("audio") && jpg.getDataSize() < 400 * 1024,
                       "Save: a small picture for the Startup card " + String (back.getWidth()) + "x" + String (back.getHeight())
                       + ", " + String ((int) jpg.getDataSize() / 1024) + " KB, no sound");
            }
        }
        // Settings: pan law in the engine (centre level for each law), project override, reset, search, migration
        {
            auto& st = Prefs::S();
            const double expectDb[] = { 0.0, -2.5, -3.0, -4.5, -6.0 };
            String got; bool ok = true;
            for (int i = 0; i < 5; ++i)
            {
                st.set ("mix.panLaw", i);
                float l = 0, r = 0;
                te::getGainsFromVolumeFaderPositionAndPan (te::decibelsToVolumeFaderPosition (0.0f), 0.0f, te::getDefaultPanLaw(), l, r);
                auto db = Decibels::gainToDecibels (l);
                got << String (db, 2) << " ";
                ok = ok && std::abs (db - expectDb[i]) < 0.05;
            }
            // (302) compensated laws: centre 0 dB, a hard pan up by the law's amount
            for (int i = 5; i < 8; ++i)
            {
                st.set ("mix.panLaw", i);
                float l = 0, r = 0, hl = 0, hr = 0;
                te::getGainsFromVolumeFaderPositionAndPan (te::decibelsToVolumeFaderPosition (0.0f), 0.0f, te::getDefaultPanLaw(), l, r);
                te::getGainsFromVolumeFaderPositionAndPan (te::decibelsToVolumeFaderPosition (0.0f), 1.0f, te::getDefaultPanLaw(), hl, hr);
                const double want = i == 5 ? 3.0 : i == 6 ? 4.5 : 6.0;
                got << "| " << String (Decibels::gainToDecibels (l), 2) << " / hard " << String (Decibels::gainToDecibels (hr), 2) << " ";
                ok = ok && std::abs (Decibels::gainToDecibels (l)) < 0.05 && std::abs (Decibels::gainToDecibels (hr) - want) < 0.05 && hl < 1.0e-4f;
            }
            // a track's volume plugin uses it too (its own law is "default")
            bool trackOk = false;
            if (auto tracks = te::getAudioTracks (e); ! tracks.isEmpty())
                if (auto* vp = tracks.getFirst()->getVolumePlugin())
                    trackOk = vp->getPanLaw() == te::PanLaw6dBCompensated;   // the last law set above (302: the compensated ones come last)
            // project value wins over the global one, and goes when cleared
            st.set ("mix.panLaw", 0);
            st.set ("mix.panLaw", 2, true);
            bool projOk = st.getInt ("mix.panLaw") == 2 && st.getGlobal ("mix.panLaw").operator int() == 0 && te::getDefaultPanLaw() == te::PanLaw3dBCenter;
            st.clearProjectValue ("mix.panLaw");
            projOk = projOk && st.getInt ("mix.panLaw") == 0 && st.isDefault ("mix.panLaw");
            check (ok && trackOk && projOk, "pan law in the engine, centre level per law: " + got + "dB; track uses it " + String (trackOk ? "yes" : "no")
                                            + ", project override " + String (projOk ? "works" : "FAILS"));
            // (user 2026-11-13) with a pan law chosen, the master and a stereo source stay 0 dB in the centre (balance);
            // a mono source gets the law's centre drop
            {
                st.set ("mix.panLaw", 2);   // -3 dB centre
                float ml = 0, mr = 0, sl = 0, sr = 0, nl = 0, nr = 0, hl = 0, hr = 0;
                const float unity = te::decibelsToVolumeFaderPosition (0.0f);
                bool masterOk = false, stereoOk = false, monoOk = false;
                if (auto mv = e.getMasterVolumePlugin()) { mv->refreshSourceChannels(); mv->gainsFor (unity, ml, mr); masterOk = std::abs (Decibels::gainToDecibels (ml)) < 0.05f && std::abs (Decibels::gainToDecibels (mr)) < 0.05f; }
                if (auto tracks = te::getAudioTracks (e); ! tracks.isEmpty())
                    if (auto* vp = tracks.getFirst()->getVolumePlugin())
                    {
                        vp->refreshSourceChannels();
                        const bool wasStereo = vp->isSourceStereo();
                        vp->gainsFor (unity, nl, nr);
                        const auto oldPan = vp->getPan();
                        if (wasStereo) { stereoOk = std::abs (Decibels::gainToDecibels (nl)) < 0.05f; vp->setPan (1.0f); vp->gainsFor (unity, hl, hr); stereoOk = stereoOk && hl < 1.0e-4f && std::abs (Decibels::gainToDecibels (hr)) < 0.05f; monoOk = true; }
                        else       { monoOk = std::abs (Decibels::gainToDecibels (nl) + 3.0f) < 0.05f; stereoOk = true; }
                        vp->setPan (oldPan);
                        sl = nl; sr = nr;
                    }
                st.clearProjectValue ("mix.panLaw");
                check (masterOk && stereoOk && monoOk, "pan law -3 dB: master centre " + String (Decibels::gainToDecibels (ml), 2) + " dB; first track centre "
                                                        + String (Decibels::gainToDecibels (sl), 2) + " dB (source " + String (stereoOk && monoOk ? "as expected" : "WRONG") + ")");
            }
            // (user 2026-11-13) a track's plug-in chain and routing copied onto another track
            {
                auto tracks = te::getAudioTracks (e);
                if (tracks.size() >= 2)
                {
                    auto* a = tracks[0]; auto* b = tracks[1];
                    std::optional<PluginChoice> eq;
                    for (auto& c : PluginChoice::all (project.engine, false)) if (c.name == "MS EQ") eq = c;
                    if (eq) { TrackHelpers::addPluginToTrack (e, a, *eq, 1, false); TrackHelpers::addPluginToTrack (e, a, *eq, 2, false); }
                    const int fxA = TrackHelpers::fxSlots (a->pluginList).size();
                    const int copied = ChainClipboard::copyPlugins (e, a);
                    ChainClipboard::pastePlugins (e, { b }, true);
                    const int fxB = TrackHelpers::fxSlots (b->pluginList).size();
                    ChainClipboard::copyRouting (*a); ChainClipboard::pasteRouting (e, { b });
                    const bool sameOut = b->getOutput().getOutputName() == a->getOutput().getOutputName();
                    check (eq.has_value() && copied >= 2 && fxB == fxA && sameOut, "copy / paste a plug-in chain: " + String (copied) + " copied, target has " + String (fxB)
                                                                                  + " of " + String (fxA) + "; routing " + String (sameOut ? "same output" : "DIFFERENT output"));
                    for (auto& x : TrackHelpers::fxSlots (b->pluginList)) x.second->deleteFromParent();
                    for (auto& x : TrackHelpers::fxSlots (a->pluginList)) x.second->deleteFromParent();
                }
            }
            check (startHadLaw && startLaw == st.getInt ("new.panLaw"),
                   "a new project starts with the new-project pan law: " + String (startHadLaw ? "law " + String (startLaw) : String ("NONE stored")));

            // (302) features taken from the DAW study: plugin list cache, send taps, meter fall rates, rest while stopped
            {
                auto& e = project.getEdit();
                auto t0 = Time::getMillisecondCounterHiRes();
                auto a = PluginChoice::all (project.engine, true);
                auto t1 = Time::getMillisecondCounterHiRes();
                auto b = PluginChoice::all (project.engine, true);
                auto t2 = Time::getMillisecondCounterHiRes();
                PluginChoice::invalidate();
                auto c3 = PluginChoice::all (project.engine, true);
                check (a.size() == b.size() && a.size() == c3.size() && a.size() > 0,
                       "plugin list cache: " + String (a.size()) + " plugins, built in " + String (t1 - t0, 1) + " ms, again from the cache in " + String (t2 - t1, 2) + " ms");

                auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                bool tapsOk = t != nullptr;
                if (t != nullptr)
                {
                    if (auto eq = e.getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {})) t->pluginList.insertPlugin (eq, 0, nullptr);
                    for (int tap = 0; tap < 3; ++tap)
                        if (auto s = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                        {
                            s->busNumber = 30;
                            t->pluginList.insertPlugin (*s, ChannelStrip::sendIndexForTap (*t, tap), nullptr);
                            tapsOk = tapsOk && ChannelStrip::sendTapOf (*s) == tap;
                            s->deleteFromParent();
                        }
                }
                check (tapsOk, "send taps: post-fader / pre-fader / pre-FX each land where they read back " + String (tapsOk ? "yes" : "NO"));

                // meter: 72 dB/s for 0.5 s takes a 0 dB bar to -36 dB, whatever the redraw rate
                const float f72 = MeterPrefs::fallRates[5] * 0.5f, f118 = MeterPrefs::fallRates[1];
                check (std::abs (f72 - 36.0f) < 0.01f && std::abs (f118 - 11.8f) < 0.01f && MeterPrefs::fallChoices().size() == 7,
                       "meter fall-off in dB/s: tracks 72 dB/s (old Normal), master 11.8 dB/s (IEC I), 7 choices");

                // rest while stopped (silence gate in the engine): the settings reach it, and with a device running an effect
                // fed only silence stops being called after the hold time; nothing leaves the graph
                {
                    const auto wasOn = st.getBool ("perf.stopRest"); const auto wasAfter = st.getDouble ("perf.stopRestAfter");
                    st.set ("perf.stopRest", true); st.set ("perf.stopRestAfter", 0.5);
                    const bool wired = te::PluginSilenceGate::enabled.load() && std::abs (te::PluginSilenceGate::holdSeconds.load() - 0.5) < 1.0e-9;
                    e.getTransport().stop (false, false);
                    const int g0 = Project::pluginsGatedSoFar();
                    MessageManager::getInstance()->runDispatchLoopUntil (1500);
                    const int rested = Project::pluginsGatedSoFar() - g0;
                    const bool device = project.engine.getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr;
                    st.set ("perf.stopRest", wasOn); st.set ("perf.stopRestAfter", wasAfter);
                    check (wired && (rested > 0 || ! device), "stopped: plug-ins rest in the engine (settings wired " + String (wired ? "yes" : "NO") + ", "
                                                            + String (rested) + " plug-in calls skipped in 1.5 s" + (device ? "" : ", no audio device") + ")");
                }
                // automation segment shapes: straight / fast start / fast end / S-curve, read back on the curve
                if (t != nullptr)
                    if (auto* vp = t->getVolumePlugin())
                    {
                        auto& cv = vp->volParam->getCurve();
                        auto at = [&] (double s) { return cv.getValueAt (te::TimePosition::fromSeconds (s), 0.0f); };
                        auto fresh = [&] { cv.clear (nullptr); cv.addPoint (te::TimePosition(), 0.0f, 0.0f, nullptr); cv.addPoint (te::TimePosition::fromSeconds (1.0), 1.0f, 0.0f, nullptr); };
                        fresh(); const float lin = at (0.25);
                        AutomationLane::setSegmentShape (cv, 0, AutomationLane::Shape::fastStart, nullptr); const float fs = at (0.25);
                        AutomationLane::setSegmentShape (cv, 0, AutomationLane::Shape::fastEnd, nullptr);   const float fe = at (0.25);
                        fresh(); AutomationLane::setSegmentShape (cv, 0, AutomationLane::Shape::sCurve, nullptr);
                        const float s25 = at (0.25), s75 = at (0.75), s50 = at (0.5);
                        const bool ok = std::abs (lin - 0.25f) < 0.01f && fs > 0.3f && fe < 0.2f && s25 < 0.2f && s75 > 0.8f && std::abs (s50 - 0.5f) < 0.01f;
                        check (ok, "automation shapes at 1/4 of a 0 -> 1 segment: straight " + String (lin, 3) + ", fast start " + String (fs, 3) + ", fast end " + String (fe, 3)
                                   + "; S-curve 1/4 " + String (s25, 3) + " 1/2 " + String (s50, 3) + " 3/4 " + String (s75, 3));
                        cv.clear (nullptr);
                    }
                // Performance window: one row per audio track, the state of each, loads read
                {
                    PerformanceView pv (project);
                    pv.refresh();
                    int named = 0; for (auto& r : pv.rows) if (r.state.isNotEmpty()) ++named;
                    const int n = te::getAudioTracks (e).size();
                    check ((int) pv.rows.size() == n && named == n && pv.load >= 0.0,
                           "Performance window: " + String ((int) pv.rows.size()) + " rows for " + String (n) + " tracks, load " + String (pv.load * 100.0, 1)
                           + " %, " + String (pv.running) + " running, " + String (pv.resting) + " resting");
                }
                // stereo track width / stereo pan (a volume plugin of its own, not in any track): L = 1, R = 0 in
                if (auto vpl = dynamic_cast<te::VolumeAndPanPlugin*> (e.getPluginCache().createNewPlugin (te::VolumeAndPanPlugin::xmlTypeName, {}).get()))
                {
                    te::Plugin::Ptr keepV (vpl);
                    vpl->setPanLaw (te::PanLawLinear);
                    vpl->baseClassInitialise ({ te::TimePosition(), 48000.0, 512 });
                    auto run = [&] (float w, int mode, float pan)
                    {
                        vpl->stereoWidth = w; vpl->stereoPanMode = mode; vpl->setPan (pan);
                        AudioBuffer<float> b (2, 512);
                        for (int k = 0; k < 12; ++k)         // 12 blocks (128 ms): the gains glide to the new pan
                        {
                            for (int i = 0; i < 512; ++i) { b.setSample (0, i, 1.0f); b.setSample (1, i, 0.0f); }
                            vpl->applyToBuffer (te::PluginRenderContext (&b, 0, 512, nullptr, 0.0, {}, false, false, false, false));
                        }
                        return std::pair<float, float> { b.getSample (0, 511), b.getSample (1, 511) };
                    };
                    auto mono = run (0.0f, 0, 0.0f), wide = run (1.0f, 0, 0.0f), balR = run (1.0f, 0, 1.0f), stR = run (1.0f, 1, 1.0f);
                    vpl->stereoPanRight = -1.0f;
                    auto dual = run (1.0f, 2, 1.0f);              // dual: the left channel to the right, the right channel to the left
                    vpl->stereoPanRight = 1.0f;
                    vpl->baseClassDeinitialise();
                    const bool ok = std::abs (mono.first - 0.5f) < 0.01f && std::abs (mono.second - 0.5f) < 0.01f
                                 && std::abs (wide.first - 1.0f) < 0.01f && std::abs (wide.second) < 0.01f
                                 && std::abs (balR.first) < 0.01f && std::abs (balR.second) < 0.01f
                                 // (2026-11-14, review AE1: "0 dB" = balance, nothing boosted) stereo pan folds the far side in at
                                 // the average (L = R content keeps its level; a left-only signal hard right is -6 dB); dual pan places
                                 // each channel by balance (was +6 dB)
                                 && std::abs (stR.first) < 0.01f && std::abs (stR.second - 0.5f) < 0.01f
                                 && std::abs (dual.first) < 0.01f && std::abs (dual.second - 1.0f) < 0.01f;
                    check (ok, "stereo track, left-only signal: width 0 -> " + String (mono.first, 2) + " / " + String (mono.second, 2)
                               + "; hard right: balance " + String (balR.first, 2) + " / " + String (balR.second, 2)
                               + " (the left is gone), stereo pan " + String (stR.first, 2) + " / " + String (stR.second, 2) + " (it moves right); dual pan, left channel hard right "
                               + String (dual.first, 2) + " / " + String (dual.second, 2));
                }

                // pre-fader metering: the track's meter moves before its fader and back
                if (t != nullptr)
                {
                    auto order = [&] { auto& l = t->pluginList; return l.indexOf (t->getLevelMeterPlugin()) - l.indexOf (t->getVolumePlugin()); };
                    const bool was = st.getBool ("meter.preFader");
                    st.set ("meter.preFader", true);  project.placeMetersNow(); const int pre = order();
                    st.set ("meter.preFader", false); project.placeMetersNow(); const int post = order();
                    st.set ("meter.preFader", was);   project.placeMetersNow();
                    check (pre == -1 && post == 1, "track meter before / after the fader: " + String (pre) + " / " + String (post) + " (meter index - fader index)");
                }

                // track meter peak / RMS (the track's own setting reaches the engine's measurer); the Big Clock's text
                if (t != nullptr)
                {
                    t->state.setProperty ("maxMeterMode", 1, nullptr); project.placeMetersNow();
                    const bool rms = t->getLevelMeterPlugin() != nullptr && t->getLevelMeterPlugin()->measurer.getMode() == te::LevelMeasurer::RMSMode;
                    t->state.removeProperty ("maxMeterMode", nullptr); project.placeMetersNow();
                    const bool peak = t->getLevelMeterPlugin() != nullptr && t->getLevelMeterPlugin()->measurer.getMode() == te::LevelMeasurer::peakMode;
                    e.getTransport().setPosition (te::TimePosition());
                    BigClock bc (project);
                    const auto bars = bc.barsText(), time = bc.timeText();
                    check (rms && peak && bars == "1. 1. 1. 1" && time == "0:00.000", "track meter RMS / peak " + String (rms && peak ? "set" : "NOT set")
                                                                                     + "; Big Clock at the start reads " + bars + " | " + time);
                }

                // solo safe: on and off, the engine's isolate follows
                if (t != nullptr)
                {
                    SoloSafe::toggle (*t);
                    const bool on = SoloSafe::is (*t) && t->isSoloIsolate (false);
                    SoloSafe::toggle (*t);
                    const bool off = ! SoloSafe::is (*t) && ! t->isSoloIsolate (false);
                    check (on && off, "solo safe (Option-click): on " + String (on ? "yes" : "NO") + ", off " + String (off ? "yes" : "NO"));
                }

                // record safe: an armed track is disarmed and stays so; batch fades on two touching clips + an edge
                if (t != nullptr)
                {
                    RecSafe::toggle (*t);
                    const bool safe = RecSafe::is (*t);
                    bool armedNow = false;
                    for (auto in : e.getAllInputDevices()) if (in->isRecordingEnabled (t->itemID)) armedNow = true;
                    RecSafe::toggle (*t);
                    check (safe && ! armedNow && ! RecSafe::is (*t), "record safe: on " + String (safe ? "yes" : "NO") + ", not armed " + String (armedNow ? "NO" : "yes") + ", off again");

                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_batchfade.wav");
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 48000, 1, 24, {}, 0));
                        AudioBuffer<float> buf (1, 48000 * 4); buf.clear();
                        for (int i = 0; i < buf.getNumSamples(); ++i) buf.setSample (0, i, 0.2f * std::sin (i * 0.05f));
                        if (wr) wr->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                    }
                    // two clips from the middle of the file, end to end at 2 s (each has audio to spare on both sides)
                    auto c1 = t->insertWaveClip ("bf1", f, { { te::TimePosition::fromSeconds (1.0), te::TimeDuration::fromSeconds (1.0) }, te::TimeDuration::fromSeconds (1.0) }, false);
                    auto c2 = t->insertWaveClip ("bf2", f, { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (1.0) }, te::TimeDuration::fromSeconds (2.0) }, false);
                    bool ok = false; String got;
                    if (c1 != nullptr && c2 != nullptr)
                    {
                        BatchFades::Settings s; s.inMs = 10; s.crossMs = 20; s.outMs = 40; s.equalPower = true; s.place = 1;
                        const int n = BatchFades::apply (e, { c1.get(), c2.get() }, s);
                        const double fin = c1->getFadeIn().inSeconds(), fout = c2->getFadeOut().inSeconds(), x1 = c1->getFadeOut().inSeconds(), x2 = c2->getFadeIn().inSeconds();
                        const double overlap = c1->getPosition().getEnd().inSeconds() - c2->getPosition().getStart().inSeconds();
                        ok = n == 3 && std::abs (fin - 0.010) < 1e-4 && std::abs (fout - 0.040) < 1e-4 && std::abs (overlap - 0.020) < 1e-4
                             && std::abs (x1 - 0.020) < 1e-4 && std::abs (x2 - 0.020) < 1e-4 && c1->getFadeOutType() == te::AudioFadeCurve::convex;
                        got << n << " fades, in " << String (fin * 1000.0, 1) << " ms, out " << String (fout * 1000.0, 1) << " ms, crossfade overlap "
                            << String (overlap * 1000.0, 1) << " ms (" << String (x1 * 1000.0, 1) << " / " << String (x2 * 1000.0, 1) << "), equal power";
                    }
                    check (ok, "batch fades on two touching clips: " + got);
                    if (c1) c1->removeFromParent();
                    if (c2) c2->removeFromParent();
                    f.deleteFile();
                }

                // layouts: one saved, the inspector switched, recalled -> back as saved (slot 5, put back after)
                {
                    const auto keep = Settings::get().getValue ("layout.5");
                    const bool insp = inspectorVisible;
                    saveLayout (5);
                    commands.invokeDirectly (Cmd::toggleInspector, false);
                    const bool changed = inspectorVisible != insp;
                    const bool back = recallLayout (5) && inspectorVisible == insp;
                    Settings::get().setValue ("layout.5", keep);
                    check (changed && back, "layouts: saved, changed, recalled - the inspector is back " + String (back ? "yes" : "NO"));
                }

                // (307) place-only shortcuts: the same key, one command in the arrange and another in the piano roll;
                // the place of each editor found; saved and read back; the user's own list put back after
                {
                    const auto keep = Settings::get().getValue ("contextKeys");
                    const KeyPress q ('q', ModifierKeys::altModifier | ModifierKeys::shiftModifier, 0);
                    ContextKeys::clearAll();
                    ContextKeys::set (ContextKeys::arrange, q, Cmd::toggleInspector);
                    ContextKeys::set (ContextKeys::piano, q, Cmd::bigClock);
                    ContextKeys::load();
                    const bool split = ContextKeys::find (ContextKeys::arrange, q) == Cmd::toggleInspector
                                    && ContextKeys::find (ContextKeys::piano, q) == Cmd::bigClock
                                    && ContextKeys::find (ContextKeys::mixer, q) == 0;
                    const bool places = ContextKeys::contextOf
                                     && ContextKeys::contextOf (&arrange) == ContextKeys::arrange
                                     && ContextKeys::contextOf (&piano) == ContextKeys::piano
                                     && ContextKeys::contextOf (&mixer) == ContextKeys::mixer;
                    Settings::get().setValue ("contextKeys", keep);
                    ContextKeys::load();
                    check (split && places, "place-only shortcuts: one key, two commands " + String (split ? "yes" : "NO")
                                              + ", places found " + String (places ? "yes" : "NO"));
                }

                // (308) audio quantize to 1/8 triplets (a straight 4/4 played in 6/8 feel): clicks on straight 16ths,
                // warp markers onto the triplet lines; a time range leaves the second bar alone
                if (t != nullptr)
                {
                    auto& ts = e.tempoSequence;
                    auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_q68.wav");
                    const double sr = 48000.0;
                    const double barSec = ts.toTime (te::BeatPosition::fromBeats (4.0)).inSeconds() - ts.toTime (te::BeatPosition()).inSeconds();
                    {
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0));
                        AudioBuffer<float> buf (1, (int) (sr * barSec * 2.0) + 4800); buf.clear();
                        for (int k = 0; k < 32; ++k)                      // 16ths over two bars: a short burst each
                        {
                            auto at = (int) std::round (k * barSec / 16.0 * sr);
                            for (int i = 0; i < 240 && at + i < buf.getNumSamples(); ++i) buf.setSample (0, at + i, 0.8f * std::exp (-i / 40.0f) * (i % 2 ? 1.0f : -1.0f));
                        }
                        if (wr) wr->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                    }
                    int onTriplet = 0, markers = 0, outside = 0, previewN = 0, previewOn = 0, feelOn = 0, feelOff = 0, feelMoved = 0;
                    if (auto c = t->insertWaveClip ("q68", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (barSec * 2.0) }, {} }, false))
                    {
                        maxdsp::QuantizeGrid q; q.gridBeats = 0.5; q.triplet = true;
                        Warp::warpToGrid (*c, q, 0.5f, { 0.0, barSec - 0.01 });
                        auto& ms = c->getWarpTimeManager().getMarkers();
                        for (int i = 1; i + 1 < ms.size(); ++i)
                        {
                            const double w = ms[i]->warpTime.inSeconds();
                            const double b = ts.toBeats (te::TimePosition::fromSeconds (w)).inBeats();
                            if (w >= barSec) { ++outside; continue; }
                            ++markers;
                            if (std::abs (b * 3.0 - std::round (b * 3.0)) < 0.02) ++onTriplet;
                        }
                        // (309) by the beat: every beat's second eighth at two thirds, the beats where they were
                        {
                            const int moved = Warp::toSixEightFeel (*c);
                            auto& ms2 = c->getWarpTimeManager().getMarkers();
                            for (int i = 1; i + 1 < ms2.size(); ++i)
                            {
                                const double b = ts.toBeats (te::TimePosition::fromSeconds (ms2[i]->warpTime.inSeconds())).inBeats();
                                const double fr = b - std::floor (b);
                                if (std::abs (fr - 2.0 / 3.0) < 0.01) ++feelOn;
                                else if (fr > 0.01 && fr < 0.99) ++feelOff;
                            }
                            feelMoved = moved;
                        }
                        // the Audio Quantize window on the same clip: its preview shows the same targets
                        {
                            const auto keepQ = Settings::get().getValue ("audioQuantize.last");
                            AudioQuantize::Settings s; s.grid = 1; s.triplet = true; s.onlyRange = false;
                            Settings::get().setValue ("audioQuantize.last", s.toString());
                            AudioQuantize::Dialog d (project, { c.get() }, {});
                            d.setSize (760, 600);
                            Image img (Image::ARGB, 760, 600, true); Graphics gi (img); d.paintEntireComponent (gi, false);
                            for (auto& [from, to] : d.previewMoves())
                            {
                                const double b = ts.toBeats (te::TimePosition::fromSeconds (to)).inBeats();
                                ++previewN;
                                if (std::abs (b * 3.0 - std::round (b * 3.0)) < 0.02) ++previewOn;
                            }
                            Settings::get().setValue ("audioQuantize.last", keepQ);
                        }
                        c->removeFromParent();
                    }
                    f.deleteFile();
                    check (markers >= 8 && onTriplet == markers && outside == 0 && previewN >= 16 && previewOn == previewN,
                           "audio quantize to 1/8 triplets (6/8 feel): " + String (onTriplet) + " of " + String (markers)
                           + " markers on triplet lines, " + String (outside) + " outside the range; the window's preview "
                           + String (previewOn) + " of " + String (previewN) + " on triplet lines");
                    check (feelMoved >= 6 && feelOn == feelMoved && feelOff == 0,
                           "6/8 feel by the beat: " + String (feelOn) + " of " + String (feelMoved) + " eighths at 2/3 of the beat, " + String (feelOff) + " markers elsewhere");

                    // (user 2026-11-12 21:13) a 122 BPM loop that follows a 120 BPM project, in 4/4 and with the project in 6/8:
                    // the long-short sits on the LOOP's own quarters (warp markers are in the file's time)
                    for (int sixEight = 0; sixEight < 2; ++sixEight)
                    {
                        auto& ts2 = e.tempoSequence;
                        auto* sig0 = ts2.getTimeSig (0); auto* tempo0 = ts2.getTempo (0);
                        const String keepSig = sig0->getStringTimeSig(); const double keepBpm = tempo0->getBpm();
                        tempo0->setBpm (120.0);
                        if (sixEight) sig0->setStringTimeSig ("6/8");
                        const double fq = 60.0 / 122.0;                          // the loop's quarter (s)
                        auto f2 = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_loop122.wav");
                        {
                            WavAudioFormat wav; const double sr2 = 48000.0;
                            std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f2), sr2, 1, 24, {}, 0));
                            AudioBuffer<float> buf (1, (int) (sr2 * fq * 8)); buf.clear();
                            for (int k = 0; k < 32; ++k)
                            {
                                auto at = (int) std::round (k * fq / 4.0 * sr2);
                                for (int i = 0; i < 240 && at + i < buf.getNumSamples(); ++i) buf.setSample (0, at + i, 0.8f * std::exp (-i / 40.0f) * (i % 2 ? 1.0f : -1.0f));
                            }
                            if (wr) wr->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                        }
                        int on = 0, off = 0, beatsKept = 0, moved = 0;
                        if (auto c = t->insertWaveClip ("loop122", f2, { { te::TimePosition(), te::TimeDuration::fromSeconds (fq * 8) }, {} }, false))
                        {
                            c->getLoopInfo().setBpm (122.0, c->getWaveInfo());
                            c->setAutoTempo (true);
                            moved = Warp::toSixEightFeel (*c);
                            auto& ms3 = c->getWarpTimeManager().getMarkers();
                            for (int i = 1; i + 1 < ms3.size(); ++i)
                            {
                                const double qn = ms3[i]->warpTime.inSeconds() / fq, fr = qn - std::floor (qn);
                                if (std::abs (fr - 2.0 / 3.0) < 0.01) ++on;
                                else if (fr < 0.01 || fr > 0.99) ++beatsKept;
                                else ++off;
                            }
                            c->removeFromParent();
                        }
                        f2.deleteFile();
                        sig0->setStringTimeSig (keepSig); tempo0->setBpm (keepBpm);
                        check (moved >= 7 && on == moved && off == 0 && beatsKept >= 6,
                               String (sixEight ? "6/8 project" : "4/4 project") + ": a 122 BPM loop following 120 BPM - "
                               + String (on) + " of " + String (moved) + " eighths at 2/3 of the loop's quarter, " + String (beatsKept)
                               + " quarters kept, " + String (off) + " markers elsewhere");
                    }
                }

                // (309) Find similar sounds: a low thump is nearer to another low thump than to a hiss; the cache keeps it
                {
                    auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_similar");
                    dir.createDirectory();
                    auto write = [&] (const String& name, std::function<float (double)> fn, double secs)
                    {
                        auto f = dir.getChildFile (name);
                        WavAudioFormat wav;
                        std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (new FileOutputStream (f), 44100.0, 1, 24, {}, 0));
                        AudioBuffer<float> buf (1, (int) (44100 * secs));
                        for (int i = 0; i < buf.getNumSamples(); ++i) buf.setSample (0, i, fn (i / 44100.0));
                        if (wr) wr->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                        return f;
                    };
                    Random rnd (5);
                    auto k1 = write ("kick1.wav", [] (double t) { return (float) (std::sin (6.283 * 55.0 * t) * std::exp (-t * 9.0)); }, 0.5);
                    auto k2 = write ("kick2.wav", [] (double t) { return (float) (0.4 * std::sin (6.283 * 62.0 * t) * std::exp (-t * 11.0)); }, 0.5);
                    auto h1 = write ("hat1.wav", [&rnd] (double t) { return (float) ((rnd.nextFloat() * 2 - 1) * 0.5 * std::exp (-t * 60.0)); }, 0.5);
                    AudioFormatManager fm; fm.registerBasicFormats();
                    auto a = BrowserIndex::featuresOf (k1, fm), b = BrowserIndex::featuresOf (k2, fm), c = BrowserIndex::featuresOf (h1, fm);
                    const float dKick = BrowserIndex::distance (a, b), dHat = BrowserIndex::distance (a, c);
                    BrowserIndex::FeatureCache::get().put (k2, b);
                    BrowserIndex::Features back;
                    const bool cached = BrowserIndex::FeatureCache::get().find (k2, back) && std::abs (back.timbre[2] - b.timbre[2]) < 1e-4f;
                    dir.deleteRecursively();
                    check (a.ok && b.ok && c.ok && dKick < dHat && cached,
                           "find similar sounds: kick-kick " + String (dKick, 2) + " < kick-hat " + String (dHat, 2) + ", cache " + String (cached ? "yes" : "NO"));
                }

                // (309) the mixer in its own window and back
                {
                    setMixerOwnWindow (true);
                    const bool out = mixerOwnWindow != nullptr && mixer.getParentComponent() != this && mixer.isShowing();
                    setMixerOwnWindow (false);
                    const bool back = mixerOwnWindow == nullptr && mixer.getParentComponent() == this && ! mixer.isVisible();
                    check (out && back, "mixer in its own window: out " + String (out ? "yes" : "NO") + ", back in the main window " + String (back ? "yes" : "NO"));
                }

                // (309) Duplicate Time: clips A 1-3 s and B 3.5-5 s, locators 2-4 s -> A's 2-3 part again at 4-5, B's 3.5-4
                // part at 5.5-6, and B's own 4-5 part moved right to 6-7
                if (t != nullptr)
                {
                    auto& tr = e.getTransport();
                    const auto keepLoop = tr.getLoopRange();
                    auto ma = t->insertMIDIClip ("dtA", { te::TimePosition::fromSeconds (1.0), te::TimePosition::fromSeconds (3.0) }, nullptr);
                    auto mb = t->insertMIDIClip ("dtB", { te::TimePosition::fromSeconds (3.5), te::TimePosition::fromSeconds (5.0) }, nullptr);
                    tr.setLoopRange ({ te::TimePosition::fromSeconds (2.0), te::TimePosition::fromSeconds (4.0) });
                    const int n = pasteTimeRange (tr.getLoopRange(), tr.getLoopRange().getEnd(), "Duplicate Time");
                    auto has = [&] (const String& name, double s0, double s1)
                    {
                        for (auto* c : t->getClips())
                            if (c->getName() == name && std::abs (c->getPosition().getStart().inSeconds() - s0) < 1e-3 && std::abs (c->getPosition().getEnd().inSeconds() - s1) < 1e-3) return true;
                        return false;
                    };
                    const bool ok = n >= 2 && has ("dtA", 4.0, 5.0) && has ("dtB", 5.5, 6.0) && has ("dtB", 6.0, 7.0) && has ("dtA", 1.0, 3.0);
                    String got;
                    for (auto* c : t->getClips()) if (c->getName().startsWith ("dt")) got << c->getName() << " " << String (c->getPosition().getStart().inSeconds(), 2) << "-" << String (c->getPosition().getEnd().inSeconds(), 2) << "  ";
                    e.getUndoManager().undoCurrentTransactionOnly();
                    { Array<te::Clip*> gone; for (auto* c : t->getClips()) if (c->getName().startsWith ("dt")) gone.add (c); for (auto* c : gone) c->removeFromParent(); }
                    tr.setLoopRange (keepLoop);
                    ignoreUnused (ma, mb);
                    check (ok, "Duplicate Time on every track: " + String (n) + " copies; " + got.trim());
                }

                // (307) mouse actions: the table's answers, then a real Option-drag on a clip set to "Copy and move"
                // (the user's own table put back after)
                if (t != nullptr)
                {
                    const auto keep = Settings::get().getValue ("mouseActions");
                    MouseActions::resetAll();
                    const ModifierKeys lb (ModifierKeys::leftButtonModifier);
                    const ModifierKeys altL (ModifierKeys::leftButtonModifier | ModifierKeys::altModifier);
                    const bool standard = MouseActions::resolve ("clip", altL).mods == altL && MouseActions::resolve ("clip", altL).special == 0;
                    MouseActions::set ("clip", MouseActions::alt, "copy");
                    MouseActions::set ("clipEdge", MouseActions::alt, "trim");
                    MouseActions::set ("note", MouseActions::cmd, "toggle");       // = the standard: not kept as a change
                    MouseActions::set ("ruler", MouseActions::alt, "play");
                    MouseActions::set ("automation", MouseActions::none, "timeOnly");
                    MouseActions::load();
                    // a fader set to "Back to 0 dB" on a plain click
                    bool faderReset = false;
                    {
                        MouseActions::set ("fader", MouseActions::none, "zero");
                        MouseActions::TableSlider<Slider> fs (Slider::LinearVertical, Slider::NoTextBox);
                        fs.mousePlace = "fader"; fs.setRange (0.0, 1.0); fs.setDoubleClickReturnValue (true, 0.75); fs.setValue (0.2); fs.setSize (30, 200);
                        auto src = Desktop::getInstance().getMainMouseSource();
                        MouseEvent me (src, { 15.0f, 180.0f }, lb, 1.0f, 0, 0, 0, 0, &fs, &fs, Time::getCurrentTime(), { 15.0f, 180.0f }, Time::getCurrentTime(), 1, false);
                        fs.mouseDown (me); fs.mouseUp (me);
                        faderReset = std::abs (fs.getValue() - 0.75) < 1e-9;
                        MouseActions::set ("fader", MouseActions::none, "move");
                    }
                    auto rc = MouseActions::resolve ("clip", altL), re = MouseActions::resolve ("clipEdge", altL);
                    const bool table = rc.special == MouseActions::copyMove && ! rc.mods.isAltDown() && rc.mods.isLeftButtonDown()
                                    && re.special == 0 && ! re.mods.isAltDown()
                                    && MouseActions::changedCount ("clip") == 1 && MouseActions::changedCount ("note") == 0
                                    && MouseActions::resolve ("clip", ModifierKeys (ModifierKeys::rightButtonModifier | ModifierKeys::altModifier)).mods.isAltDown()
                                    && MouseActions::resolve ("clip", lb).mods == lb
                                    && MouseActions::resolve ("ruler", altL).special == MouseActions::playFromHere
                                    && MouseActions::resolve ("automation", lb).special == MouseActions::timeOnly
                                    && MouseActions::resolve ("lane", altL).mods.isAltDown()            // standard row: as before
                                    && MouseActions::places().size() == 11 && faderReset;
                    { MouseActions::View v; v.setSize (1100, 560); v.show (0); }

                    // a MIDI clip at 4 s, Option-dragged 40 px to the right: the clip moves, a copy stays at 4 s
                    int copies = 0; bool movedOn = false, copyAt4 = false; String why;
                    auto mc = t->insertMIDIClip ("ma307", { te::TimePosition::fromSeconds (4.0), te::TimeDuration::fromSeconds (2.0) }, nullptr);
                    MessageManager::getInstance()->runDispatchLoopUntil (300);
                    ClipView* cv = nullptr;
                    std::function<void (Component&)> find = [&] (Component& c) { for (auto* ch : c.getChildren()) { if (auto* v = dynamic_cast<ClipView*> (ch); v != nullptr && &v->getClipRef() == mc.get()) cv = v; find (*ch); } };
                    find (arrange);
                    if (mc == nullptr) why = "no clip";
                    else if (cv == nullptr) why = "no clip view";
                    else
                    {
                        auto src = Desktop::getInstance().getMainMouseSource();
                        const Point<float> d ((float) cv->getWidth() * 0.5f, (float) cv->getHeight() - 4.0f);
                        auto ev = [&] (Point<float> p, bool dragged) { return MouseEvent (src, p, altL, 1.0f, 0, 0, 0, 0, cv, cv, Time::getCurrentTime(), d, Time::getCurrentTime(), 1, dragged); };
                        cv->mouseDown (ev (d, false));
                        for (int st = 1; st <= 8; ++st) cv->mouseDrag (ev (d.translated (5.0f * st, 0), true));
                        cv->mouseUp (ev (d.translated (40.0f, 0), true));
                        MessageManager::getInstance()->runDispatchLoopUntil (300);
                        for (auto* c : t->getClips())
                            if (c->getName() == "ma307")
                            {
                                ++copies;
                                if (std::abs (c->getPosition().getStart().inSeconds() - 4.0) < 1e-6) copyAt4 = true;
                                else movedOn = true;
                            }
                        why << copies << " clips, one still at 4 s " << (copyAt4 ? "yes" : "NO") << ", one moved " << (movedOn ? "yes" : "NO");
                    }
                    { Array<te::Clip*> gone; for (auto* c : t->getClips()) if (c->getName() == "ma307") gone.add (c); for (auto* c : gone) c->removeFromParent(); }
                    Settings::get().setValue ("mouseActions", keep);
                    MouseActions::load();
                    check (standard && table && copies == 2 && copyAt4 && movedOn,
                           "mouse actions: standard passes through " + String (standard ? "yes" : "NO") + ", table " + String (table ? "yes" : "NO")
                           + "; Option-drag set to Copy and move: " + why);
                }

                // Track Manager: every audio / folder track listed; hide in the arrange / mixer, mute, a column for all
                if (t != nullptr)
                {
                    TrackManager tm (project);
                    tm.refresh();
                    int n = 0; for (auto* x : te::getAllTracks (e)) if (dynamic_cast<te::AudioTrack*> (x) || dynamic_cast<te::FolderTrack*> (x)) ++n;
                    const int row = tm.listed.indexOf (te::Track::Ptr (t.get()));
                    tm.clickCell (row, TrackManager::cArrange);
                    const bool hidden = ! TrackVis::inArrange (*t) && ! visibleTracks (e, arrange.view).contains (t.get());
                    tm.clickCell (row, TrackManager::cArrange);
                    const bool back = TrackVis::inArrange (*t) && visibleTracks (e, arrange.view).contains (t.get());
                    tm.clickCell (row, TrackManager::cMixer);
                    const bool mixHidden = ! TrackVis::inMixer (*t);
                    tm.clickCell (row, TrackManager::cMixer);
                    tm.clickCell (row, TrackManager::cMute);
                    const bool muted = t->isMuted (false);
                    tm.clickCell (row, TrackManager::cMute);
                    check (tm.listed.size() == n && row >= 0 && hidden && back && mixHidden && TrackVis::inMixer (*t) && muted && ! t->isMuted (false),
                           "Track Manager: " + String (tm.listed.size()) + " of " + String (n) + " tracks listed; hide / show in the arrange " + String (hidden && back ? "works" : "FAILS")
                           + ", in the mixer " + String (mixHidden ? "works" : "FAILS") + ", mute " + String (muted ? "works" : "FAILS"));
                }
                if (t != nullptr) e.deleteTrack (t.get());
            }

            // settings: reset, number range, search, export / import
            st.set ("track.height", 500.0);
            bool clamp = std::abs (st.getDouble ("track.height") - 220.0) < 0.01;
            st.reset ("track.height");
            bool resetOk = st.isDefault ("track.height") && std::abs (st.getDouble ("track.height") - 62.0) < 0.01;
            PrefsUI::SettingsWindow w;
            w.setSearch ("pan law");
            auto found = w.numVisibleRows();
            w.setSearch ("zzzz-no-such");
            auto none = w.numVisibleRows();
            auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_prefs.json");
            st.set ("recent.count", 7.0);
            st.exportTo (tmp);
            st.set ("recent.count", 20.0);
            auto imported = st.importFrom (tmp);
            bool ie = (int) st.getDouble ("recent.count") == 7;
            st.reset ("recent.count");
            check (clamp && resetOk && found >= 1 && none == 0 && ie && imported > 0,
                   "settings: range clamp, reset, search (" + String (found) + " for 'pan law'), export / import (" + String (imported) + " settings)");

            // migration from the old settings: Only-while-recording -> Metronome plays, loudness list id -> index
            auto& pf = Settings::get();
            pf.setValue ("prefs.version", 1);
            pf.setValue ("clickRecordOnly", true); pf.removeValue ("metronome.when");
            pf.setValue ("lufsTarget", 3); pf.removeValue ("loud.target");
            st.migrate();
            bool mig = st.getInt ("metronome.when") == 1 && st.getInt ("loud.target") == 2 && pf.getIntValue ("prefs.version") == Prefs::Store::currentVersion
                       && Settings::appDataDir().getChildFile ("Settings backups").getNumberOfChildFiles (File::findFiles) > 0;
            st.reset ("metronome.when"); st.reset ("loud.target");
            check (mig, "settings migration: old values kept in the new settings, backup made first");
        }
        // Word Stretch: three sung "words" (0.50 s, a late one at 1.10 s, 1.75 s); a click on the late one pulls it onto the beat,
        // the anchors at its neighbours keep the other two exactly where they were
        {
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_flex"); dir.createDirectory();
            auto f = dir.getChildFile ("words.wav"); f.deleteFile();
            const double words[] = { 0.50, 1.10, 1.75 };
            {
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                AudioBuffer<float> b (1, 44100 * 3); b.clear();
                for (auto wd : words)
                    for (int i = (int) (wd * 44100); i < (int) ((wd + 0.35) * 44100); ++i)
                        b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * 220.0 * i / 44100.0));
                if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            t->setName ("Lead Vocal");                                  // a voice: Soloist, as for a real vocal
            auto beat = e.tempoSequence.toTime (te::BeatPosition::fromBeats (1.0)).inSeconds();
            auto gridAt = std::round (1.1 / beat) * beat;
            std::vector<double> onsets;
            String found;
            bool singleOk = false;
            if (auto c = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("words", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (3.0) }, {} }, false).get()))
            {
                auto hits = Tools::sourceTransients (*c);
                for (auto h : hits) found << String (h, 3) << " ";
                const int before = c->getWarpTime() ? c->getWarpTimeManager().getMarkers().size() : 2;
                Settings::get().setValue ("flex.anchors", false);
                StretchMarkers::flexInsert (*c, 1.12, hits);
                singleOk = c->getWarpTimeManager().getMarkers().size() == before + 1;          // one click = one marker
                for (int m = c->getWarpTimeManager().getMarkers().size() - 2; m >= 1; --m) c->getWarpTimeManager().removeMarker (m);
                Settings::get().setValue ("flex.anchors", true);                               // (the anchored variant, measured below)
                auto idx = StretchMarkers::flexInsert (*c, 1.12, hits, beat);   // (a beat around the word: its neighbours stay)
                Settings::get().removeValue ("flex.anchors");
                auto& wtm = c->getWarpTimeManager();
                // the word's marker sits on its transient; pull it to the beat (what a click without dragging does)
                auto& ms = wtm.getMarkers();
                if (isPositiveAndBelow (idx, ms.size()))
                {
                    // flexInsert takes the click as given; the view snaps the click to the transient first
                    wtm.removeMarker (idx);
                    double snap = 1.12;
                    for (auto h : hits) if (std::abs (h - 1.12) < 0.04) snap = h;
                    idx = StretchMarkers::insertAt (*c, snap);
                    wtm.moveMarker (idx, te::TimePosition::fromSeconds (gridAt));
                }
                te::Renderer::Parameters p (e);
                p.destFile = dir.getChildFile ("flexed.wav"); p.destFile.deleteFile();
                p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                p.bitDepth = 24; p.sampleRateForAudio = 44100;
                p.time = { te::TimePosition(), te::TimePosition::fromSeconds (3.0) };
                juce::BigInteger only; only.setBit (te::getAllTracks (e).indexOf (t.get()));
                p.tracksToDo = only;
                String err;
                auto out = RenderView::render (p, err);
                AudioFormatManager fm; fm.registerBasicFormats();
                if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (out) })
                {
                    AudioBuffer<float> bb (1, (int) r->lengthInSamples);
                    r->read (&bb, 0, bb.getNumSamples(), 0, true, false);
                    bool on = false; int quiet = 0;
                    for (int i = 0; i < bb.getNumSamples(); ++i)
                    {
                        auto loud = std::abs (bb.getSample (0, i)) > 0.1f;
                        if (loud && ! on) { onsets.push_back (i / 44100.0); on = true; quiet = 0; }
                        if (! loud && on && ++quiet > 2000) on = false;
                        if (loud) quiet = 0;
                    }
                }
            }
            bool ok = singleOk && onsets.size() == 3 && std::abs (onsets[0] - 0.50) < 0.012 && std::abs (onsets[1] - gridAt) < 0.02 && std::abs (onsets[2] - 1.75) < 0.012;
            String got; for (auto o : onsets) got << String (o, 3) << " ";
            check (ok, "Word Stretch: a late word goes onto the beat (" + String (gridAt, 3) + " s), the words around it stay (onsets " + got + "; transients " + found + ")");
            t->state.getParent().removeChild (t->state, nullptr);
        }
        // stretch marker on a late note: a burst that starts at 1.10 s, marker there -> it now starts on the grid at 1.00 s
        {
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_marker"); dir.createDirectory();
            auto f = dir.getChildFile ("late.wav"); f.deleteFile();
            {
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                AudioBuffer<float> b (1, 88200); b.clear();
                for (int i = 48510; i < 88200; ++i) b.setSample (0, i, 0.5f * (float) std::sin (MathConstants<double>::twoPi * 440.0 * i / 44100.0));
                if (w) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            auto beat = e.tempoSequence.toTime (te::BeatPosition::fromBeats (1.0)).inSeconds();
            auto gridAt = std::round (1.1 / beat) * beat;            // nearest beat to 1.10 s
            double onset = -1;
            if (auto c = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("late", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (2.0) }, {} }, false).get()))
            {
                StretchMarkers::placeAndPull (*c, 1.10, gridAt);
                te::Renderer::Parameters p (e);
                p.destFile = dir.getChildFile ("pulled.wav"); p.destFile.deleteFile();
                p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                p.bitDepth = 24; p.sampleRateForAudio = 44100;
                p.time = { te::TimePosition(), te::TimePosition::fromSeconds (2.0) };
                juce::BigInteger only; only.setBit (te::getAllTracks (e).indexOf (t.get()));
                p.tracksToDo = only;
                String err;
                auto out = RenderView::render (p, err);
                AudioFormatManager fm; fm.registerBasicFormats();
                if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (out) })
                {
                    AudioBuffer<float> bb (1, (int) r->lengthInSamples);
                    r->read (&bb, 0, bb.getNumSamples(), 0, true, false);
                    for (int i = 22050; i < bb.getNumSamples(); ++i) if (std::abs (bb.getSample (0, i)) > 0.1f) { onset = i / 44100.0; break; }
                }
            }
            check (std::abs (onset - gridAt) < 0.025, "stretch marker pulls a late note onto the grid (" + String (gridAt, 3) + " s): starts at " + String (onset, 3) + " s");
            t->state.getParent().removeChild (t->state, nullptr);
        }
        // Max Bridge (Intel VST3 host): a real helper process with its built-in test plugin (gain 0.5)
        {
            BridgedVST3Format fmt;
            OwnedArray<PluginDescription> found;
            fmt.findAllTypesForFile (found, "test:gain");
            String info = "scan found " + String (found.size());
            bool ok = false;
            if (found.size() == 1)
            {
                std::unique_ptr<AudioPluginInstance> inst;
                String err;
                fmt.createPluginInstance (*found[0], 44100.0, 256, [&] (std::unique_ptr<AudioPluginInstance> p, const String& e2) { inst = std::move (p); err = e2; });
                if (inst != nullptr)
                {
                    inst->setNonRealtime (true);              // exact: wait for each block (the output is still pipelined)
                    inst->prepareToPlay (44100.0, 256);
                    AudioBuffer<float> b (2, 256); MidiBuffer m;
                    auto run = [&] (int blocks) { for (int k = 0; k < blocks; ++k) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 256; ++i) b.setSample (c, i, 0.8f); m.clear(); inst->processBlock (b, m); } };
                    run (4);
                    auto half = b.getSample (0, 100);
                    auto* gp = inst->getParameters()[0];
                    gp->setValue (1.0f);
                    run (4);
                    auto full = b.getSample (1, 200);
                    MemoryBlock st; inst->getStateInformation (st);
                    gp->setValue (0.25f);
                    run (4);
                    inst->setStateInformation (st.getData(), (int) st.getSize());
                    run (4);
                    auto restored = b.getSample (0, 10);
                    auto lat = inst->getLatencySamples();
                    auto* bp = dynamic_cast<BridgedPlugin*> (inst.get());
                    bool survived = false;
                    if (bp != nullptr)
                    {
                        bp->killSlaveForTest();
                        for (int w = 0; w < 60 && ! bp->hasCrashed(); ++w) Thread::sleep (50);
                        inst->setNonRealtime (false);
                        run (2);                               // must not hang or crash: the plugin is bypassed
                        survived = bp->hasCrashed() && std::abs (b.getSample (0, 5) - 0.8f) < 0.001f;
                    }
                    ok = std::abs (half - 0.4f) < 0.001f && std::abs (full - 0.8f) < 0.001f && std::abs (restored - 0.8f) < 0.001f
                         && gp->getName (32) == "Gain" && inst->getName() == "Test Gain" && lat == 256 + 64 && survived;
                    info = "0.8 in -> " + String (half, 3) + " at gain 0.5, " + String (full, 3) + " at 1.0, state restored " + String (restored, 3)
                         + ", latency " + String (lat) + ", killed helper -> " + (survived ? "bypassed" : "NOT handled");
                }
                else info = "load failed: " + err;
            }
            check (ok, "Max Bridge runs a plugin in its own process (" + info + ")");
        }
        // Max Bridge, VST2 (our own host, no SDK): the test plugin (gain, 32 samples latency, MIDI echo +12 semitones)
        {
            ::setenv ("MAXBRIDGE_FORCE_ALL", "1", 1);
            auto so = File::getSpecialLocation (File::currentExecutableFile).getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("TestVst2Gain.so");
            if (auto env = SystemStats::getEnvironmentVariable ("MAXBRIDGE_TEST_VST2", {}); env.isNotEmpty()) so = File (env);
            BridgedFormat fmt (MaxBridge::vst2);
            OwnedArray<PluginDescription> found;
            fmt.findAllTypesForFile (found, so.getFullPathName());
            String info = "scan found " + String (found.size()) + " in " + so.getFileName();
            bool ok = false;
            if (found.size() == 1)
            {
                std::unique_ptr<AudioPluginInstance> inst;
                String err;
                fmt.createPluginInstance (*found[0], 48000.0, 128, [&] (std::unique_ptr<AudioPluginInstance> p, const String& e2) { inst = std::move (p); err = e2; });
                if (inst != nullptr)
                {
                    inst->setNonRealtime (true);
                    inst->prepareToPlay (48000.0, 128);
                    AudioBuffer<float> b (2, 128); MidiBuffer m;
                    int notesBack = 0, noteNum = -1;
                    for (int k = 0; k < 6; ++k)
                    {
                        for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) b.setSample (c, i, 0.6f);
                        m.clear();
                        if (k == 0) m.addEvent (MidiMessage::noteOn (1, 60, (uint8) 100), 10);
                        inst->processBlock (b, m);
                        for (auto e2 : m) { auto mm = e2.getMessage(); if (mm.isNoteOn()) { ++notesBack; noteNum = mm.getNoteNumber(); } }
                    }
                    auto half = b.getSample (0, 64);
                    inst->getParameters()[0]->setValue (1.0f);
                    for (int k = 0; k < 4; ++k) { for (int c = 0; c < 2; ++c) for (int i = 0; i < 128; ++i) b.setSample (c, i, 0.6f); m.clear(); inst->processBlock (b, m); }
                    auto full = b.getSample (1, 64);
                    MemoryBlock st; inst->getStateInformation (st);
                    inst->getParameters()[0]->setValue (0.1f);
                    inst->setStateInformation (st.getData(), (int) st.getSize());
                    auto restoredParam = inst->getParameters()[0]->getValue();
                    auto lat = inst->getLatencySamples();
                    ok = found[0]->name == "Test VST2 Gain" && std::abs (half - 0.3f) < 0.001f && std::abs (full - 0.6f) < 0.001f
                         && std::abs (restoredParam - 1.0f) < 0.001f && lat == 128 + 32 && notesBack == 1 && noteNum == 72;
                    info = "0.6 in -> " + String (half, 3) + " / " + String (full, 3) + ", state param " + String (restoredParam, 2)
                         + ", latency " + String (lat) + ", MIDI note 60 -> " + String (notesBack) + " note(s) back, number " + String (noteNum);
                }
                else info = "load failed: " + err;
            }
            ::unsetenv ("MAXBRIDGE_FORCE_ALL");
            check (ok, "Max Bridge hosts a VST2 plugin, no SDK (" + info + ")");
        }
        // Max Bridge stress: 6 instances (6 helper processes) at once, every one exact
        {
            BridgedVST3Format fmt;
            OwnedArray<PluginDescription> found;
            fmt.findAllTypesForFile (found, "test:gain");
            std::vector<std::unique_ptr<AudioPluginInstance>> insts;
            if (found.size() == 1)
                for (int i = 0; i < 6; ++i)
                    fmt.createPluginInstance (*found[0], 44100.0, 64, [&] (std::unique_ptr<AudioPluginInstance> p, const String&) { if (p) insts.push_back (std::move (p)); });
            int exact = 0;
            auto t0 = Time::getMillisecondCounterHiRes();
            for (auto& in : insts) { in->setNonRealtime (true); in->prepareToPlay (44100.0, 64); }
            AudioBuffer<float> b (2, 64); MidiBuffer m;
            std::vector<float> last (insts.size());
            for (int k = 0; k < 200; ++k)
                for (size_t j = 0; j < insts.size(); ++j)
                {
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < 64; ++i) b.setSample (c, i, 0.5f);
                    m.clear(); insts[j]->processBlock (b, m);
                    last[j] = b.getSample (0, 32);
                }
            for (auto v : last) if (std::abs (v - 0.25f) < 0.001f) ++exact;
            auto ms = Time::getMillisecondCounterHiRes() - t0;
            check (insts.size() == 6 && exact == 6, "Max Bridge: 6 plugins in 6 helper processes, 200 blocks each, " + String (exact) + "/6 exact (" + String (ms, 0) + " ms)");
        }
        // plugin presets: "Set as default" -> a new instance of the plugin opens with those settings
        {
            BridgedVST3Format fmt;
            OwnedArray<PluginDescription> found;
            fmt.findAllTypesForFile (found, "test:gain");
            String info = "no plugin";
            bool ok = false;
            auto tracks = te::getAudioTracks (e);
            if (! found.isEmpty() && ! tracks.isEmpty())
            {
                project.engine.getPluginManager().knownPluginList.addType (*found[0]);
                PluginChoice ch; ch.xmlType = te::ExternalPlugin::xmlTypeName; ch.desc = *found[0]; ch.name = found[0]->name;
                PluginPresets::defaultFile (ch.desc).deleteFile();
                auto firstPtr = ch.create (e);                                   // keep it alive
                auto first = dynamic_cast<te::ExternalPlugin*> (firstPtr.get());
                if (first != nullptr)
                {
                    tracks.getFirst()->pluginList.insertPlugin (*first, 0, nullptr);
                    auto* pi = first->getAudioPluginInstance();
                    float fresh = pi != nullptr ? pi->getParameters()[0]->getValue() : -1.0f;
                    if (pi != nullptr) pi->getParameters()[0]->setValueNotifyingHost (0.25f);
                    Thread::sleep (50);
                    PluginPresets::save (*first, PluginPresets::defaultFile (ch.desc));
                    auto secondPtr = ch.create (e);
                    auto second = dynamic_cast<te::ExternalPlugin*> (secondPtr.get());
                    float opened = -1.0f;
                    if (second != nullptr)
                    {
                        tracks.getFirst()->pluginList.insertPlugin (*second, 1, nullptr);
                        if (auto* p2 = second->getAudioPluginInstance()) opened = p2->getParameters()[0]->getValue();
                        second->deleteFromParent();
                    }
                    first->deleteFromParent();
                    PluginPresets::defaultFile (ch.desc).deleteFile();
                    ok = std::abs (fresh - 0.5f) < 0.001f && std::abs (opened - 0.25f) < 0.001f;
                    info = "new instance " + String (fresh, 2) + ", after Set as default (0.25): " + String (opened, 2);
                }
            }
            check (ok, "plugin opens with its saved default (" + info + ")");
        }
        // stretch quality on a voice: Soloist vs the polyphonic (phase vocoder) stretcher, measured.
        // A sung vowel (160 Hz, three formants, in syllables) is stretched 1.3x and squeezed 0.8x; for every 20 ms of
        // the result: its pitch, and how closely its waveform matches the original voice (1.0 = identical shape;
        // a phase vocoder's "phasiness" bends the shape of every period)
        {
            const double sr = 44100.0, f0 = 160.0;
            auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxst_voice"); dir.createDirectory();
            auto f = dir.getChildFile ("voice.wav"); f.deleteFile();
            AudioBuffer<float> orig (1, (int) (sr * 3.0));
            {
                orig.clear();
                double ph = 0;
                struct Res { double f, bw, y1 = 0, y2 = 0, a1 = 0, a2 = 0, g = 0; } rs[3] { { 700, 90 }, { 1220, 110 }, { 2600, 160 } };
                for (auto& r : rs) { auto rr = std::exp (-MathConstants<double>::pi * r.bw / sr); r.a1 = 2 * rr * std::cos (MathConstants<double>::twoPi * r.f / sr); r.a2 = -rr * rr; r.g = 1 - rr; }
                for (int i = 0; i < orig.getNumSamples(); ++i)
                {
                    auto t = i / sr;
                    ph += f0 / sr;
                    auto frac = ph - std::floor (ph);
                    double g = frac < 0.6 ? std::pow (std::sin (MathConstants<double>::pi * frac / 0.6), 2.0) : 0.0;
                    double y = 0;
                    for (auto& r : rs) { auto o = r.g * (g - 0.3) + r.a1 * r.y1 + r.a2 * r.y2; r.y2 = r.y1; r.y1 = o; y += o; }
                    auto syl = std::fmod (t, 0.75);
                    auto env = jlimit (0.0, 1.0, syl / 0.04) * jlimit (0.0, 1.0, (0.68 - syl) / 0.06);
                    orig.setSample (0, i, (float) (0.25 * y * env));
                }
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0));
                if (w) w->writeFromAudioSampleBuffer (orig, 0, orig.getNumSamples());
            }
            auto measure = [&] (te::TimeStretcher::Mode mode, double ratio, double& cents, double& shape, double& lenErr) -> bool
            {
                auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                auto c = dynamic_cast<te::WaveAudioClip*> (t->insertWaveClip ("voice", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (3.0) }, {} }, false).get());
                if (c == nullptr) return false;
                c->setTimeStretchMode (mode);
                ClipView::stretchTo (*c, 3.0 * ratio);
                te::Renderer::Parameters p (e);
                p.destFile = dir.getChildFile ("out.wav"); p.destFile.deleteFile();
                p.audioFormat = project.engine.getAudioFileFormatManager().getWavFormat();
                p.bitDepth = 24; p.sampleRateForAudio = sr;
                p.time = { te::TimePosition(), te::TimePosition::fromSeconds (3.0 * ratio + 0.3) };
                juce::BigInteger only; only.setBit (te::getAllTracks (e).indexOf (t.get()));
                p.tracksToDo = only;
                String err;
                auto out = RenderView::render (p, err);
                t->state.getParent().removeChild (t->state, nullptr);
                AudioFormatManager fm; fm.registerBasicFormats();
                std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (out));
                if (r == nullptr) return false;
                AudioBuffer<float> b (1, (int) r->lengthInSamples);
                r->read (&b, 0, b.getNumSamples(), 0, true, false);
                auto* x = b.getReadPointer (0);
                auto* o = orig.getReadPointer (0);
                const int len = (int) (sr * 0.020);
                std::vector<double> cs, sh;
                for (double tOut = 0.1; tOut < 3.0 * ratio - 0.1; tOut += 0.02)
                {
                    auto tIn = tOut / ratio;
                    auto syl = std::fmod (tIn, 0.75);
                    if (syl < 0.1 || syl > 0.58) continue;                    // the steady middle of each syllable
                    int s0 = (int) (tOut * sr);
                    if (s0 + len + 1000 >= b.getNumSamples()) break;
                    double e0 = 0; for (int i = 0; i < len; ++i) e0 += x[s0 + i] * x[s0 + i];
                    if (e0 < 1.0e-5) continue;
                    // pitch
                    double best = 0; int bestLag = 0;
                    for (int lag = (int) (sr / 400); lag <= (int) (sr / 80); ++lag)
                    {
                        double cc = 0, e1 = 0;
                        for (int i = 0; i < len; ++i) { cc += x[s0 + i] * x[s0 + i + lag]; e1 += x[s0 + i + lag] * x[s0 + i + lag]; }
                        auto v = cc / std::sqrt (e0 * e1 + 1.0e-12);
                        if (v > best) { best = v; bestLag = lag; }
                    }
                    // the shortest lag that is (almost) as good: the period itself, not two periods
                    for (int lag = (int) (sr / 400); lag < bestLag; ++lag)
                    {
                        double cc = 0, e1 = 0;
                        for (int i = 0; i < len; ++i) { cc += x[s0 + i] * x[s0 + i + lag]; e1 += x[s0 + i + lag] * x[s0 + i + lag]; }
                        auto v = cc / std::sqrt (e0 * e1 + 1.0e-12);
                        if (v > 0.93 * best)
                        {
                            // walk to this peak's top
                            while (lag + 1 < bestLag)
                            {
                                double c2 = 0, e2 = 0;
                                for (int i = 0; i < len; ++i) { c2 += x[s0 + i] * x[s0 + i + lag + 1]; e2 += x[s0 + i + lag + 1] * x[s0 + i + lag + 1]; }
                                if (c2 / std::sqrt (e0 * e2 + 1.0e-12) < v) break;
                                v = c2 / std::sqrt (e0 * e2 + 1.0e-12); ++lag;
                            }
                            bestLag = lag; break;
                        }
                    }
                    double lagF = bestLag;
                    cs.push_back (std::abs (1200.0 * std::log2 ((sr / lagF) / f0)));
                    // shape: best match anywhere in the original's steady part of that syllable
                    int c0 = (int) ((std::floor (tIn / 0.75) * 0.75 + 0.1) * sr), c1 = (int) ((std::floor (tIn / 0.75) * 0.75 + 0.55) * sr);
                    double bestS = 0;
                    for (int q = c0; q < c1 && q + len < orig.getNumSamples(); ++q)
                    {
                        double cc = 0, e1 = 0;
                        for (int i = 0; i < len; i += 2) { cc += x[s0 + i] * o[q + i]; e1 += o[q + i] * o[q + i]; }
                        double e0h = 0; for (int i = 0; i < len; i += 2) e0h += x[s0 + i] * x[s0 + i];
                        auto v = cc / std::sqrt (e0h * e1 + 1.0e-12);
                        bestS = jmax (bestS, v);
                    }
                    sh.push_back (bestS);
                }
                if (cs.empty()) return false;
                std::sort (cs.begin(), cs.end());
                cents = cs[cs.size() / 2];
                shape = 0; for (auto v : sh) shape += v; shape /= (double) sh.size();
                // where the sound ends (the last syllable ends at 2.93 s in the original)
                int lastLoud = 0;
                for (int i = 0; i < b.getNumSamples(); ++i) if (std::abs (x[i]) > 0.01f) lastLoud = i;
                lenErr = lastLoud / sr - 2.93 * ratio;
                return true;
            };
            String report;
            bool ok = true;
            for (double ratio : { 1.3, 0.8 })
            {
                double cs = 0, ss = 0, ls = 0, cv = 0, sv = 0, lv = 0;
                bool a1 = measure (te::TimeStretcher::maxSoloist, ratio, cs, ss, ls);
                bool a2 = measure (te::TimeStretcher::signalsmithDefault, ratio, cv, sv, lv);
                report << String (ratio, 1) << "x: Soloist shape " << String (ss, 3) << ", pitch " << String (cs, 1) << " c, end " << String (ls * 1000.0, 0) << " ms | "
                       << "polyphonic shape " << String (sv, 3) << ", pitch " << String (cv, 1) << " c, end " << String (lv * 1000.0, 0) << " ms;  ";
                ok = ok && a1 && a2 && cs < 10.0 && ss > sv && std::abs (ls) < 0.06;
            }
            std::cout << "VOICEQ " << report << std::endl;
            check (ok, "voice stretch: Soloist keeps the voice's shape (" + report.trimEnd() + ")");
        }
        // Customize Toolbar opens (it used to crash on open)
        {
            auto tc = std::make_unique<ToolbarCustomizer> (commands, *toolbar);
            check (tc->getWidth() > 0, "Customize Toolbar opens");
        }
        // Undo History: three changes, back to the first, forward again
        if (auto tracks = te::getAudioTracks (e); ! tracks.isEmpty())
        {
            auto* t = tracks.getFirst();
            auto old = t->getName();
            auto& um = e.getUndoManager();
            for (auto n : { "H1", "H2", "H3" }) { um.beginNewTransaction (String ("Rename ") + n); t->setName (n); }
            UndoHistoryPanel h (project);
            auto rows = h.numRows(), cur = h.currentRow();
            h.goTo (cur - 2);
            auto back = t->getName();
            h.goTo (cur);
            auto fwd = t->getName();
            h.goTo (cur - 3);
            check (back == "H1" && fwd == "H3" && t->getName() == old && rows >= 4,
                   "Undo History (" + String (rows) + " lines, back to " + back + ", forward to " + fwd + ")");
        }
        // FaderPort driver: fader, knob, buttons (messages fed in as if they came from the device)
        if (auto tracks = te::getAudioTracks (e); ! tracks.isEmpty())
        {
            auto* t = tracks.getFirst();
            project.selectTrack (t);
            auto& fp = *faderPort;
            fp.setMode (FaderPortDriver::Mode::pan);
            fp.handle (MidiMessage::noteOn (1, FP::faderTouch, (uint8) 127));
            fp.handle (MidiMessage::pitchWheel (1, 8192));
            fp.handle (MidiMessage::noteOn (1, FP::faderTouch, (uint8) 0));
            auto vol = t->getVolumePlugin()->getSliderPos();
            auto pan0 = t->getVolumePlugin()->getPan();
            fp.handle (MidiMessage::controllerEvent (1, 0x10, 5));
            auto pan1 = t->getVolumePlugin()->getPan();
            bool wasMuted = t->isMuted (false);
            fp.handle (MidiMessage::noteOn (1, FP::mute, (uint8) 127)); fp.handle (MidiMessage::noteOn (1, FP::mute, (uint8) 0));
            bool muted = t->isMuted (false);
            fp.handle (MidiMessage::noteOn (1, FP::mute, (uint8) 127)); fp.handle (MidiMessage::noteOn (1, FP::mute, (uint8) 0));
            // transport: which app command each button calls (no audio device here to really play)
            auto realAction = fp.action;
            StringArray called;
            fp.action = [&called] (const char* a) { called.add (a); };
            for (int n : { (int) FP::play, (int) FP::stop, (int) FP::record, (int) FP::loop, (int) FP::click, (int) FP::next, (int) FP::prev })
                { fp.handle (MidiMessage::noteOn (1, n, (uint8) 127)); fp.handle (MidiMessage::noteOn (1, n, (uint8) 0)); }
            fp.action = realAction;
            bool played = called.joinIntoString (",") == "playStop,goStart,record,toggleLoop,toggleClick,nextTrack,prevTrack";
            bool stopped = true;
            fp.handle (MidiMessage::controllerEvent (1, 0x10, 0x40 | 5));
            t->getVolumePlugin()->setPan (pan0);
            check (std::abs (vol - 0.5f) < 0.01f && pan1 > pan0 + 0.05f && muted != wasMuted && t->isMuted (false) == wasMuted && played && stopped,
                   "FaderPort: fader " + String (vol, 3) + ", knob pan " + String (pan0, 2) + " -> " + String (pan1, 2)
                   + ", mute, buttons " + called.joinIntoString (","));
        }
        // AI melody: notes on the selected instrument track, all of them in the key
        {
            te::AudioTrack* synth = nullptr;
            for (auto t : te::getAudioTracks (e)) if (t->getName() == "Synth") synth = t;
            if (synth != nullptr)
            {
                project.selectTrack (synth);
                int before = synth->getClips().size();
                aiMelody();
                te::MidiClip* mc = nullptr;
                for (auto c : synth->getClips()) if (c->getName() == "AI Melody") mc = dynamic_cast<te::MidiClip*> (c);
                auto k = AI::Gen::projectKey (e);
                auto sc = AI::Gen::scaleOf (k.minor);
                int n = 0, outOfKey = 0;
                if (mc != nullptr)
                    for (auto nt : mc->getSequence().getNotes())
                    {
                        ++n;
                        bool in = false;
                        for (int d = 0; d < 7; ++d) if ((nt->getNoteNumber() - k.root - sc[d]) % 12 == 0) in = true;
                        if (! in) ++outOfKey;
                    }
                check (mc != nullptr && synth->getClips().size() == before + 1 && n >= 8 && outOfKey == 0,
                       "AI melody (" + String (n) + " notes, " + String (outOfKey) + " out of key)");
            }
            else check (false, "demo Synth track");
        }
        // stream to devices: the page, the WebSocket handshake, and the analyzer's exact peak
        {
            auto& srv = StreamNet::Server::get();
            auto started = srv.start();
            check (started, "stream server starts (port " + String (srv.getPort()) + ")");
            StreamingSocket a;
            String page;
            if (a.connect ("127.0.0.1", srv.getPort(), 2000))
            {
                String req = "GET /?m=spec HTTP/1.1\r\nHost: x\r\n\r\n";
                a.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8());
                char buf[8192];
                for (int k = 0; k < 40 && page.length() < 20000; ++k)
                {
                    if (a.waitUntilReady (true, 100) <= 0) continue;
                    auto n = a.read (buf, sizeof (buf), false);
                    if (n <= 0) break;
                    page += String::fromUTF8 (buf, n);
                }
            }
            check (page.contains ("200 OK") && page.contains ("MAX STUDIO"), "stream page is served");
            StreamingSocket w;
            String resp;
            if (w.connect ("127.0.0.1", srv.getPort(), 2000))
            {
                String req = "GET /ws?audio=0&spec=1 HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
                w.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8());
                char buf[1024];
                for (int k = 0; k < 30 && ! resp.contains ("\r\n\r\n"); ++k)
                    if (w.waitUntilReady (true, 100) > 0) { auto n = w.read (buf, sizeof (buf), false); if (n <= 0) break; resp += String::fromUTF8 (buf, n); }
            }
            // RFC 6455's own example key / answer
            check (resp.contains ("101") && resp.contains ("s3pPLMBiTxaQ9kYGzzhZRbK+xOo="), "WebSocket handshake for the phone");
            w.close(); a.close();
            srv.stop();
            // a 1 kHz tone must read 1000 Hz (not the nearest point of the scale)
            auto& hq = HQSpectrum::get();
            hq.prepare (48000.0);
            hq.users = 1;
            std::vector<float> l (480), d, h;
            double ph = 0;
            for (int blk = 0; blk < 60; ++blk)
            {
                for (auto& v : l) { v = 0.5f * (float) std::sin (ph); ph += MathConstants<double>::twoPi * 1000.0 / 48000.0; }
                hq.push (l.data(), nullptr, 480);
                hq.update (d, h);
            }
            hq.users = 0;
            auto pk = hq.getPeaks()[0];
            check (std::abs (pk.hz - 1000.0f) < 1.0f && std::abs (pk.db + 6.0f) < 1.0f, "analyzer: 1 kHz tone at " + String (pk.hz, 1) + " Hz, " + String (pk.db, 1) + " dB");
        }
        // mixer strips: moving a fader or a plugin knob does not lay the strip out again; adding a plugin does
        {
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            ChannelStrip strip (project, ChannelStrip::Style::mixer);
            strip.setBounds (0, 0, 96, 700);
            strip.setTrack (t.get(), false);
            strip.flushUpdates();
            auto eqPlug = e.getPluginCache().createNewPlugin (te::EqualiserPlugin::xmlTypeName, {});
            t->pluginList.insertPlugin (eqPlug, 0, nullptr);
            strip.flushUpdates();
            const int before = ChannelStrip::layoutCount;
            auto vp = t->getVolumePlugin();
            for (int i = 0; i < 200; ++i)
            {
                if (vp) vp->setVolumeDb (-20.0f + i * 0.1f);
                if (auto eq = dynamic_cast<te::EqualiserPlugin*> (eqPlug.get())) eq->loGainValue = (float) (i % 20 - 10);
                strip.flushUpdates();
            }
            const int forKnobs = ChannelStrip::layoutCount - before;
            t->pluginList.insertPlugin (e.getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {}), 1, nullptr);
            strip.flushUpdates();
            const int forAdd = ChannelStrip::layoutCount - before - forKnobs;
            check (forKnobs == 0 && forAdd == 1, "mixer strip: 400 fader / knob changes -> " + String (forKnobs) + " layouts (want 0), plugin added -> " + String (forAdd) + " (want 1)");
            strip.setTrack (nullptr, false);
            e.deleteTrack (t.get());
        }
        // saving in the background: a big project (40 tracks x 1500 notes) holds the screen only for the copy
        {
            Array<te::AudioTrack*> added;
            for (int k = 0; k < 40; ++k)
            {
                auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                added.add (t.get());
                if (auto mc = t->insertMIDIClip ({ te::TimePosition(), te::TimePosition::fromSeconds (60.0) }, nullptr))
                    for (int n = 0; n < 1500; ++n) mc->getSequence().addNote (36 + n % 48, te::BeatPosition::fromBeats (n * 0.125), te::BeatDuration::fromBeats (0.1), 90, 0, nullptr);
            }
            auto f1 = File::getSpecialLocation (File::tempDirectory).getChildFile ("ms_savetest_sync.maxs");
            auto f2 = File::getSpecialLocation (File::tempDirectory).getChildFile ("ms_savetest_bg.maxs");
            f2.deleteFile();
            auto t0 = Time::getMillisecondCounterHiRes();
            project.writeNow (f1, false);
            auto syncMs = Time::getMillisecondCounterHiRes() - t0;
            project.writeInBackground (f2, false);
            auto bgMs = project.lastMessageThreadSaveMs;
            project.waitForWrites();
            const bool same = f2.existsAsFile() && std::abs (f2.getSize() - f1.getSize()) < 64;
            check (same && bgMs < syncMs * 0.5, "background save: screen held " + String (bgMs, 1) + " ms instead of " + String (syncMs, 1)
                   + " ms, file " + String (same ? "identical size" : "DIFFERENT") + " (" + File::descriptionOfSizeInBytes (f1.getSize()) + ")");
            for (auto t : added) e.deleteTrack (t);
            f1.deleteFile(); f2.deleteFile();
        }
        // click-free edits: a new audio clip gets 5 ms fades; undo / redo leaves them alone
        {
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("ms_fade.wav");
            {
                AudioBuffer<float> b (1, 44100); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.3f * std::sin (i * 0.05f));
                WavAudioFormat wav; f.deleteFile();
                std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0));
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            te::WaveAudioClip::Ptr c = t->insertWaveClip ("fade", f, { { te::TimePosition(), te::TimeDuration::fromSeconds (1.0) }, {} }, false);
            MessageManager::getInstance()->runDispatchLoopUntil (50);
            const bool faded = c != nullptr && std::abs (c->getFadeIn().inSeconds() - 0.005) < 1e-6 && std::abs (c->getFadeOut().inSeconds() - 0.005) < 1e-6;
            check (faded, "new audio clip gets 5 ms fades (in " + String (c ? c->getFadeIn().inSeconds() * 1000.0 : -1.0, 1) + " ms)");
            e.deleteTrack (t.get());
        }
        // pre-roll trims the recorded clip to where recording was started, the audio stays in sync (hidden head)
        {
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("ms_preroll.wav");
            { WavAudioFormat wav; AudioBuffer<float> b (1, 44100 * 8); b.clear(); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.1f * (float) std::sin (i * 0.05));
              f.deleteFile(); std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100, 1, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            bool ok = false;
            if (auto c = t->insertWaveClip ("rec", f, { { te::TimePosition::fromSeconds (2.0), te::TimeDuration::fromSeconds (8.0) }, {} }, false))
            {
                c->setStart (te::TimePosition::fromSeconds (6.0), true, false);
                auto p = c->getPosition();
                ok = std::abs (p.getStart().inSeconds() - 6.0) < 1e-6 && std::abs (p.getOffset().inSeconds() - 4.0) < 1e-6 && std::abs (p.getEnd().inSeconds() - 10.0) < 1e-6;
            }
            check (ok, "pre-roll: the recorded clip starts where recording started, audio in sync");
            e.deleteTrack (t.get());
        }
        // chord track: chords read from audio (piano + bass, starting at bar 2), checked beat by beat
        {
            auto& ts = e.tempoSequence;
            const double sr = 44100.0;
            const char* prog[] = { "C", "G", "Am", "F", "Dm7", "G7", "C/E", "F" };
            const double startBeat = 4;
            const double t0 = ts.toTime (te::BeatPosition::fromBeats (startBeat)).inSeconds();
            const double t1 = ts.toTime (te::BeatPosition::fromBeats (startBeat + 8 * 4)).inSeconds();
            AudioBuffer<float> b (1, (int) ((t1 - t0 + 0.5) * sr)); b.clear();
            auto tone = [&] (double ts0, double dur, int midi, float amp)
            {
                auto f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
                for (int i = (int) (ts0 * sr); i < jmin (b.getNumSamples(), (int) ((ts0 + dur) * sr)); ++i)
                {
                    double t = i / sr - ts0, env = std::exp (-t / 0.9) * jmin (1.0, t * 200.0) * jmin (1.0, (dur - t) * 50.0), v = 0;
                    for (int h = 1; h <= 5; ++h) v += std::sin (MathConstants<double>::twoPi * f * h * t) / std::pow (h, 1.3);
                    b.addSample (0, i, (float) (amp * env * v));
                }
            };
            for (int c = 0; c < 8; ++c)
                for (int beat = 0; beat < 4; ++beat)
                {
                    auto bt = startBeat + c * 4 + beat;
                    auto s0 = ts.toTime (te::BeatPosition::fromBeats (bt)).inSeconds() - t0;
                    auto s1 = ts.toTime (te::BeatPosition::fromBeats (bt + 1)).inSeconds() - t0;
                    auto notes = Chords::notesOf (prog[c]);
                    if (beat % 2 == 0) for (auto n : notes) { int m = 60 + n % 12; if (m > 67) m -= 12; tone (s0, (s1 - s0) * 2, m, 0.08f); }
                    tone (s0, (s1 - s0) * 0.9, 36 + Chords::bassOf (prog[c]), 0.14f);
                }
            auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("ms_chords.wav");
            f.deleteFile();
            { WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), sr, 1, 16, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            int ok = 0; String got;
            if (auto c = t->insertWaveClip ("chords", f, { { te::TimePosition::fromSeconds (t0), te::TimeDuration::fromSeconds (t1 - t0) }, {} }, false))
            {
                Array<te::WaveAudioClip*> clips; clips.add (c.get());
                Chords::detect (e, clips);
                auto l = Chords::list (e, false);
                for (int beat = 0; beat < 32; ++beat)
                {
                    String name;
                    for (auto ch : l) if ((double) ch[Chords::beatID] <= startBeat + beat + 0.25 && startBeat + beat + 0.25 < (double) ch[Chords::beatID] + (double) ch[Chords::lenID]) name = ch[Chords::nameID];
                    if (name == prog[beat / 4]) ++ok;
                }
                for (auto ch : l) got << ch[Chords::nameID].toString() << "@" << String ((double) ch[Chords::beatID], 1) << " ";
                t->deleteRegion ({ te::TimePosition(), te::TimePosition::fromSeconds (1.0e6) }, nullptr);
            }
            check (ok >= 30 && e.state["maxKey"].toString() == "C", "chords from audio: " + String (ok) + "/32 beats exact, key " + e.state["maxKey"].toString() + " | " + got);
            // the same audio through Basic Pitch (neural build): the first bar's notes are C, E, G and the bass C
            if (NeuralModels::haveNotes())
            {
                std::vector<float> L, R;
                std::vector<NeuralModels::NoteOut> nn;
                const double bar = ts.toTime (te::BeatPosition::fromBeats (startBeat + 4)).inSeconds() - t0;
                bool read = NeuralModels::readStereo (f, 0, t1 - t0, 1.0, L, R, 22050.0);
                auto t00 = Time::getMillisecondCounterHiRes();
                bool ran = read && NeuralModels::notes (L, 22050.0, false, nn);
                auto ms = Time::getMillisecondCounterHiRes() - t00;
                std::set<int> pcs; int lowest = 128;
                for (auto& n : nn) if (n.start < bar - 0.05) { pcs.insert (n.pitch % 12); lowest = jmin (lowest, n.pitch); }
                const bool good = ran && pcs.count (0) && pcs.count (4) && pcs.count (7) && lowest % 12 == 0;
                String list; for (auto pc : pcs) list << Chords::noteNames[pc] << " ";
                check (good, "audio to MIDI (Basic Pitch on the " + NeuralModels::device() + "): " + String ((int) nn.size()) + " notes in "
                             + String (ms, 0) + " ms, first bar " + list + "lowest " + String (lowest)
                             + (ran ? "" : read ? " (did not run: " + NeuralModels::notesError() + ")" : " (the test audio could not be read)"));
            }
            // Stem Splitter (when the vocal model is downloaded): this music has no singer, so the vocals stay quiet
            // and the instrumental is the music
            if (NeuralModels::available() && NeuralModels::have (NeuralModels::vocals))
            {
                std::vector<float> L, R, vL, vR, iL, iR;
                NeuralModels::readStereo (f, 0, t1 - t0, 1.0, L, R);
                auto t00 = Time::getMillisecondCounterHiRes();
                bool ran = NeuralModels::split (L, R, vL, vR, iL, iR);
                auto ms = Time::getMillisecondCounterHiRes() - t00;
                auto rms = [] (const std::vector<float>& x) { double a = 0; for (auto v : x) a += v * v; return std::sqrt (a / (double) jmax ((size_t) 1, x.size())); };
                const double mixR = rms (L), vocR = rms (vL), insR = rms (iL);
                check (ran && vL.size() == L.size() && vocR < 0.3 * mixR && insR > 0.7 * mixR,
                       "Stem Splitter: " + String ((t1 - t0), 1) + " s in " + String (ms / 1000.0, 1) + " s, vocals "
                       + String (vocR / jmax (1.0e-9, mixR) * 100.0, 0) + "% / instrumental " + String (insR / jmax (1.0e-9, mixR) * 100.0, 0) + "% of the mix"
                       + " | runs on the " + NeuralModels::splitterDevice() + " (one piece: " + Settings::get().getValue ("neural.mdxTimes", "not timed") + ")");
            }
            // Stem Splitter with HT-Demucs (when downloaded): no singer here, so the vocals stay quiet, and the four
            // stems add up to the mix again
            if (NeuralModels::available() && NeuralModels::have (NeuralModels::demucs) && NeuralModels::have (NeuralModels::demucsData))
            {
                std::vector<float> L, R, st[8];
                NeuralModels::readStereo (f, 0, t1 - t0, 1.0, L, R);
                bool all[4] = { true, true, true, true };
                String err;
                auto t00 = Time::getMillisecondCounterHiRes();
                bool ran = NeuralModels::separateStems (L, R, all, false, st, {}, err);
                auto ms = Time::getMillisecondCounterHiRes() - t00;
                double mix = 0, voc = 0, res = 0;
                for (size_t i = 0; ran && i < L.size() && i < st[6].size(); ++i)
                {
                    const double sum = (double) st[0][i] + st[2][i] + st[4][i] + st[6][i];
                    mix += (double) L[i] * L[i]; voc += (double) st[6][i] * st[6][i]; res += (sum - L[i]) * (sum - L[i]);
                }
                mix = jmax (1.0e-12, mix);
                check (ran && std::sqrt (voc / mix) < 0.3 && std::sqrt (res / mix) < 0.25,
                       "Stem Splitter (HT-Demucs, 4 stems): " + String ((t1 - t0), 1) + " s in " + String (ms / 1000.0, 1) + " s, vocals "
                       + String (std::sqrt (voc / mix) * 100.0, 0) + "% of the mix, stems add up to the mix within "
                       + String (std::sqrt (res / mix) * 100.0, 0) + "% | on the " + NeuralModels::demucsDevice() + " ("
                       + Settings::get().getValue ("neural.demucsTimes", "not timed") + ")" + (err.isNotEmpty() ? " | " + err : String()));
            }
            // players from those chords: one track per role, the bass plays E under C/E, then the chords change
            // and every player follows in the same undo step
            {
                int before = te::getAudioTracks (e).size();
                String msgs;
                for (auto role : { ChordPlay::Role::bass, ChordPlay::Role::piano, ChordPlay::Role::pluck, ChordPlay::Role::arp })
                    msgs << Players::create (e, role, role == ChordPlay::Role::bass ? 1 : 0) << " | ";
                auto tracks = te::getAudioTracks (e);
                te::MidiClip* bassClip = nullptr; int notes = 0;
                for (int k = before; k < tracks.size(); ++k)
                    for (auto c : tracks[k]->getClips())
                        if (auto mc = dynamic_cast<te::MidiClip*> (c)) { notes += mc->getSequence().getNumNotes(); if (k == before) bassClip = mc; }
                auto bassAt = [&] (double songBeat)
                {
                    if (bassClip == nullptr) return -1;
                    auto off = e.tempoSequence.toBeats (bassClip->getPosition().getStart()).inBeats();
                    for (auto n : bassClip->getSequence().getNotes())
                        if (std::abs (n->getStartBeat().inBeats() + off - songBeat) < 0.02) return n->getNoteNumber() % 12;
                    return -1;
                };
                const bool slashOk = bassAt (startBeat + 24) == 4 && bassAt (startBeat) == 0;
                // change the first chord C -> D and rewrite: the bass follows; undo brings both back
                auto l = Chords::list (e, false);
                e.getUndoManager().beginNewTransaction ("test chord change");
                l.getChild (0).setProperty (Chords::nameID, "D", &e.getUndoManager());
                Players::refreshAll (e);
                const bool follows = bassAt (startBeat) == 2;
                e.getUndoManager().undo();
                const bool undone = l.getChild (0)[Chords::nameID].toString() == "C" && bassAt (startBeat) == 0;
                check (tracks.size() == before + 4 && notes > 300 && slashOk && follows && undone,
                       "chord players: 4 tracks, " + String (notes) + " notes, slash bass " + String (slashOk ? "ok" : "WRONG " + String (bassAt (startBeat)) + "/" + String (bassAt (startBeat + 24)))
                       + ", follows a chord change " + String (follows ? "ok" : "NO") + ", undo " + String (undone ? "ok" : "NO") + " | " + msgs);
                for (int k = tracks.size(); --k >= before;) e.deleteTrack (tracks[k]);
            }
            Chords::clear (e);
            e.deleteTrack (t.get());
        }
        // (306, independent test 2026-11-12: the rack had no self-test) Max Virtual Mix Rack on a track: every module runs a
        // noise burst finite and not silent; a module change starts the new module at its defaults (no stale 0 from the
        // old module's knobs); a knob move reaches the sound
        {
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint (nullptr, te::getAllTracks (e).getLast()), nullptr);
            auto pl = t != nullptr ? e.getPluginCache().createNewPlugin (MaxRackPlugin::xmlTypeName, {}) : nullptr;
            auto* rp = dynamic_cast<MaxRackPlugin*> (pl.get());
            check (rp != nullptr, "Rack: the plug-in is made");
            if (rp != nullptr)
            {
                t->pluginList.insertPlugin (pl, 0, nullptr);
                auto noise = [] (AudioBuffer<float>& b) { Random r (7); for (int c = 0; c < b.getNumChannels(); ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, (r.nextFloat() * 2 - 1) * 0.125f); };
                int bad = 0; String badList;
                for (auto& m : MaxRackInfo::mods())
                {
                    rp->setModule (0, m.id);
                    AudioBuffer<float> b (2, 24000); noise (b); rp->preview (b, 48000.0);
                    const float pk = jmax (b.getMagnitude (0, 0, 24000), b.getMagnitude (1, 0, 24000));
                    bool finite = true; for (int c = 0; c < 2; ++c) for (int i = 0; i < 24000; ++i) finite &= std::isfinite (b.getSample (c, i));
                    if (! finite || pk < 1e-4f || pk > 16.0f) { ++bad; badList << m.id << " (" << pk << ") "; }
                }
                check (bad == 0, "Rack: every module (" + String ((int) MaxRackInfo::mods().size()) + ") runs noise finite, not silent, not exploding " + badList);
                // a module with Mix, its Mix to 0 (dry) - then another module with Mix: it must not inherit 0
                rp->setModule (0, "Hollywood");
                for (auto& c : maxdsp::RackModule::controlsOf ("Hollywood")) if (c.name == "Mix") rp->setKnob (0, c, 0.0);
                rp->setModule (0, "London");
                double mixNow = -1; for (auto& c : maxdsp::RackModule::controlsOf ("London")) if (c.name == "Mix") mixNow = rp->knobOf (0, c);
                AudioBuffer<float> dry (2, 24000); noise (dry); AudioBuffer<float> wet (dry); rp->preview (wet, 48000.0);
                double diff = 0; for (int i = 4800; i < 24000; ++i) diff += std::pow (wet.getSample (0, i) - dry.getSample (0, i), 2);
                check (std::abs (mixNow - 100.0) < 1e-6 && diff > 1e-3, "Rack: a module change starts at the new module's defaults (Mix " + String (mixNow) + ", wet differs from dry)");
                t->pluginList.getPlugins().getFirst()->deleteFromParent();
            }
            if (t != nullptr) e.deleteTrack (t.get());
        }
        out ("SELFTEST DONE failed=" + String (failed));
        JUCEApplication::getInstance()->setApplicationReturnValue (failed == 0 ? 0 : 1);
        Timer::callAfterDelay (300, [] { JUCEApplication::getInstance()->quit(); });
        // (a test run must always end: if the normal quit is held up, leave after 20 s with the result)
        Thread::launch ([code = failed == 0 ? 0 : 1] { Thread::sleep (20000); std::fflush (nullptr); std::_Exit (code); });
    }

    //==============================================================================
    // Arrow keys: Left / Right = previous / next clip on the track, Up / Down = the clip on the track above / below
    static Array<te::Clip*> sortedClips (te::Track* t)
    {
        Array<te::Clip*> out;
        if (auto ct = dynamic_cast<te::ClipTrack*> (t)) for (auto c : ct->getClips()) out.add (c);
        std::sort (out.begin(), out.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return out;
    }

    // the clip moved to by an arrow: its track is the selected one and in view
    void revealClip (te::Clip& c)
    {
        if (auto t = c.getTrack()) { project.selectTrack (t); arrange.scrollToTrack (t); }
    }

    void selectClip (te::Clip* c)
    {
        if (c == nullptr) return;
        project.getSelection().selectOnly (c);
        FinderSel::setClipAnchor (project, *c, false);
        if (auto t = c->getTrack()) { project.selectTrack (t); arrange.scrollToTrack (t); }
        arrange.repaintClips();
    }

    void stepClip (int dir)
    {
        auto sel = project.getSelection().getItemsOfType<te::Clip>();
        auto& tr = project.getEdit().getTransport();
        if (sel.isEmpty())
        {
            // nothing selected: the clip at / after the playhead (or before it) on the selected track
            auto clips = sortedClips (project.selectedTrack.get());
            te::Clip* pick = nullptr;
            for (auto c : clips)
                if (dir > 0 ? c->getPosition().getEnd() > tr.getPosition() : c->getPosition().getStart() < tr.getPosition()) { pick = c; if (dir > 0) break; }
            selectClip (pick);
            return;
        }
        auto cur = dir > 0 ? sel.getLast() : sel.getFirst();
        auto clips = sortedClips (cur->getTrack());
        auto i = clips.indexOf (cur) + dir;
        if (isPositiveAndBelow (i, clips.size())) selectClip (clips[i]);
    }

    void stepClipTrack (int dir)
    {
        auto cur = project.getSelection().getItemsOfType<te::Clip>().getFirst();
        if (cur == nullptr) return;
        auto vis = visibleTracks (project.getEdit(), arrange.view);
        auto mid = (cur->getPosition().getStart().inSeconds() + cur->getPosition().getEnd().inSeconds()) * 0.5;
        // the nearest track in that direction that has clips; the clip closest to the same time
        for (int i = vis.indexOf (cur->getTrack()) + dir; isPositiveAndBelow (i, vis.size()); i += dir)
        {
            auto clips = sortedClips (vis[i]);
            if (clips.isEmpty()) continue;
            te::Clip* best = nullptr; double bestD = 1e18;
            for (auto c : clips)
            {
                auto cs = c->getPosition().getStart().inSeconds(), ce = c->getPosition().getEnd().inSeconds();
                auto d = mid < cs ? cs - mid : (mid > ce ? mid - ce : 0.0);
                if (d < bestD) { bestD = d; best = c; }
            }
            selectClip (best);
            return;
        }
    }

    void chopToRack()
    {
        te::WaveAudioClip* c = nullptr;
        for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { c = w; break; }
        if (c == nullptr) { setStatus ("Select an audio clip (a loop or a sample) to chop"); return; }
        auto hits = Tools::clipTransients (*c, 0.55f);
        auto len = c->getPosition().getLength().inSeconds();
        std::vector<double> starts { 0.0 };
        for (auto h : hits) if (h > 0.03 && h < len - 0.03 && h - starts.back() > 0.06) starts.push_back (h - 0.004);
        while (starts.size() > 16) starts.pop_back();
        auto file = c->getOriginalFile();
        auto offset = c->getPosition().getOffset().inSeconds();
        auto speed = jmax (0.001, c->getSpeedRatio());
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Chop to Step Rack");
        int made = 0;
        for (size_t i = 0; i < starts.size(); ++i)
        {
            auto a = starts[i], b = i + 1 < starts.size() ? starts[i + 1] : len;
            if (auto t = project.addRackChannel (file))
            {
                t->setName (c->getName() + " " + String ((int) i + 1));
                if (auto sp = t->pluginList.findFirstPluginOfType<te::SamplerPlugin>())
                    sp->setSoundExcerpt (0, (offset + a) * speed, (b - a) * speed);
                ++made;
            }
        }
        rack.refresh();
        setStatus ("Chopped " + c->getName() + " into " + String (made) + " Step Rack channels (F6)");
    }

    //==============================================================================
    // Tempo Detect: a recording played without a click sets the project tempo.
    //  follow = false: one tempo for the song (the clip is moved so its first beat is on a bar)
    //  follow = true : a tempo point on every bar, so the grid follows the player's drift
    // a clip let go on a global lane (user, 21:09): tempo - the clip's tempo from the bar where it was let go (the
    // clip keeps its audio as played); chords - its chords onto the chord track; arrange - the song's parts;
    // markers - a marker at its start, named after it; signature - its key becomes the project key
    void globalDrop (int lane, te::Clip& c, double at)
    {
        auto& e = project.getEdit();
        auto& ts = e.tempoSequence;
        auto* w = dynamic_cast<te::WaveAudioClip*> (&c);
        switch (lane)
        {
            case GlobalLanes::tempo:
            {
                if (w == nullptr) { setStatus ("Tempo: let go an audio clip here (a MIDI clip has no tempo of its own)"); return; }
                auto info = Warp::analyse (project.engine, w->getOriginalFile());
                if (info.bpm <= 0) { setStatus ("Tempo: no steady beat found in " + c.getName()); return; }
                const double bpm = std::round (info.bpm * 100.0) / 100.0;
                const int bpb = jmax (1, (int) ts.getTimeSigAt (te::TimePosition::fromSeconds (at)).numerator.get());
                const double barBeat = std::round (ts.toBeats (te::TimePosition::fromSeconds (at)).inBeats() / bpb) * bpb;
                e.getUndoManager().beginNewTransaction ("Tempo from " + c.getName());
                w->setAutoTempo (false);                           // the audio stays as played, the grid follows it
                // the tempo points from that bar on give way to this one
                TempoEdit::change (e, [&]          // (review Q1: recorded audio keeps its time, MIDI / markers their bars)
                {
                    ts.removeTemposBetween ({ ts.toTime (te::BeatPosition::fromBeats (barBeat - 0.01)), te::TimePosition::fromSeconds (1.0e6) }, false);
                    if (barBeat < 0.5) TempoEdit::rawBpm (*ts.getTempo (0), bpm);
                    else ts.insertTempo (te::BeatPosition::fromBeats (barBeat), bpm, 0.0f);
                });
                const int bar = (int) std::lround (barBeat / bpb) + 1;
                setStatus ("Tempo from \"" + c.getName() + "\": " + String (bpm, 2) + " BPM from bar " + String (bar)
                           + (bpm >= 110 ? "  (if it is half as fast: " + String (bpm / 2.0, 2) + " - set it in the tempo lane)" : bpm < 75 ? "  (if it is twice as fast: " + String (bpm * 2.0, 2) + ")" : String())
                           + " - Cmd+Z undoes it");
                arrange.repaint();
                return;
            }
            case GlobalLanes::chords:
            {
                if (w == nullptr) { setStatus ("Chords: let go an audio clip here"); return; }
                project.getSelection().selectOnly (&c);
                if (! GlobalLanes::shown (GlobalLanes::chords)) GlobalLanes::setShown (GlobalLanes::chords, true);
                detectChords();
                return;
            }
            case GlobalLanes::arrange:
                project.getSelection().selectOnly (&c);
                aiSong (-1);
                return;
            case GlobalLanes::markers:
            {
                e.getUndoManager().beginNewTransaction ("Marker from " + c.getName());
                if (auto m = e.getMarkerManager().createMarker (-1, c.getPosition().getStart(), {}, nullptr)) m->setName (c.getName());
                setStatus ("A marker \"" + c.getName() + "\" at the clip's start");
                arrange.repaint();
                return;
            }
            case GlobalLanes::signature:
            {
                if (w == nullptr) { setStatus ("Key: let go an audio clip here"); return; }
                auto info = Warp::analyse (project.engine, w->getOriginalFile());
                if (info.root < 0) { setStatus ("Key: no key found in " + c.getName()); return; }
                const auto k = Warp::keyName (info.root, info.minor);
                e.getUndoManager().beginNewTransaction ("Project key from " + c.getName());
                e.state.setProperty ("maxKey", k, &e.getUndoManager());
                setStatus ("Project key from \"" + c.getName() + "\": " + k + " (sure " + String (roundToInt (info.keyConfidence * 100.0f)) + " %) - Cmd+Z undoes it");
                arrange.repaint();
                return;
            }
            default: return;
        }
    }

    void smartTempo (bool follow)
    {
        te::WaveAudioClip* c = nullptr;
        for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { c = w; break; }
        if (c == nullptr) { setStatus ("Select the audio clip that was played without a click"); return; }
        auto info = Warp::analyse (project.engine, c->getOriginalFile());
        if (info.bpm <= 0) { setStatus ("No steady beat found in " + c->getName()); return; }
        auto hits = Tools::clipTransients (*c, 0.5f);
        if (hits.size() < 4) { setStatus ("Not enough hits in " + c->getName() + " to follow"); return; }
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        edit.getUndoManager().beginNewTransaction ("Tempo Detect");
        c->setAutoTempo (false);                       // the audio stays as played, the grid moves
        auto bpb = (double) ts.getTimeSig (0)->numerator.get();
        double period = 60.0 / info.bpm;
        // first downbeat on the next bar line of the (new) tempo
        auto clipStart = c->getPosition().getStart().inSeconds();
        auto first = clipStart + hits[0];
        auto barLen = period * bpb;
        auto target = std::ceil ((first - 1.0e-6) / barLen) * barLen;
        c->setStart (te::TimePosition::fromSeconds (clipStart + (target - first)), false, true);
        auto shift = target - first;
        // beat tracking along the hits
        std::vector<double> abs;
        for (auto h : hits) abs.push_back (clipStart + shift + h);
        std::vector<double> beats { target };
        auto end = c->getPosition().getEnd().inSeconds();
        double t = target, p = period;
        while (t + p < end)
        {
            auto pred = t + p;
            double best = -1, bestD = p * 0.2;
            for (auto h : abs) if (std::abs (h - pred) < bestD) { bestD = std::abs (h - pred); best = h; }
            auto nt = best > 0 ? 0.65 * best + 0.35 * pred : pred;
            p = jlimit (period * 0.8, period * 1.25, 0.85 * p + 0.15 * (nt - t));
            t = nt;
            beats.push_back (t);
        }
        // write the tempo
        auto startBeat = std::round (target / period);    // bars before the recording keep the average tempo
        int points = 0;
        TempoEdit::change (project.getEdit(), [&]          // (review Q1: the one rule)
        {
            ts.removeTemposBetween ({ te::TimePosition::fromSeconds (0.001), te::TimePosition::fromSeconds (1.0e6) }, false);
            TempoEdit::rawBpm (*ts.getTempo (0), std::round (info.bpm * 100.0) / 100.0);
            if (follow)
            {
                for (size_t i = 0; i + (size_t) bpb < beats.size(); i += (size_t) bpb)
                {
                    auto barSecs = beats[i + (size_t) bpb] - beats[i];
                    auto bpm = jlimit (40.0, 240.0, 60.0 * bpb / barSecs);
                    ts.insertTempo (te::BeatPosition::fromBeats (startBeat + (double) i), std::round (bpm * 100.0) / 100.0, 0.0f);
                    ++points;
                }
            }
        });
        setStatus ("Tempo Detect: " + String (info.bpm, 2) + " BPM" + (follow ? ", " + String (points) + " tempo points follow the playing" : String()));
        arrange.repaint();
    }

    // Audio -> MIDI (melody or drums) onto a new MIDI track under the clip
    void audioToMidi (bool drums) { audioToMidi (drums ? 1 : 0); }
    // mode 0: melody (one note at a time), 1: drums, 2: polyphonic (piano, guitar, chords) - 0 and 2 use the note model
    // (Neural Engine) when it is in the build, the pitch tracker otherwise. The UI does not name the model (user 10:56).
    void audioToMidi (int mode)
    {
        const bool drums = mode == 1;
        te::WaveAudioClip* c = nullptr;
        for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { c = w; break; }
        if (c == nullptr) { setStatus ("Select an audio clip (a vocal / bass line, or a drum loop)"); return; }
        std::vector<float> a; double rate = 0;
        if (! AudioToMidi::readUsed (*c, a, rate)) { setStatus ("Could not read " + c->getName()); return; }
        if (drums)
        {
            // kick / snare / hi-hat each by its own band (2026-11-09; the hits found in the clip's own audio)
            auto notes = AudioToMidi::drumsByBands (a, rate);
            const auto speed = jmax (0.001, c->getSpeedRatio());
            for (auto& n : notes) { n.start /= speed; n.len /= speed; }
            if (notes.empty()) { setStatus ("No notes found in " + c->getName()); return; }
            AudioToMidi::toTrack (project, *c, notes, drums);
            setStatus (String ((int) notes.size()) + " drum hits turned into MIDI on a new track - add an instrument with the empty slot");
            return;
        }
        // pitch tracking (the slow part) on a background thread
        const auto clipID = c->itemID;          // (2026-11-14, review C2: an id, not a Clip::Ptr - see aiNameTracks)
        auto audio = std::make_shared<std::vector<float>> (std::move (a));
        auto result = std::make_shared<decltype (AudioToMidi::melody (*audio, rate))>();
        const bool neural = NeuralModels::haveNotes();
        if (mode == 2 && ! neural) { setStatus ("Chords / polyphonic audio to MIDI is not in this build"); return; }
        runInBackground ("Audio to MIDI: " + c->getName(),
                         [audio, result, rate, neural, mode]
                         {
                             std::vector<NeuralModels::NoteOut> nn;
                             if (neural) Jobs::updateCurrent (0.0f, String (CharPointer_UTF8 ("Listening for notes\xe2\x80\xa6")));
                             if (neural && NeuralModels::notes (*audio, rate, mode == 0, nn, [] (float p) { Jobs::updateCurrent (p); return true; }))
                             {
                                 result->clear();
                                 for (auto& n : nn) result->push_back ({ n.start, n.len, n.pitch, n.vel });
                             }
                             else if (mode == 0) *result = AudioToMidi::melody (*audio, rate);
                             AudioToMidi::velocitiesFromAudio (*result, *audio, rate);     // the dynamics as played
                         },
                         [this, clipID, result]
                         {
                             auto* wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (project.getEdit(), clipID));
                             if (wc == nullptr || wc->getTrack() == nullptr) return;
                             auto notes = *result;
                             auto speed = jmax (0.001, wc->getSpeedRatio());
                             for (auto& n : notes) { n.start /= speed; n.len /= speed; }
                             if (notes.empty()) { setStatus ("No notes found in " + wc->getName()); return; }
                             AudioToMidi::toTrack (project, *wc, notes, false);
                             setStatus (String ((int) notes.size()) + " notes turned into MIDI on a new track - add an instrument with the empty slot");
                         });
    }

    // Stem Splitter: the selected audio clip -> the chosen stems (vocals, drums, bass, other, instrumental) on new
    // tracks under it (the original track is muted). HT-Demucs in the background; the models are downloaded once.
    bool stemJobRunning = false;

    Jobs::Overlay jobsOverlay;     // "what is happening": the progress panels
    PluginLab::Background labWatch;   // runs Plugin Lab requests in a helper process
    int holdJob = 0;
   #if MAXSTUDIO_GPU
    std::unique_ptr<OpenGLContext> gpu;
   #endif
    // Match to Reference (user 2026-11-09): the selected vocal clip tuned toward a reference vocal, smart (MatchReference.h)
    Component::SafePointer<MatchRef::Panel> matchPanel;
    void matchToReference()
    {
        te::WaveAudioClip* c = nullptr;
        for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { c = w; break; }
        if (c == nullptr || c->getTrack() == nullptr) { setStatus ("Match to Reference: select the vocal clip to tune"); return; }
        if (c->getAutoTempo() || c->getWarpTime() || c->getIsReversed() || c->isLooping() || std::abs (c->getPitchChange()) > 1e-4f
            || std::abs (c->getSpeedRatio() - 1.0) > 1e-6)
        { setStatus ("Match to Reference: turn off this clip's stretch / warp / loop / reverse / pitch first (it works on the recording as it is)"); return; }
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (c->getOriginalFile()));
        if (r == nullptr || r->sampleRate <= 0) { setStatus ("Match to Reference: the clip's audio file cannot be read"); return; }
        auto v = std::make_shared<MatchRef::Vocal>();
        const auto pos = c->getPosition();
        v->clipName = c->getName();
        v->trackName = c->getTrack()->getName();
        v->rate = r->sampleRate;
        v->editStart = pos.getStart().inSeconds();
        v->fileStart = std::max<int64> (0, (int64) std::llround (pos.getOffset().inSeconds() * r->sampleRate));
        const int n = (int) std::max<int64> (0, std::min<int64> ((int64) std::llround (pos.getLength().inSeconds() * r->sampleRate), r->lengthInSamples - v->fileStart));
        if (n < (int) (r->sampleRate * 0.5)) { setStatus ("Match to Reference: the clip is too short"); return; }
        if (n > (int) (r->sampleRate * 600)) { setStatus ("Match to Reference: the clip is longer than 10 minutes - split it first"); return; }
        v->length = n / r->sampleRate;
        v->channels.setSize ((int) std::max (1u, r->numChannels), n);
        r->read (&v->channels, 0, n, v->fileStart, true, true);
        v->mono.sampleRate = r->sampleRate;
        v->mono.samples.assign ((size_t) n, 0.0f);
        for (int ch = 0; ch < v->channels.getNumChannels(); ++ch)
            for (int i = 0; i < n; ++i) v->mono.samples[(size_t) i] += v->channels.getSample (ch, i) / (float) v->channels.getNumChannels();
        // the reference: the other audio tracks that play over the clip's time (a "ref" / "guide" / "demo" first)
        std::vector<MatchRef::ReferenceChoice> refs;
        int pre = -1;
        for (auto* at : te::getAudioTracks (project.getEdit()))
        {
            if (at == c->getTrack()) continue;
            bool overlaps = false;
            for (auto* cl : at->getClips())
                if (dynamic_cast<te::WaveAudioClip*> (cl) != nullptr && cl->getPosition().getEnd().inSeconds() > v->editStart
                    && cl->getPosition().getStart().inSeconds() < v->editStart + v->length) overlaps = true;
            if (! overlaps) continue;
            const auto name = at->getName();
            if (pre < 0 && (name.containsIgnoreCase ("ref") || name.containsIgnoreCase ("guide") || name.containsIgnoreCase ("demo"))) pre = (int) refs.size();
            refs.push_back ({ name, at, File() });
        }
        if (pre < 0 && ! refs.empty()) pre = 0;
        auto* panel = new MatchRef::Panel (project.engine, v, refs, pre);
        Component::SafePointer<MainComponent> safe (this);
        panel->readTrack = [safe] (te::Track& t, te::TimeRange range, double rate) -> std::optional<AudioBuffer<float>>
        {
            if (safe == nullptr) return {};
            if (auto dry = safe->readClipsDry (t, range, rate)) return dry;
            auto& e = safe->project.getEdit();
            te::Renderer::Parameters p (e);
            p.destFile = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxstudio_match_ref.wav");
            p.destFile.deleteFile();
            p.audioFormat = safe->project.engine.getAudioFileFormatManager().getWavFormat();
            p.bitDepth = 24;
            p.sampleRateForAudio = rate;
            p.mustRenderInMono = true;
            p.usePlugins = false;
            p.useMasterPlugins = false;
            p.time = range;
            BigInteger only; only.setBit (te::getAllTracks (e).indexOf (&t));
            p.tracksToDo = only;
            String err;
            auto out = te::Renderer::renderToFile ("Match to Reference", p);
            AudioFormatManager fm2; fm2.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> rr (out.existsAsFile() ? fm2.createReaderFor (out) : nullptr);
            if (rr == nullptr) return {};
            AudioBuffer<float> b ((int) rr->numChannels, (int) rr->lengthInSamples);
            rr->read (&b, 0, b.getNumSamples(), 0, true, true);
            return b;
        };
        te::Clip::Ptr keep (c);
        panel->onRender = [safe, keep, v] (const AudioBuffer<float>& region, bool live)
        {
            if (safe != nullptr) safe->addMatchedTake (keep, *v, region, live);
        };
        matchPanel = panel;
        showInWindow ("Match to Reference", panel, this);
        panel->begin();
    }

    // the matched region into a copy of the whole file (the rest bit for bit), as a new take of the clip; take 1 is the
    // original recording, so the clip menu's Takes go back to it
    // live (Match's "Live on the track", 2026-11-10): the clip's live take is written again in place (the same file,
    // the cache told), so the track plays every edit without a pile of takes; the first live render makes that take
    void addMatchedTake (te::Clip::Ptr clip, const MatchRef::Vocal& v, const AudioBuffer<float>& region, bool live = false)
    {
        auto* w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr || w->getTrack() == nullptr) { setStatus ("Match to Reference: the clip was removed meanwhile"); return; }
        // the original recording (a matched take may be the one playing now)
        const File orig (w->state.getProperty ("matchOriginal").toString());
        const File src = orig.existsAsFile() ? orig : w->getOriginalFile();
        const File liveFile (w->state.getProperty ("matchLive").toString());
        const bool reuse = live && liveFile.existsAsFile() && w->getOriginalFile() == liveFile;
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (src));
        if (r == nullptr) { setStatus ("Match to Reference: the clip's file cannot be read"); return; }
        AudioBuffer<float> all ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&all, 0, all.getNumSamples(), 0, true, true);
        const int fade = (int) (v.rate * 0.01);
        const int n = std::min (region.getNumSamples(), all.getNumSamples() - (int) v.fileStart);
        for (int ch = 0; ch < all.getNumChannels(); ++ch)
        {
            const int rc = std::min (ch, region.getNumChannels() - 1);
            for (int i = 0; i < n; ++i)
            {
                float g = 1.0f;
                if (i < fade) g = (float) i / (float) fade;
                if (n - 1 - i < fade) g = std::min (g, (float) (n - 1 - i) / (float) fade);
                const int k = (int) v.fileStart + i;
                all.setSample (ch, k, all.getSample (ch, k) * (1.0f - g) + region.getSample (rc, i) * g);
            }
        }
        auto dir = project.hasFile() ? project.getFile().getParentDirectory().getChildFile ("Audio Files")
                                     : Settings::appDataDir().getChildFile ("Matched");
        dir.createDirectory();
        const auto out = reuse ? liveFile.getSiblingFile (liveFile.getFileNameWithoutExtension() + " (writing).wav")
                               : dir.getNonexistentChildFile (File::createLegalFileName (src.getFileNameWithoutExtension() + (live ? " matched live" : " matched")), ".wav", false);
        {
            WavAudioFormat wav;
            std::unique_ptr<OutputStream> os (out.createOutputStream());
            std::unique_ptr<AudioFormatWriter> wr (os != nullptr ? wav.createWriterFor (os.get(), r->sampleRate, (unsigned) all.getNumChannels(), 24, {}, 0) : nullptr);
            if (wr == nullptr) { setStatus ("Match to Reference: could not write " + out.getFullPathName()); return; }
            os.release();
            // (2026-11-14, review D6) the result is checked: a write cut short (full disk) was moved over the good file
            const bool written = wr->writeFromAudioSampleBuffer (all, 0, all.getNumSamples()) && wr->flush();
            wr.reset();
            if (! written) { out.deleteFile(); setStatus ("Match to Reference: could not write " + out.getFullPathName() + " (is the disk full?) - nothing was changed"); return; }
        }
        auto& um = w->edit.getUndoManager();
        um.beginNewTransaction ("Match to Reference");
        if (reuse)
        {
            // the new sound over the old file, then the engine re-reads it
            project.engine.getAudioFileManager().releaseFile (te::AudioFile (project.engine, liveFile));
            // the sound it replaces is kept next to it (one step back, review D6: it was overwritten with no way back)
            liveFile.copyFileTo (liveFile.getSiblingFile (liveFile.getFileNameWithoutExtension() + " (previous).wav"));
            if (! out.moveFileTo (liveFile)) { setStatus ("Match to Reference: could not update " + liveFile.getFileName()); return; }
            project.engine.getAudioFileManager().forceFileUpdate (te::AudioFile (project.engine, liveFile));
            w->sourceMediaChanged();
            w->edit.restartPlayback();
            setStatus ("Match to Reference: live - the track plays the matched voice");
            return;
        }
        if (w->state.getChildWithName (te::IDs::TAKES).getNumChildren() == 0) w->addTake (src);       // take 1: the original recording
        w->addTake (out);
        if (live) w->state.setProperty ("matchLive", out.getFullPathName(), nullptr);
        TrackHelpers::selectTake (*w, w->state.getChildWithName (te::IDs::TAKES).getNumChildren() - 1);
        w->state.setProperty ("matchOriginal", src.getFullPathName(), &um);
        w->sourceMediaChanged();
        w->edit.restartPlayback();
        setStatus ("Match to Reference: the clip plays the matched take (" + out.getFileName() + "); clip menu > Takes goes back");
    }

    void stemSplit()
    {
        te::WaveAudioClip* c = nullptr;
        for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { c = w; break; }
        if (c == nullptr) { setStatus ("Stem Splitter: select an audio clip (a song or a mix)"); return; }
        if (! NeuralModels::available()) { setStatus ("Stem Splitter is not in this build (no ONNX Runtime)"); return; }
        if (stemJobRunning) { setStatus ("Stem Splitter is already working..."); return; }
        auto* dlg = new StemSplitDialog();
        const auto clipID = c->itemID;          // (2026-11-14, review C2: an id, not a Clip::Ptr held by jobs)
        Component::SafePointer<MainComponent> safe (this);
        dlg->onSplit = [safe, clipID] (std::array<bool, 4> wanted, bool instrumental, bool best)
        {
            if (safe != nullptr) safe->startStemSplit (clipID, wanted, instrumental, best);
        };
        showInWindow ("Stem Splitter", dlg, this);
    }

    // downloads what is missing (once), then separates in the background and puts each stem on a new track under
    // the clip's track (the original is muted)
    void startStemSplit (te::EditItemID clipID, std::array<bool, 4> wanted, bool instrumental, bool best)
    {
        auto* c = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (project.getEdit(), clipID));
        if (c == nullptr || c->getTrack() == nullptr) { setStatus ("Stem Splitter: the clip was removed meanwhile"); return; }
        if (stemJobRunning) { setStatus ("Stem Splitter is already working..."); return; }
        bool need[4] = { wanted[0], wanted[1], wanted[2], wanted[3] || instrumental };
        Component::SafePointer<MainComponent> safe (this);

        std::vector<const NeuralModels::Info*> missing;
        for (auto* f : NeuralModels::stemFiles (best, need)) if (! NeuralModels::have (*f)) missing.push_back (f);
        if (! missing.empty())
        {
            int64 total = 0; for (auto* f : missing) total += f->bytes;
            stemJobRunning = true;
            auto ok = std::make_shared<bool> (false);
            runInBackground ("Downloading the Stem Splitter models",
                [ok, missing, total]
                {
                    int64 before = 0; int last = -1;
                    for (auto* f : missing)
                    {
                        if (! NeuralModels::download (*f, [&] (float p)
                            {
                                const auto got = before + (int64) (p * (float) f->bytes);
                                const auto pc = (int) (1000 * got / jmax ((int64) 1, total));
                                if (pc != last)
                                {
                                    last = pc;
                                    Jobs::updateCurrent ((float) got / (float) total,
                                                         String ((double) got / 1.0e6, 0) + " of " + String ((double) total / 1.0e6, 0) + " MB from GitHub");
                                }
                                return ! Jobs::currentCancelled();
                            }))
                            return;
                        before += f->bytes;
                    }
                    *ok = true;
                },
                [ok, safe, clipID, wanted, instrumental, best]
                {
                    if (safe == nullptr) return;
                    safe->stemJobRunning = false;
                    if (*ok) safe->startStemSplit (clipID, wanted, instrumental, best);
                    else safe->setStatus ("Could not download the Stem Splitter models (check the internet connection)");
                }, [safe] { if (safe != nullptr) safe->stemJobRunning = false; }, true, "Connecting to GitHub");
            return;
        }

        auto pos = c->getPosition();
        auto L = std::make_shared<std::vector<float>>(), R = std::make_shared<std::vector<float>>();
        if (! NeuralModels::readStereo (c->getOriginalFile(), pos.getOffset().inSeconds(), pos.getLength().inSeconds(),
                                        jmax (0.001, c->getSpeedRatio()), *L, *R))
        { setStatus ("Could not read " + c->getName()); return; }
        auto folder = project.hasFile() ? project.getFile().getParentDirectory().getChildFile ("Audio") : Settings::userDir().getChildFile ("Audio");
        folder.createDirectory();
        const auto base = File::createLegalFileName (c->getName());

        // what comes out, in the order of the new tracks (Logic's order); k: model stem, -1: instrumental
        struct Out { int k; String name; File file; };
        auto outs = std::make_shared<std::vector<Out>>();
        for (int k : { 3, 0, 1, 2 })
            if (wanted[(size_t) k]) outs->push_back ({ k, StringArray { "Drums", "Bass", "Other", "Vocals" }[k], {} });
        if (instrumental) outs->push_back ({ -1, "Instrumental", {} });
        for (auto& o : *outs) o.file = folder.getNonexistentChildFile (base + " - " + o.name, ".wav");

        auto ok = std::make_shared<bool> (false);
        auto secs = std::make_shared<double> (0);
        auto why = std::make_shared<String>();
        stemJobRunning = true;
        const auto songSecs = (double) L->size() / 44100.0;
        std::array<bool, 4> needArr { need[0], need[1], need[2], need[3] };
        runInBackground ("Stem Splitter: " + c->getName() + String::formatted ("  (%d:%02d)", (int) songSecs / 60, (int) songSecs % 60),
            [L, R, outs, ok, secs, why, needArr, best]
            {
                auto t0 = Time::getMillisecondCounterHiRes();
                std::vector<float> st[8];
                float lastP = 0.0f;
                String err;
                bool want[4] = { needArr[0], needArr[1], needArr[2], needArr[3] };
                const bool done = NeuralModels::separateStems (*L, *R, want, best, st,
                    [&] (float p) { lastP = p; Jobs::updateCurrent (p); return ! Jobs::currentCancelled(); }, err,
                    [&] (const String& s) { Jobs::updateCurrent (lastP > 0 ? lastP : -1.0f, s); });
                if (! done) { *why = Jobs::currentCancelled() ? String ("cancelled") : "the model stopped" + (err.isNotEmpty() ? ": " + err : String()); return; }
                Jobs::updateCurrent (1.0f, "Writing " + String ((int) outs->size()) + (outs->size() == 1 ? " file" : " files"));
                auto write = [] (const File& f, std::vector<float>& a, std::vector<float>& b)
                {
                    float* ch[] = { a.data(), b.data() };
                    AudioBuffer<float> buf (ch, 2, (int) a.size());
                    WavAudioFormat wav;
                    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (new FileOutputStream (f), 44100.0, 2, 24, {}, 0));
                    return w != nullptr && w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                };
                bool all = true;
                for (auto& o : *outs)
                {
                    if (o.k >= 0) { all = all && write (o.file, st[o.k * 2], st[o.k * 2 + 1]); continue; }
                    // instrumental = the mix minus the vocals (keeps everything the stems would lose)
                    std::vector<float> a (*L), b (*R);
                    for (size_t i = 0; i < a.size() && i < st[6].size(); ++i) { a[i] -= st[6][i]; b[i] -= st[7][i]; }
                    all = all && write (o.file, a, b);
                }
                *ok = all;
                *secs = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            },
            [this, clipID, outs, ok, secs, why, best]
            {
                auto* wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (project.getEdit(), clipID));
                auto* src = wc != nullptr ? dynamic_cast<te::AudioTrack*> (wc->getTrack()) : nullptr;
                if (! *ok || src == nullptr)
                {
                    setStatus ("Stem Splitter: " + (why->isNotEmpty() ? *why : src == nullptr ? String ("the clip was removed meanwhile") : String ("the files could not be written")));
                    return;
                }
                auto& edit = project.getEdit();
                edit.getUndoManager().beginNewTransaction ("Stem Splitter");
                auto p = wc->getPosition();
                te::AudioTrack* after = src;
                for (auto& o : *outs)
                {
                    auto t = edit.insertNewAudioTrack (te::TrackInsertPoint (*after, false), nullptr);
                    if (t == nullptr) continue;
                    t->setName (src->getName() + " " + o.name);
                    t->setColour (src->getColour());
                    t->insertWaveClip (o.file.getFileNameWithoutExtension(), o.file, { { p.getStart(), p.getLength() }, {} }, false);
                    after = t.get();
                }
                src->setMute (true);
                setStatus ("Stem Splitter: " + String ((int) outs->size()) + " stems on new tracks in " + String (*secs, 1) + " s ("
                           + (best ? "Best" : "Fast") + ", " + NeuralModels::demucsDevice() + "), the original track is muted");
            },
            [this] { stemJobRunning = false; }, true, "Reading the audio");
    }

    // Comping: the takes of the selected (or given) clip in lanes
    void showCompEditor (te::Clip* clip = nullptr)
    {
        te::WaveAudioClip* w = dynamic_cast<te::WaveAudioClip*> (clip);
        if (w == nullptr)
            for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { w = c; break; }
        if (w == nullptr || ! w->hasAnyTakes() || w->getNumTakes (false) < 2) { setStatus ("Select a clip recorded in cycle mode (it has several takes)"); return; }
        showInWindow ("Comp Takes - " + w->getName(), new CompEditor (project, *w), this, true);
    }

    // Freeze: render the track (instrument + plugins) to audio and bypass it, to free CPU
    void toggleFreeze()
    {
        auto t = project.selectedAudioTrack();
        if (t == nullptr) { setStatus ("Select a track to freeze"); return; }
        bool frozen = t->isFrozen (te::Track::individualFreeze);
        Jobs::Scoped wait (frozen ? "Unfreezing " + t->getName() : "Freezing " + t->getName(),
                           frozen ? "Putting the plugins back" : "Rendering the track with its plugins to audio");
        jobsOverlay.refreshNow();
        auto r = t->setFrozen (! frozen, te::Track::individualFreeze);
        if (r.failed()) setStatus ("Freeze: " + r.getErrorMessage());
        else setStatus (t->getName() + (frozen ? " unfrozen" : " frozen (plugins bypassed, CPU freed)"));
        arrange.repaint();
    }

    // Capture MIDI: what you just played on the keyboard (without recording) becomes a clip
    void captureMidi()
    {
        auto& edit = project.getEdit();
        int made = 0;
        for (auto in : edit.getAllInputDevices())
        {
            if (in->getInputDevice().getDeviceType() != te::InputDevice::physicalMidiDevice) continue;
            auto clips = in->applyRetrospectiveRecord (false);
            made += clips.size();
        }
        setStatus (made > 0 ? "Captured " + String (made) + " MIDI clip(s) from what you played" : String ("Nothing to capture: play something on the keyboard first"));
    }

    //==============================================================================
    // New Tracks dialog: type, how many, name, input, record-arm
    struct NewTracksPanel : public Component
    {
        std::function<void (int type, int count, String name, int input, bool arm, bool openSearch)> onCreate;
        NewTracksPanel (te::Edit& e)
        {
            const char* names[] = { "Audio", "Instrument", "Bus", "Folder" };
            for (int i = 0; i < 4; ++i)
            {
                auto* b = typeB.add (new UI::FlatButton (names[i]));
                b->setClickingTogglesState (false);
                b->onClick = [this, i] { setType (i); };
                addAndMakeVisible (b);
            }
            for (auto* l : { &countL, &nameL, &inputL }) { addAndMakeVisible (l); l->setColour (Label::textColourId, P().text2); l->setFont (FontOptions (UI::fs (12.0f))); }
            countL.setText ("Number", dontSendNotification); nameL.setText ("Name", dontSendNotification); inputL.setText ("Input", dontSendNotification);
            addAndMakeVisible (count); count.setRange (1, 16, 1); count.setValue (1); count.setSliderStyle (Slider::IncDecButtons); count.setTextBoxStyle (Slider::TextBoxLeft, false, 40, 24);
            addAndMakeVisible (nameEd); nameEd.setTextToShowWhenEmpty ("automatic (Audio 1, Audio 2...)", P().text3);
            addAndMakeVisible (inputBox); inputBox.addItem ("No input", 1);
            int id = 2;
            for (auto in : e.getAllInputDevices())
                if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice) inputBox.addItem (in->getInputDevice().getName(), id++);
            inputBox.setSelectedId (inputBox.getNumItems() > 1 ? 2 : 1);
            for (auto* t : { &armT, &searchT }) { addAndMakeVisible (t); }
            armT.setButtonText ("Record-enable"); searchT.setButtonText ("Open the instrument search"); searchT.setToggleState (true, dontSendNotification);
            addAndMakeVisible (createB); addAndMakeVisible (cancelB);
            createB.onClick = [this]
            {
                if (onCreate) onCreate (type, (int) count.getValue(), nameEd.getText().trim(), inputBox.getSelectedId() - 2, armT.getToggleState(), searchT.getToggleState());
                close();
            };
            cancelB.onClick = [this] { close(); };
            nameEd.onReturnKey = [this] { createB.triggerClick(); };
            setType (Settings::get().getIntValue ("newTrackType", 0));
            setSize (420, 250);
        }
        void setType (int t)
        {
            type = t; Settings::get().setValue ("newTrackType", t);
            for (int i = 0; i < typeB.size(); ++i) typeB[i]->setToggleState (i == t, dontSendNotification);
            inputBox.setEnabled (t == 0); armT.setEnabled (t == 0); searchT.setEnabled (t == 1);
            repaint();
        }
        void close() { if (auto* b = findParentComponentOfClass<CallOutBox>()) b->dismiss(); }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText ("New Tracks", getLocalBounds().reduced (14, 0).removeFromTop (30), Justification::centredLeft);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (14, 0); r.removeFromTop (30);
            auto row = r.removeFromTop (32); auto w = row.getWidth() / 4;
            for (auto* b : typeB) b->setBounds (row.removeFromLeft (w).reduced (2, 0));
            r.removeFromTop (10);
            auto line = [&] (Label& l, Component& c) { auto rr = r.removeFromTop (26); l.setBounds (rr.removeFromLeft (70)); c.setBounds (rr); r.removeFromTop (6); };
            line (countL, count); count.setSize (130, count.getHeight()); line (nameL, nameEd); line (inputL, inputBox);
            auto t = r.removeFromTop (24); armT.setBounds (t.removeFromLeft (150)); searchT.setBounds (t);
            r.removeFromTop (8);
            auto bt = r.removeFromTop (28);
            createB.setBounds (bt.removeFromRight (100)); bt.removeFromRight (8); cancelB.setBounds (bt.removeFromRight (90));
        }
        int type = 0;
        OwnedArray<UI::FlatButton> typeB;
        Label countL, nameL, inputL;
        Slider count;
        TextEditor nameEd;
        ComboBox inputBox;
        ToggleButton armT, searchT;
        UI::FlatButton createB { "Create" }, cancelB { "Cancel" };
    };

    //==============================================================================
    // MIDI Learn: switch it on, touch a plugin knob (or a fader), move a controller knob.
    struct LearnWatcher : public te::MidiLearnState::Listener
    {
        LearnWatcher (te::MidiLearnState& s, std::function<void (bool, bool)> cb) : Listener (s), callback (std::move (cb)) {}
        void midiLearnStatusChanged (bool active) override { if (callback) callback (active, false); }
        void midiLearnAssignmentChanged (te::MidiLearnState::ChangeType t) override { if (callback && t == te::MidiLearnState::added) callback (true, true); }
        std::function<void (bool, bool)> callback;
    };
    std::unique_ptr<LearnWatcher> learnWatcher;

    void toggleMidiLearn()
    {
        auto& st = project.engine.getMidiLearnState();
        if (learnWatcher == nullptr)
            learnWatcher = std::make_unique<LearnWatcher> (st, [this] (bool active, bool assigned)
            {
                MessageManager::callAsync ([this, active, assigned]
                {
                    if (assigned)
                    {
                        auto& m = project.getEdit().getParameterControlMappings();
                        auto n = m.getNumControllerIDs();
                        auto txt = n > 0 ? m.getTextForRow (n - 1) : std::pair<String, String> {};
                        setStatus ("MIDI learned: " + txt.second + "  <-  " + txt.first + "   (MIDI Learn stays on, press again to stop)");
                    }
                    else setStatus (active ? "MIDI Learn: touch a plugin knob or fader, then move a controller knob"
                                           : "MIDI Learn off");
                });
            });
        st.setActive (! st.isActive());
    }

    // a list of the controller mappings, each removable
    struct MappingsPanel : public Component, private ListBoxModel
    {
        MappingsPanel (te::Edit& e) : edit (e)
        {
            addAndMakeVisible (list); list.setModel (this); list.setRowHeight (24);
            list.setColour (ListBox::backgroundColourId, P().bg1);
            addAndMakeVisible (removeB); addAndMakeVisible (learnHint);
            learnHint.setText ("Add mappings with Track > MIDI Learn", dontSendNotification);
            learnHint.setColour (Label::textColourId, P().text3);
            removeB.onClick = [this]
            {
                auto r = list.getSelectedRow();
                if (r >= 0) { edit.getParameterControlMappings().removeMapping (r); list.updateContent(); repaint(); }
            };
            setSize (460, 340);
        }
        int getNumRows() override { return edit.getParameterControlMappings().getNumControllerIDs(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
        {
            auto t = edit.getParameterControlMappings().getTextForRow (row);
            if (sel) g.fillAll (P().accent.withAlpha (0.25f));
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (t.first, 8, 0, w / 2 - 8, h, Justification::centredLeft, true);
            g.setColour (P().text2);
            g.drawText (t.second, w / 2, 0, w / 2 - 8, h, Justification::centredLeft, true);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (10);
            auto b = r.removeFromBottom (28);
            removeB.setBounds (b.removeFromRight (120)); learnHint.setBounds (b);
            r.removeFromBottom (6);
            list.setBounds (r);
        }
        void paint (Graphics& g) override { g.fillAll (P().bg2); }
        te::Edit& edit;
        ListBox list;
        UI::FlatButton removeB { "Remove" };
        Label learnHint;
    };

    void showAddTrack (Component* origin)
    {
        auto panel = std::make_unique<NewTracksPanel> (project.getEdit());
        panel->onCreate = [this] (int type, int count, String name, int input, bool arm, bool openSearch)
        {
            auto& e = project.getEdit();
            e.getUndoManager().beginNewTransaction ("New tracks");
            for (int i = 0; i < count; ++i)
            {
                auto nm = name.isEmpty() ? String() : (count > 1 ? name + " " + String (i + 1) : name);
                if (type == 2)
                {
                    int bus = 0; while (bus < 32 && e.getAuxBusName (bus).isNotEmpty()) ++bus;
                    project.makeBus (nm.isNotEmpty() ? nm : "Bus " + String (bus + 1), bus, {}, TrackPalette::named ("Slate"));
                }
                else if (type == 3)
                {
                    auto f = e.insertNewFolderTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr, true);
                    f->setName (nm.isNotEmpty() ? nm : String ("Folder")); f->setColour (TrackPalette::forFolder (TrackPalette::named ("Slate")));
                }
                else
                {
                    auto t = addTrack (type == 1, nm, type == 1 && openSearch && i == count - 1);
                    if (type == 0 && t != nullptr && input >= 0)
                    {
                        int k = 0;
                        for (auto in : e.getAllInputDevices())
                            if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice && k++ == input)
                            {
                                [[maybe_unused]] auto res = in->setTarget (t->itemID, false, &e.getUndoManager(), 0);
                                if (arm) in->setRecordingEnabled (t->itemID, true);
                                break;
                            }
                    }
                }
            }
            e.restartPlayback();
            setStatus ("Added " + String (count) + (count == 1 ? " track" : " tracks"));
        };
        CallOutBox::launchAsynchronously (std::move (panel), origin != nullptr ? origin->getScreenBounds() : getScreenBounds().withSizeKeepingCentre (10, 10), nullptr);
    }

    te::AudioTrack* addTrack (bool instrument, const String& name = {}, bool openSearch = true)
    {
        auto& e = project.getEdit();
        auto after = project.selectedTrack != nullptr ? te::TrackInsertPoint (*project.selectedTrack, false) : te::TrackInsertPoint::getEndOfTracks (e);
        auto t = e.insertNewAudioTrack (after, nullptr);
        auto n = te::getAudioTracks (e).size();
        t->setName (name.isNotEmpty() ? name : (instrument ? "Instrument " + String (n) : "Audio " + String (n)));
        t->state.setProperty ("maxKind", instrument ? "instrument" : "audio", nullptr);
        t->setColour (TrackPalette::forNewTrack (t->getName(), n - 1));
        TrackHelpers::addDefaultEq (e, t.get());
        project.selectTrack (t.get());
        if (instrument)
        {
            project.routeMidiTo (t.get());
            if (openSearch) Timer::callAfterDelay (50, [this] { showSlotSearchForInstrument(); });
        }
        return t.get();
    }

    void showSlotSearchForInstrument()
    {
        auto pal = std::make_unique<QuickFXPalette> (project, QuickFXPalette::Mode::slot, project.selectedTrack.get(), 0);
        auto* raw = pal.get();
        auto& box = CallOutBox::launchAsynchronously (std::move (pal), sideStrip.getScreenBounds().removeFromTop (80).withWidth (110), nullptr);
        raw->onClose = [&box] { box.dismiss(); };
    }

    void showKeyMenu()
    {
        PopupMenu m;
        m.addSectionHeader ("Project key");
        const char* keys[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        for (auto k : keys)
        {
            m.addItem (String (k), [this, k] { top.lcd.keyName = k; project.getEdit().state.setProperty ("maxKey", k, nullptr); });
            m.addItem (String (k) + "m", [this, k] { top.lcd.keyName = String (k) + "m"; project.getEdit().state.setProperty ("maxKey", String (k) + "m", nullptr); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&top.lcd));
    }

    void showClipProps (te::Clip& c)
    {
        showInWindow (String (juce::CharPointer_UTF8 ("Clip \xc2\xb7 ")) + c.getName(), new ClipProperties (project, c), this);
    }

    void openClip (te::Clip& c)
    {
        if (auto wac = dynamic_cast<te::WaveAudioClip*> (&c))
        {
            // a Melodyne clip opens Melodyne; any other audio opens the audio editor
            if (wac->isUsingARA())
            {
                project.getSelection().selectOnly (wac);
                if (! (araVisible && araPanel.isShowingClip (wac))) editInMelodyne();
            }
            else if (Prefs::choice ("edit.dblClickAudio") == 1) showClipProps (c);
            else openAudioEditor (wac);
        }
        else
        {
            if (! rackVisible && c.state.hasProperty (IDs::patternId))
            {
                project.getPatterns().select (c.state[IDs::patternId].toString());
                toggleRack();
            }
            else if (auto mc = dynamic_cast<te::MidiClip*> (&c))
                openPianoRoll (mc);
        }
    }

    // Delete inside the marquee: split clips at both edges, remove what lies inside
    //==============================================================================
    // Ripple edit (Option+P cycles): 0 off, 1 per track, 2 all tracks. Deleting a clip or a
    // marquee range then pulls everything after it to the left to close the gap.
    static int rippleMode() { return Settings::get().getIntValue ("rippleMode", 0); }

    void rippleAfter (te::Track* only, double from, double amount)
    {
        if (amount <= 0) return;
        for (auto t : te::getClipTracks (project.getEdit()))
        {
            if (rippleMode() == 1 && t != only) continue;
            // on each track the clips after the gap move left by the gap - but never into a clip that stays (one
            // spanning or starting inside the gap on another track): then only as far as the free space allows
            double stays = -1.0e9, firstMoving = 1.0e9;
            for (auto c : t->getClips())
            {
                const double st = c->getPosition().getStart().inSeconds();
                if (st >= from - 1.0e-6) firstMoving = jmin (firstMoving, st);
                else stays = jmax (stays, c->getPosition().getEnd().inSeconds());
            }
            const double shift = jlimit (0.0, amount, firstMoving - jmax (stays, from - amount));
            if (shift <= 1.0e-9) continue;
            for (auto c : t->getClips())
                if (c->getPosition().getStart().inSeconds() >= from - 1.0e-6)
                    c->setStart (c->getPosition().getStart() - te::TimeDuration::fromSeconds (shift), false, true);
            // (2026-11-14, review Q5) the track's automation closes the same gap, so it stays with the clips that moved
            const te::TimeRange gap (te::TimePosition::fromSeconds (from - shift), te::TimePosition::fromSeconds (from));
            for (auto* ap : t->getAllAutomatableParams())
                if (ap != nullptr && ap->getCurve().getNumPoints() > 0)
                    ap->getCurve().removeRegionAndCloseGap (*ap, gap, &project.getEdit().getUndoManager());
        }
    }

    template <typename ClipArray>
    void deleteClipsRippling (const ClipArray& clips)
    {
        if (clips.isEmpty()) return;
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Delete");
        struct Gap { te::Track* track; double start, len; };
        std::vector<Gap> gaps;
        for (auto c : clips) gaps.push_back ({ c->getTrack(), c->getPosition().getStart().inSeconds(), c->getPosition().getLength().inSeconds() });
        for (auto c : clips) c->removeFromParent();
        if (rippleMode() == 0) return;
        if (rippleMode() == 2)
        {
            // all tracks: the gaps are joined where they overlap (each stretch of time is closed once), right to left
            std::sort (gaps.begin(), gaps.end(), [] (auto& a, auto& b) { return a.start < b.start; });
            std::vector<std::pair<double, double>> spans;
            for (auto& g : gaps)
                if (! spans.empty() && g.start <= spans.back().second + 1.0e-6) spans.back().second = jmax (spans.back().second, g.start + g.len);
                else spans.push_back ({ g.start, g.start + g.len });
            for (auto it = spans.rbegin(); it != spans.rend(); ++it) rippleAfter (nullptr, it->second, it->second - it->first);
            return;
        }
        std::sort (gaps.begin(), gaps.end(), [] (auto& a, auto& b) { return a.start > b.start; });   // right to left
        for (auto& g : gaps) rippleAfter (g.track, g.start + g.len, g.len);
    }

    void cutSelection()
    {
        if (arrange.view.hasMarquee())
        {
            auto n = MaxClipboard::copyRange (project.getEdit(), arrange.view.marqueeTracks, arrange.view.marqueeStart, arrange.view.marqueeEnd);
            deleteMarqueeRange();
            setStatus ("Cut " + String (n) + " clip part(s) - Cmd+V pastes them at the playhead");
            return;
        }
        auto clips = project.getSelection().getItemsOfType<te::Clip>();
        if (clips.isEmpty()) return;
        Array<te::Clip*> cs;
        for (auto c : clips) cs.add (c);
        MaxClipboard::copyClips (project.getEdit(), cs);
        deleteClipsRippling (cs);
        setStatus ("Cut " + String (cs.size()) + " clip(s)");
    }

    void deleteMarqueeRange()
    {
        auto& v = arrange.view;
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Delete marquee");
        auto s = te::TimePosition::fromSeconds (v.marqueeStart), e = te::TimePosition::fromSeconds (v.marqueeEnd);
        const auto rippleFrom = v.marqueeEnd, rippleLen = v.marqueeEnd - v.marqueeStart;
        auto rippleTracks = v.marqueeTracks;
        for (auto t : te::getClipTracks (edit))
        {
            if (v.marqueeTracks.count (t->itemID) == 0) continue;
            // (copies of the clip list: splitting adds clips and removing deletes them - the track's own list changes
            // under the loop, which crashed on Delete with a marquee, 12:14)
            for (auto edge : { s, e })
            {
                // (2026-11-14, review C9) every clip across the edge (overlapping clips too - only the first one was cut
                // and the others survived across the deleted range); the list is taken first, then cut
                Array<te::Clip::Ptr> across;
                for (auto c : t->getClips())
                    if (c->getPosition().time.contains (edge) && c->getPosition().getStart() != edge) across.add (c);
                for (auto& c : across) t->splitClip (*c, edge);
            }
            Array<te::Clip::Ptr> doomed;
            for (auto c : t->getClips())
                if (c->getPosition().getStart() >= s && c->getPosition().getEnd() <= e)
                    doomed.add (c);
            for (auto& c : doomed) c->removeFromParent();
        }
        if (rippleMode() == 1)
        {
            for (auto t : te::getClipTracks (edit))
                if (rippleTracks.count (t->itemID)) rippleAfter (t, rippleFrom, rippleLen);
        }
        else if (rippleMode() == 2) rippleAfter (nullptr, rippleFrom, rippleLen);
        v.clearMarquee();
        repaint();
    }

    void tempoMatch()
    {
        Array<te::WaveAudioClip*> clips;
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) clips.add (c);
        if (clips.isEmpty()) { setStatus ("Select one or more audio clips first"); return; }
        showInWindow ("Tempo Match", new TempoMatch (project, clips), this);
    }

    // Tab to Transient: jumps the playhead to the next / previous hit in the audio clips
    // of the selected track (or the selected clips).
    std::map<te::EditItemID, std::pair<String, std::vector<double>>> transientCache;
    LastTouchedParam lastTouched;

    const std::vector<double>& transientsOf (te::WaveAudioClip& c)
    {
        auto pos = c.getPosition();
        auto key = c.getOriginalFile().getFullPathName() + "|" + String (pos.getStart().inSeconds()) + "|" + String (pos.getLength().inSeconds())
                 + "|" + String (pos.getOffset().inSeconds()) + "|" + String (c.getSpeedRatio());
        auto& entry = transientCache[c.itemID];
        if (entry.first != key) { entry.first = key; entry.second = Tools::clipTransients (c); }
        return entry.second;
    }

    void tabToTransient (bool forward)
    {
        Array<te::WaveAudioClip*> clips;
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) clips.add (c);
        if (clips.isEmpty())
            if (auto at = project.selectedAudioTrack())
                for (auto c : at->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) clips.add (w);
        if (clips.isEmpty()) { setStatus ("No audio clips on the selected track"); return; }
        auto& tr = project.getEdit().getTransport();
        auto now = tr.getPosition().inSeconds();
        double best = forward ? 1.0e12 : -1.0;
        for (auto* c : clips)
        {
            auto start = c->getPosition().getStart().inSeconds();
            std::vector<double> times (transientsOf (*c));
            times.push_back (0.0);
            for (auto t : times)
            {
                auto abs = start + t;
                if (forward && abs > now + 0.002 && abs < best) best = abs;
                if (! forward && abs < now - 0.002 && abs > best) best = abs;
            }
        }
        if (best < 0.0 || best > 1.0e11) { setStatus ("No more transients"); return; }
        tr.setPosition (te::TimePosition::fromSeconds (best));
    }

    // Clip (item) gain, independent of the track fader
    // (user 2026-11-12 23:49) Cmd+A then Option+Left / Right: the audio or the notes inside EVERY selected clip move one
    // grid step (Shift: a tenth of it), the clips themselves stay. Audio slips by its offset (it stops at the file's
    // start: nothing is there before it); MIDI moves its notes, so it goes both ways freely. One undo step per press.
    void slipContents (int dir)
    {
        auto clips = project.getSelection().getItemsOfType<te::Clip>();
        if (clips.isEmpty()) { setStatus ("Select one or more clips first (Cmd+A: all)"); return; }
        auto& e = project.getEdit(); auto& ts = e.tempoSequence;
        e.getUndoManager().beginNewTransaction ("Slip contents");
        const double stepBeats = jmax (1.0 / 64.0, arrange.view.gridBeats) * (ModifierKeys::getCurrentModifiers().isShiftDown() ? 0.1 : 1.0);
        int moved = 0, atStart = 0;
        for (auto c : clips)
        {
            const auto pos = c->getPosition();
            if (auto mc = dynamic_cast<te::MidiClip*> (c))
            {
                // notes in the clip's own beats: all of them shift (ones that leave the clip are just out of sight)
                for (auto n : mc->getSequence().getNotes())
                    n->setStartAndLength (n->getStartBeat() + te::BeatDuration::fromBeats (dir * stepBeats), n->getLengthBeats(), &e.getUndoManager());
                ++moved;
            }
            else
            {
                // a grid step in seconds at the clip's start (the clip's own speed counted)
                const double t0 = pos.getStart().inSeconds();
                const double b0 = ts.toBeats (pos.getStart()).inBeats();
                const double stepSec = ts.toTime (te::BeatPosition::fromBeats (b0 + stepBeats)).inSeconds() - t0;
                const double off = pos.getOffset().inSeconds(), want = off - dir * stepSec;
                if (want < 0.0 && off <= 1.0e-6) { ++atStart; continue; }
                c->setOffset (te::TimeDuration::fromSeconds (jmax (0.0, want)));
                ++moved;
            }
        }
        arrange.repaintClips();
        setStatus (String (dir < 0 ? "Slipped left" : "Slipped right") + ": " + String (moved) + (moved == 1 ? " clip" : " clips")
                   + (atStart > 0 ? " (" + String (atStart) + " already at the audio's start)" : String()));
    }

    void clipGain (float deltaDb, bool reset)
    {
        auto clips = project.getSelection().getItemsOfType<te::Clip>();
        if (clips.isEmpty()) { setStatus ("Select one or more clips first"); return; }
        project.getEdit().getUndoManager().beginNewTransaction ("Clip gain");
        float shown = 0;
        for (auto c : clips)
        {
            if (auto ac = dynamic_cast<te::AudioClipBase*> (c))
            {
                ac->setGainDB (jlimit (-100.0f, 24.0f, reset ? 0.0f : ac->getGainDB() + deltaDb));   // down as far as you like (-100 = silent)
                shown = ac->getGainDB();
            }
            else if (auto mc = dynamic_cast<te::MidiClip*> (c))
            {
                mc->setVolumeDb (reset ? 0.0f : mc->getVolumeDb() + deltaDb);   // MIDI clips: 0 dB at most
                shown = mc->getVolumeDb();
            }
        }
        arrange.repaintClips();
        setStatus ("Clip gain " + (shown <= -99.9f ? String ("-inf") : String (shown > 0 ? "+" : "") + String (shown, 1)) + " dB" + (clips.size() > 1 ? " (" + String (clips.size()) + " clips)" : String()));
    }

    // Clip pitch in semitones (audio: stretcher, MIDI: notes are transposed)
    void clipPitch (int delta, bool reset)
    {
        auto clips = project.getSelection().getItemsOfType<te::Clip>();
        if (clips.isEmpty()) { setStatus ("Select one or more clips first"); return; }
        project.getEdit().getUndoManager().beginNewTransaction ("Clip pitch");
        float shown = 0;
        for (auto c : clips)
        {
            if (auto ac = dynamic_cast<te::AudioClipBase*> (c))
            {
                if (ac->getTimeStretchMode() == te::TimeStretcher::disabled)
                    ac->setTimeStretchMode (te::TimeStretcher::defaultMode);
                ac->setPitchChange (reset ? 0.0f : jlimit (-48.0f, 48.0f, ac->getPitchChange() + (float) delta));
                shown = ac->getPitchChange();
            }
            else if (auto mc = dynamic_cast<te::MidiClip*> (c))
            {
                int current = c->state.getProperty ("maxTranspose", 0);
                int target = reset ? 0 : jlimit (-48, 48, current + delta);
                int move = target - current;
                if (move != 0)
                    for (auto n : mc->getSequence().getNotes())
                        n->setNoteNumber (jlimit (0, 127, n->getNoteNumber() + move), &project.getEdit().getUndoManager());
                c->state.setProperty ("maxTranspose", target, &project.getEdit().getUndoManager());
                shown = (float) target;
            }
        }
        arrange.repaintClips();
        setStatus ("Clip pitch " + String (shown > 0 ? "+" : "") + String ((int) std::round (shown)) + " st");
    }

    //==============================================================================
    // ⌘C / ⌘V between projects
    void copySelection()
    {
        if (arrange.view.hasMarquee())
        {
            auto n = MaxClipboard::copyRange (project.getEdit(), arrange.view.marqueeTracks, arrange.view.marqueeStart, arrange.view.marqueeEnd);
            setStatus ("Copied the marquee range (" + String (n) + " clip part(s)) - Cmd+V pastes at the playhead");
            return;
        }
        auto& sel = project.getSelection();
        auto tracks = sel.getItemsOfType<te::Track>();
        if (! tracks.isEmpty())
        {
            Array<te::Track*> ts;
            for (auto t : tracks) ts.add (t);
            auto n = MaxClipboard::copyTracks (project, ts);
            setStatus ("Copied " + String (n) + " track(s) with clips and plugins - paste them into any project with Cmd+V");
            return;
        }
        auto clips = sel.getItemsOfType<te::Clip>();
        if (! clips.isEmpty())
        {
            Array<te::Clip*> cs;
            for (auto c : clips) cs.add (c);
            setStatus ("Copied " + String (MaxClipboard::copyClips (project.getEdit(), cs)) + " clip(s)");
            return;
        }
        // nothing selected in the arrange: the track shown in the left panel
        if (auto t = project.selectedTrack)
        {
            MaxClipboard::copyTracks (project, { t.get() });
            setStatus ("Copied track " + t->getName());
        }
    }

    void pasteClipboard()
    {
        auto root = MaxClipboard::get();
        if (! root.isValid()) { setStatus ("Nothing from Max Studio on the clipboard"); return; }
        if (root[MaxClipboard::kindID].toString() == "clips")
        {
            auto n = MaxClipboard::pasteClips (project, root);
            arrange.repaintClips();
            setStatus ("Pasted " + String (n) + " clip(s) at the playhead");
            return;
        }
        // tracks: ask what should come along
        int numTracks = 0, numExternal = 0;
        std::function<void (const ValueTree&)> count = [&] (const ValueTree& v)
        {
            if (v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == te::ExternalPlugin::xmlTypeName) ++numExternal;
            for (auto c : v) count (c);
        };
        for (auto c : root) if (! c.hasType (IDs::PATTERNS)) { ++numTracks; count (c); }
        auto* w = new AlertWindow ("Paste " + String (numTracks) + " track(s)",
                                   "From a " + String ((double) root[MaxClipboard::tempoID], 0) + " BPM project with " + String (numExternal)
                                   + " third-party plugin(s) (VST/AU).\nWhat should come along?", MessageBoxIconType::QuestionIcon);
        w->addButton ("Everything", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Without VST/AU", 2);
        w->addButton ("Audio & MIDI only", 3);
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, root] (int r)
        {
            if (r == 0) return;
            auto mode = r == 1 ? MaxClipboard::PluginMode::all : r == 2 ? MaxClipboard::PluginMode::builtInOnly : MaxClipboard::PluginMode::none;
            auto n = MaxClipboard::pasteTracks (project, root, mode);
            setStatus ("Pasted " + String (n) + " track(s)" + (r == 1 ? String (" with all plugins") : r == 2 ? String (" without VST/AU") : String (" (audio & MIDI only)")));
        }), true);
    }

    // Alt + top-row number: open (or close) the plugin in that slot of the selected track / master
    void toggleSlotWindow (int slot)
    {
        auto& e = project.getEdit();
        auto* t = project.masterSelected ? nullptr : project.selectedTrack.get();
        if (! project.masterSelected && t == nullptr) { setStatus ("Select a track first"); return; }
        for (auto& s : TrackHelpers::fxSlots (*TrackHelpers::pluginListFor (e, t)))
            if (s.first == slot)
            {
                auto p = s.second;
                if (p->windowState != nullptr && p->windowState->isWindowShowing()) p->windowState->closeWindowExplicitly();
                else TrackHelpers::openWhenReady (p, 0);
                return;
            }
        setStatus ("Slot " + String (slot) + " is empty on " + (t != nullptr ? t->getName() : String ("Master")));
    }

    // Esc: closes the plugin window in front (or the last opened one)
    static bool closeTopPluginWindow()
    {
        if (auto* w = dynamic_cast<PluginWindow*> (TopLevelWindow::getActiveTopLevelWindow()))
        {
            w->closeButtonPressed();
            return true;
        }
        for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
            if (auto* w = dynamic_cast<PluginWindow*> (Desktop::getInstance().getComponent (i)))
                if (w->isVisible()) { w->closeButtonPressed(); return true; }
        return false;
    }

    bool chordJobRunning = false;
    void detectChords()
    {
        Array<te::WaveAudioClip*> clips;
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) clips.add (c);
        if (clips.isEmpty())
            if (auto at = project.selectedAudioTrack())
                for (auto c : at->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) clips.add (w);
        if (clips.isEmpty()) { setStatus ("Select audio clips (or a track with audio) to read chords from"); return; }
        if (chordJobRunning) { setStatus ("Already reading chords..."); return; }
        setStatus (NeuralModels::available() && NeuralModels::have (NeuralModels::vocals)
                   ? "Reading chords... (vocals split off on the " + NeuralModels::device() + ", in the background)"
                   : String ("Reading chords... (in the background)"));
        auto job = Chords::prepare (project.getEdit(), clips);
        chordJobRunning = true;
        const auto editAtStart = project.editSerial;
        Component::SafePointer<MainComponent> safe (this);
        const bool stems = NeuralModels::available() && NeuralModels::have (NeuralModels::vocals);
        const int pj = Jobs::start ("Reading chords", stems ? "Splitting off the vocals, then listening to the harmony" : String ("Listening to the harmony, beat by beat"));
        std::thread ([job, safe, editAtStart, pj]
        {
            auto result = std::make_shared<ChordAI::Analysis> (Chords::analyse (job, [pj] (float p) { Jobs::update (pj, p); }));
            Jobs::finish (pj);
            MessageManager::callAsync ([safe, result, editAtStart]
            {
                if (safe == nullptr) return;
                auto& self = *safe;
                self.chordJobRunning = false;
                if (self.project.editSerial != editAtStart) return;   // another project was opened meanwhile
                auto n = Chords::apply (self.project.getEdit(), *result);
                auto players = Players::refreshAll (self.project.getEdit());   // players follow the new chords
                auto k = self.project.getEdit().state.getProperty ("maxKey").toString();
                self.top.lcd.keyName = k; self.top.lcd.repaint();
                if (! (self.arrange.showChords && GlobalLanes::isOpen())) self.arrange.setShowChords (true);
                self.arrange.chordLane.repaint();
                self.setStatus (String (n) + " chords found, key " + k + (std::abs (result->tuningCents) >= 10
                                ? ", tuning " + String (result->tuningCents, 0) + " ct" : String())
                                + (players > 0 ? ", " + String (players) + " player(s) updated" : String()));
            });
        }).detach();
    }

    void forSelectedAudio (std::function<void (te::WaveAudioClip&)> fn, const String& what)
    {
        Array<te::WaveAudioClip::Ptr> clips;
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) clips.add (c);
        if (clips.isEmpty()) { setStatus ("Select one or more audio clips first"); return; }
        for (auto c : clips) fn (*c);
        setStatus (what + ": " + String (clips.size()) + " clip(s)");
    }

    void saveChainDialog()
    {
        auto t = project.selectedTrack;
        if (t == nullptr) return;
        auto fc = std::make_shared<FileChooser> ("Save FX chain", Tools::chainsDir().getChildFile (t->getName() + ".maxchain"), "*.maxchain");
        fc->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, fc, t] (const FileChooser& c)
        {
            auto f = c.getResult();
            if (f == File()) return;
            if (Tools::saveChain (*t, f.withFileExtension ("maxchain"))) setStatus ("FX chain saved");
        });
    }

    void loadChainMenu()
    {
        auto t = project.selectedTrack;
        if (t == nullptr) return;
        PopupMenu m;
        auto files = Tools::chainsDir().findChildFiles (File::findFiles, false, "*.maxchain");
        files.sort();
        for (auto& f : files)
        {
            PopupMenu sub;
            sub.addItem ("Replace current plugins", [this, t, f] { setStatus (String (Tools::loadChain (*t, f, true)) + " plugins loaded"); });
            sub.addItem ("Add to current plugins", [this, t, f] { setStatus (String (Tools::loadChain (*t, f, false)) + " plugins loaded"); });
            m.addSubMenu (f.getFileNameWithoutExtension(), sub);
        }
        if (files.isEmpty()) m.addItem ("No saved chains yet", false, false, [] {});
        m.addSeparator();
        m.addItem (String (juce::CharPointer_UTF8 ("Open chains folder\xe2\x80\xa6")), [] { Tools::chainsDir().revealToUser(); });
        m.showMenuAsync ({});
    }

    // (2026-11-14, review DS1) a failure is not a routine note: it is drawn in red and stays (12 s, or until the status
    // bar is clicked) instead of fading in grey after 4 s; only the status bar is repainted (not the whole window)
    static bool looksLikeFailure (const String& s)
    {
        for (auto w : { "could not", "couldn't", "can't", "cannot", "failed", "fail:", "error", "missing", "not found", "no audio device" })
            if (s.containsIgnoreCase (w)) return true;
        return false;
    }
    //==========================================================================
    // Max AI (MaxAI.h): the panel, what the project looks like to it, and the steps it may run
    std::unique_ptr<MaxAI::Panel> aiPanel;
    std::shared_ptr<te::EditRenderer::Handle> aiListen;   // a listening render on its own thread
    int aiListens = 0;                                    // listens for this request (3 at most)
    std::map<String, File> aiSamples; int aiSampleNext = 0;  // the samples Max AI found ("S12" -> the file: no paths go out)
    te::Track::Ptr aiNewTrack;          // "new" in a plan: the track the plan just added

    void layoutMaxAI()
    {
        const int w = jmin (getWidth() - 40, 1320), h = jmin (getHeight() - 140, 600);
        aiPanel->setBounds ((getWidth() - w) / 2, getHeight() - statusH - h - 18, w, h);
    }

    void toggleMaxAI()
    {
        if (aiPanel != nullptr && aiPanel->isVisible()) { aiPanel->setVisible (false); top.setMaxAiState (false, aiPanel->isWorking()); return; }
        if (aiPanel == nullptr)
        {
            aiPanel = std::make_unique<MaxAI::Panel>();
            aiPanel->onClose = [this] { aiPanel->setVisible (false); top.setMaxAiState (false, aiPanel->isWorking()); };
            auto& h = MaxAI::host();
            h.project = [this] { return aiProject(); };
            h.run = [this] (const var& st, MaxAI::Done& done) { return aiRun (st, done); };
            h.state = [this] (bool open, bool working) { top.setMaxAiState (open, working); };
            h.beginUndo = [this] (const String& name) { aiNewTrack = nullptr; aiListens = 0; project.getEdit().getUndoManager().beginNewTransaction (name); };
            h.progress = [this] { return aiListen != nullptr ? aiListen->getProgress() : -1.0f; };
            h.cancel = [this] { if (aiListen != nullptr) aiListen->cancel(); };
            h.undo = [this] (const String&)
            {
                auto& um = project.getEdit().getUndoManager();
                if (! um.canUndo()) return false;
                um.undo(); arrange.repaintClips(); return true;
            };
            addChildComponent (*aiPanel);
        }
        layoutMaxAI();
        aiPanel->setVisible (true);
        aiPanel->toFront (false);
        aiPanel->focusInput();
    }

    Array<te::Track*> aiTracks()
    {
        Array<te::Track*> out;
        for (auto t : te::getAllTracks (project.getEdit()))
            if (! t->isMasterTrack() && ! t->isTempoTrack() && ! t->isMarkerTrack() && ! t->isChordTrack() && ! t->isArrangerTrack()) out.add (t);
        return out;
    }

    te::Track* aiTrack (const var& ref)
    {
        auto list = aiTracks();
        const auto s = ref.toString().trim();
        if (s.equalsIgnoreCase ("new")) return aiNewTrack.get();
        if (s.equalsIgnoreCase ("selected")) return project.selectedTrack.get();
        if (ref.isInt() || ref.isDouble() || (s.isNotEmpty() && s.containsOnly ("0123456789")))
        {
            const int n = s.getIntValue();
            return isPositiveAndBelow (n - 1, list.size()) ? list[n - 1] : nullptr;
        }
        for (auto t : list) if (t->getName().equalsIgnoreCase (s)) return t;
        for (auto t : list) if (t->getName().containsIgnoreCase (s) && s.length() >= 2) return t;
        return nullptr;
    }

    var aiProject()
    {
        auto& e = project.getEdit();
        auto& ts = e.tempoSequence;
        auto bar = [&] (double sec) { return ts.toBarsAndBeats (te::TimePosition::fromSeconds (sec)).bars + 1; };
        auto o = std::make_unique<DynamicObject>();
        o->setProperty ("tempo", ts.getTempo (0) != nullptr ? ts.getTempo (0)->getBpm() : 120.0);
        o->setProperty ("key", e.state.getProperty ("maxKey").toString());
        if (auto ts0 = ts.getTimeSig (0)) o->setProperty ("timeSig", String (ts0->numerator.get()) + "/" + String (ts0->denominator.get()));
        o->setProperty ("playheadBar", bar (e.getTransport().getPosition().inSeconds()));
        o->setProperty ("playing", e.getTransport().isPlaying());
        o->setProperty ("selectedTrack", project.selectedTrack != nullptr ? project.selectedTrack->getName() : String());
        Array<var> tracks;
        int n = 0;
        for (auto t : aiTracks())
        {
            auto tr = std::make_unique<DynamicObject>();
            tr->setProperty ("n", ++n);
            tr->setProperty ("name", t->getName());
            tr->setProperty ("colour", t->getColour().toDisplayString (false));
            String kind = t->isFolderTrack() ? "folder" : "audio";
            if (auto at = dynamic_cast<te::AudioTrack*> (t))
            {
                for (auto p : at->pluginList) if (p->isSynth()) kind = "instrument";
                if (auto vp = at->getVolumePlugin()) { tr->setProperty ("volumeDb", std::round (vp->getVolumeDb() * 10.0f) / 10.0f); tr->setProperty ("pan", roundToInt (vp->getPan() * 100.0f)); }
                tr->setProperty ("clips", at->getClips().size());
            }
            tr->setProperty ("kind", kind);
            if (t->isMuted (false)) tr->setProperty ("mute", true);
            if (t->isSolo (false)) tr->setProperty ("solo", true);
            Array<var> pl;
            for (auto p : t->pluginList)
                if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                    pl.add (p->getName() + (p->isEnabled() ? String() : String (" (bypassed)")));
            if (! pl.isEmpty()) tr->setProperty ("plugins", pl);
            if (auto f = t->getParentFolderTrack()) tr->setProperty ("inFolder", f->getName());
            tracks.add (var (tr.release()));
        }
        o->setProperty ("tracks", tracks);
        Array<var> parts, markers;
        for (auto t : te::getAllTracks (e))
            if (t->isArrangerTrack() || t->isMarkerTrack())
                if (auto ct = dynamic_cast<te::ClipTrack*> (t))
                    for (auto c : ct->getClips())
                    {
                        auto x = std::make_unique<DynamicObject>();
                        x->setProperty ("name", c->getName());
                        x->setProperty ("bar", bar (c->getPosition().getStart().inSeconds()));
                        if (t->isArrangerTrack()) x->setProperty ("endBar", bar (c->getPosition().getEnd().inSeconds() - 0.001));
                        (t->isArrangerTrack() ? parts : markers).add (var (x.release()));
                    }
        if (! parts.isEmpty()) o->setProperty ("songParts", parts);
        if (! markers.isEmpty()) o->setProperty ("markers", markers);
        // the plug-ins there are (effects and instruments), and the menu commands
        // every plug-in Max Studio knows (ours and the scanned VST3 / AU / VST ones), "Name (Maker)", the same list
        // as Quick FX (one format per plug-in); sent whole (it was cut at 400: a big library lost most of its plug-ins), up to 4000 / 1500
        StringArray fx, inst;
        for (auto& c : PluginChoice::all (e.engine))
            (c.isInstrument ? inst : fx).addIfNotAlreadyThere (c.maker.isNotEmpty() && ! c.id.startsWith ("builtin:") ? c.name + " (" + c.maker + ")" : c.name);
        auto joinMax = [] (const StringArray& a, int n) { StringArray b; for (int i = 0; i < jmin (n, a.size()); ++i) b.add (a[i]); return b.joinIntoString (" | "); };
        o->setProperty ("PLUGINS", joinMax (fx, 4000));
        o->setProperty ("INSTRUMENTS", joinMax (inst, 1500));
        StringArray cmds;
        for (int id = Cmd::newProject; id < Cmd::lastCmd; ++id)
            if (! aiCommandBlocked (id)) { auto nm = commands.getNameOfCommand (id).upToFirstOccurrenceOf (String (CharPointer_UTF8 ("\xe2\x80\xa6")), false, false).trim(); if (nm.isNotEmpty()) cmds.add (nm); }
        o->setProperty ("COMMANDS", cmds.joinIntoString (" | "));
        { StringArray b; for (auto& x : AI::Gen::styles()) b.add (x.name); o->setProperty ("BEAT_STYLES", b.joinIntoString (" | ")); }
        { StringArray f; for (auto& x : AI::Song::forms()) f.add (x.name); o->setProperty ("SONG_FORMS", f.joinIntoString (" | ")); }
        return var (o.release());
    }

    // commands Max AI may not run: they replace or leave the project, or open a file dialog
    static bool aiCommandBlocked (int id)
    {
        return id == Cmd::newProject || id == Cmd::openProject || id == Cmd::saveAs || id == Cmd::saveTemplate || id == Cmd::newFromTemplate
            || id == Cmd::importFromProject || id == Cmd::collectMedia || id == Cmd::maxAI || id == Cmd::actionList || id == Cmd::settings
            || (id >= Cmd::openSlot1 && id <= Cmd::openSlot10);
    }

    // a parameter's value from the brain's words: "norm" 0..1, or the value in the parameter's own units / words -
    // the position whose own text reads that word, or reads nearest to that number (600 positions read)
    static String aiParamValue (te::AutomatableParameter& ap, const var& value, const var& normV, float& v)
    {
        auto norm = [] (String x) { String o; for (auto ch : x.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (ch)) o += ch; return o; };
        const auto r = ap.getValueRange();
        if (! normV.isVoid()) { v = r.getStart() + jlimit (0.0f, 1.0f, (float) (double) normV) * r.getLength(); return {}; }
        const auto want = value.toString().trim();
        if (want.isEmpty()) return "no value for " + ap.getParameterName();
        const bool isNum = want.containsAnyOf ("0123456789");
        const double target = want.retainCharacters ("+-0123456789.,").replaceCharacter (',', '.').getDoubleValue();
        double best = 1e30; float bestV = ap.getCurrentValue();
        for (int i = 0; i <= 600; ++i)
        {
            const float x = r.getStart() + r.getLength() * (float) i / 600.0f;
            const auto txt = ap.valueToString (x).trim();
            double err;
            if (norm (txt) == norm (want)) err = -1.0;
            else if (isNum && txt.containsAnyOf ("0123456789")) err = std::abs (txt.retainCharacters ("+-0123456789.,").replaceCharacter (',', '.').getDoubleValue() - target);
            else continue;
            if (err < best) { best = err; bestV = x; }
            if (err < 0) break;
        }
        if (best >= 1e29) return "\"" + want + "\" is not a value of " + ap.getParameterName();
        v = bestV; return {};
    }

    // one step of a plan; "" = done (done = what happened, for the list), else why not
    String aiRun (const var& st, MaxAI::Done& done)
    {
        auto& e = project.getEdit();
        const auto d = st.getProperty ("do", var()).toString();
        auto num = [&] (const char* k, double def) { const auto v = st.getProperty (k, var()); return v.isVoid() ? def : (double) v; };
        auto onOff = [&] { const auto v = st.getProperty ("on", var()); return v.isVoid() ? true : (bool) v; };
        if (d == "tempo")
        {
            const double bpm = num ("bpm", 0);
            if (bpm < 20 || bpm > 400) return "a tempo of 20 - 400 BPM";
            String t0bpm;
            if (auto t0 = e.tempoSequence.getTempo (0)) { t0bpm = String (t0->getBpm(), 0); TempoEdit::setBpm (e, *t0, bpm); }
            done.from = t0bpm; done.to = String (bpm, bpm == std::floor (bpm) ? 0 : 2) + " BPM"; return {};
        }
        if (d == "play") { e.getTransport().play (false); return {}; }
        if (d == "stop") { e.getTransport().stop (false, false); return {}; }
        if (d == "goto" || d == "marker")
        {
            const int b = jmax (1, (int) num ("bar", 1));
            const auto at = e.tempoSequence.toTime (te::tempo::BarsAndBeats { b - 1, {} });
            if (d == "goto") { e.getTransport().setPosition (at); done.to = "bar " + String (b); return {}; }
            auto m = e.getMarkerManager().createMarker (-1, at, {}, nullptr);
            if (m == nullptr) return "no marker track";
            m->setName (st.getProperty ("name", var()).toString().isNotEmpty() ? st.getProperty ("name", var()).toString() : "Marker");
            done.from = "bar " + String (b); done.to = m->getName(); return {};
        }
        // the arranger's and the engineer's tools (they exist in the AI menu; here without their own undo step, so the
        // whole plan stays one Undo)
        if (d == "listen")
        {
            // which part: bars (from / to), or a song part by name, else 8 bars from the playhead
            auto& ts = e.tempoSequence;
            auto barTime = [&] (int b) { return ts.toTime (te::tempo::BarsAndBeats { jmax (0, b - 1), {} }).inSeconds(); };
            double a = e.getTransport().getPosition().inSeconds(), z = a + 0;
            int b0 = (int) num ("fromBar", 0), b1 = (int) num ("toBar", 0);
            const auto part = st.getProperty ("part", var()).toString();
            if (part.isNotEmpty())
                for (auto tt : te::getAllTracks (e))
                    if (tt->isArrangerTrack())
                        if (auto ct = dynamic_cast<te::ClipTrack*> (tt))
                            for (auto c : ct->getClips())
                                if (c->getName().equalsIgnoreCase (part) && b0 == 0) { a = c->getPosition().getStart().inSeconds(); z = c->getPosition().getEnd().inSeconds(); b0 = -1; }
            if (b0 > 0) { a = barTime (b0); z = barTime (b1 > b0 ? b1 + 1 : b0 + 8); }
            else if (b0 == 0) { const int pb = ts.toBarsAndBeats (te::TimePosition::fromSeconds (a)).bars + 1; a = barTime (pb); z = barTime (pb + 8); }
            z = jmin (z, a + 60.0);
            Array<te::Track*> which; StringArray names;
            if (auto* arr = st.getProperty ("tracks", var()).getArray())
                for (auto& x : *arr) if (auto* tt = aiTrack (x)) { which.add (tt); names.add (tt->getName()); }
            if (e.getTransport().isPlaying()) return "the song is playing - stop it, then ask again (Max AI listens with the transport stopped)";
            if (aiListens >= 3) return "it listened 3 times for this request already";
            if (aiListen != nullptr) return "it is listening already";
            const auto what = (which.isEmpty() ? String ("the whole mix") : names.joinIntoString (" + ")) + ", " + String (z - a, 1) + " s from bar "
                            + String (ts.toBarsAndBeats (te::TimePosition::fromSeconds (a)).bars + 1);
            // rendered on its own thread (the window stays free; Stop in the panel cancels), measured there too
            const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxai_listen_" + String (Time::currentTimeMillis()) + ".wav");
            ++aiListens;
            const double t0 = Time::getMillisecondCounterHiRes();
            Component::SafePointer<MainComponent> self (this);
            aiListen = te::EditRenderer::render (MaxAI::Listen::params (e, which, a, z, f), [self, f, what, t0] (tl::expected<File, std::string> res)
            {
                const bool ok = res.has_value();
                const double sec = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
                const String info = ok ? MaxAI::Listen::measureFile (f, what, sec) : String();
                const String why = ok ? String() : String (res.error()) == "Cancelled" ? String ("stopped") : String (res.error());
                if (! ok) f.deleteFile();
                MessageManager::callAsync ([self, ok, info, why, sec]
                {
                    if (self == nullptr) return;
                    self->aiListen.reset();
                    if (self->aiPanel != nullptr) self->aiPanel->stepFinished (ok, info, ok ? "rendered in " + String (sec, 1) + " s" : String(), why);
                });
            });
            if (aiListen == nullptr) { --aiListens; return "the render could not start"; }
            done.label = "Listen"; done.kind = "look"; done.to = what; done.async = true;
            return {};
        }
        // the user's sound library (the Browser's index: shortcuts, Max Studio Samples, Renders, this project)
        if (d == "findSamples")
        {
            if (! BrowserIndex::Index::get().ready()) return "the sound library is still being indexed - ask again in a moment";
            const auto q = st.getProperty ("query", var()).toString();
            const auto words = BrowserIndex::queryWords (q);
            const auto kind = st.getProperty ("kind", var()).toString().toLowerCase();
            const int want = jlimit (1, 40, (int) num ("max", 15));
            const double bpmWant = num ("bpm", 0);
            const auto keyWant = st.getProperty ("key", var()).toString().trim().toLowerCase();
            std::vector<std::pair<int, BrowserIndex::Entry>> hits;
            for (auto& en : BrowserIndex::Index::get().snapshot())
            {
                if (kind == "midi" ? ! en.midi : (kind.isNotEmpty() && en.midi)) continue;
                int sc = BrowserIndex::score (en, words);
                if (sc <= 0) continue;
                if (kind == "loop" && ! en.hay.contains ("loop")) sc -= 20;
                if ((kind == "shot" || kind == "oneshot") && en.hay.contains ("loop")) sc -= 20;
                if (bpmWant > 0 && en.hay.contains (String ((int) bpmWant))) sc += 12;
                if (keyWant.isNotEmpty() && (" " + en.hay.replaceCharacter ('|', ' ') + " ").contains (" " + keyWant + " ")) sc += 12;
                hits.push_back ({ sc, en });
            }
            std::sort (hits.begin(), hits.end(), [] (auto& x, auto& y) { return x.first > y.first; });
            String info = "SAMPLES FOUND for \"" + q + "\"" + (kind.isNotEmpty() ? " (" + kind + ")" : String()) + " - id: name [folders]:\n";
            int n = 0;
            for (auto& [sc, en] : hits)
            {
                if (n >= want) break;
                const auto id = "S" + String (++aiSampleNext);
                aiSamples[id] = en.file;
                info << id << ": " << en.file.getFileNameWithoutExtension() << " [" << en.file.getParentDirectory().getFileName() << "]" << (en.midi ? " MIDI" : "") << "\n";
                ++n;
            }
            if (n == 0) info << "(nothing - try other words: kick, 808, piano, loop, the genre, the key)\n";
            done.label = "Find samples"; done.kind = "look"; done.to = String (n) + " found"; done.info = info; return {};
        }
        if (d == "rackSample")
        {
            // a drum of the Step Rack gets this sample (a channel is made when there is none of that drum)
            const auto id = st.getProperty ("sample", var()).toString();
            if (aiSamples.count (id) == 0 || ! aiSamples[id].existsAsFile()) return "no sample " + id + " (find it first)";
            const auto f = aiSamples[id];
            const auto drum = st.getProperty ("drum", var()).toString().toLowerCase();
            te::AudioTrack* ch = nullptr;
            for (auto t2 : project.getPatterns().getChannelTracks()) if (ch == nullptr && AI::Gen::drumRole (*t2).toLowerCase() == drum) ch = dynamic_cast<te::AudioTrack*> (t2);
            String was = "new channel";
            if (ch != nullptr) { was = File (ch->state[IDs::sample].toString()).getFileNameWithoutExtension(); project.setRackSample (*ch, f); }
            else if ((ch = project.addRackChannel (f)) == nullptr) return "could not add a Step Rack channel";
            const String nm = drum == "kick" ? "Kick" : drum == "snare" ? "Snare" : drum == "clap" ? "Clap" : drum == "hat" ? "Hat" : drum == "openhat" ? "Open Hat" : drum == "perc" ? "Perc" : f.getFileNameWithoutExtension();
            ch->setName (nm);
            rack.refresh();
            done.label = "Step Rack " + nm; done.from = was; done.to = f.getFileNameWithoutExtension(); return {};
        }
        if (d == "placeSample")
        {
            // a sample / loop on a track at a bar, following the tempo when it is a loop; repeated up to toBar
            const auto id = st.getProperty ("sample", var()).toString();
            if (aiSamples.count (id) == 0 || ! aiSamples[id].existsAsFile()) return "no sample " + id + " (find it first)";
            const auto f = aiSamples[id];
            te::AudioFile af (e.engine, f);
            if (! af.isValid()) return f.getFileName() + " is not audio Max Studio can read";
            te::AudioTrack* tr = nullptr;
            const auto tref = st.getProperty ("track", var()).toString();
            if (tref.isEmpty() || tref.equalsIgnoreCase ("new"))
            {
                auto nt = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
                const auto nm = st.getProperty ("name", var()).toString().isNotEmpty() ? st.getProperty ("name", var()).toString() : f.getFileNameWithoutExtension();
                nt->setName (nm); nt->setColour (TrackPalette::forNewTrack (nm, te::getAudioTracks (e).size() - 1));
                TrackHelpers::addDefaultEq (e, nt.get());
                tr = nt.get(); aiNewTrack = tr;
            }
            else tr = dynamic_cast<te::AudioTrack*> (aiTrack (st.getProperty ("track", var())));
            if (tr == nullptr) return "no audio track \"" + tref + "\"";
            auto& ts = e.tempoSequence;
            const int b0 = jmax (1, (int) num ("bar", 1)), b1 = (int) num ("toBar", 0);
            auto pos = ts.toTime (te::tempo::BarsAndBeats { b0 - 1, {} });
            const auto end = b1 > b0 ? ts.toTime (te::tempo::BarsAndBeats { b1 - 1, {} }) : te::TimePosition();
            int n = 0;
            do
            {
                auto clip = tr->insertWaveClip (f.getFileNameWithoutExtension(), f, { { pos, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);
                if (clip == nullptr) break;
                clip->setColour (TrackHelpers::colourOf (*tr));
                Warp::autoFollowOnInsert (*clip);
                auto len = clip->getPosition().getLength();
                if (end > te::TimePosition() && clip->getPosition().getEnd() > end) clip->setLength (end - pos, true);
                pos = pos + len; ++n;
            } while (end > te::TimePosition() && pos < end && n < 64);
            arrange.repaintClips();
            done.track = tr->getName(); done.label = "Sample at bar " + String (b0);
            done.to = f.getFileNameWithoutExtension() + (n > 1 ? " x" + String (n) : String()); return {};
        }
        if (d == "beat")
        {
            const auto want = st.getProperty ("style", var()).toString();
            int idx = 0;
            for (int i = 0; i < (int) AI::Gen::styles().size(); ++i) if (want.equalsIgnoreCase (AI::Gen::styles()[(size_t) i].name)) idx = i;
            done.label = "Drum beat"; done.to = AI::Gen::drumBeat (project.getPatterns(), idx, aiRandom);
            rack.refresh(); arrange.repaintClips(); return {};
        }
        if (d == "chords")
        {
            auto [a, b] = AI::Gen::targetBeats (e);
            done.label = "Chords"; done.to = AI::Gen::chordProgression (e, a, b, aiRandom);
            if (auto* t = aiTrack (st.getProperty ("track", var())))
                if (auto at = dynamic_cast<te::AudioTrack*> (t); at != nullptr && TrackHelpers::findInstrument (at) != nullptr)
                    done.to << " on " << at->getName() << " (" << AI::Gen::chordsToPart (*at, a, b, aiRandom) << " chords)";
            if (! (arrange.showChords && GlobalLanes::isOpen())) arrange.setShowChords (true);
            arrange.repaint(); return {};
        }
        if (d == "songForm")
        {
            const auto want = st.getProperty ("form", var()).toString();
            int idx = 0;
            for (int i = 0; i < (int) AI::Song::forms().size(); ++i) if (want.equalsIgnoreCase (AI::Song::forms()[(size_t) i].name)) idx = i;
            done.label = "Song form"; done.to = AI::Song::applyForm (e, idx);
            if (! (arrange.showArranger && GlobalLanes::isOpen())) arrange.setShowArranger (true);
            arrange.repaint(); return {};
        }
        if (d == "balance") { done.label = "Mix balance"; done.to = AI::Mix::balance (e); repaint(); return {}; }
        if (d == "key")
        {
            const auto k = st.getProperty ("key", var()).toString().trim();
            if (k.isEmpty() || Chords::notesOf (k.substring (0, k.length() > 1 && (k[1] == '#' || k[1] == 'b') ? 2 : 1)).isEmpty()) return "a key like Am, C, F#m";
            done.label = "Key"; done.from = e.state.getProperty ("maxKey").toString(); done.to = k;
            e.state.setProperty ("maxKey", k, &e.getUndoManager()); top.repaint(); return {};
        }
        if (d == "measure")
        {
            // how loud each audio track really is: the loud part of its main clip (RMS dBFS, clip gain in), its fader
            String info = "MEASURED (loud part of each audio track's main clip, RMS dBFS with the clip gain; then the fader):\n";
            int n = 0;
            for (auto t : te::getAudioTracks (e))
                if (TrackHelpers::findInstrument (t) == nullptr)
                    if (auto c = AI::mainClipOf (*t))
                    {
                        const float db = AI::Mix::loudnessDb (e.engine, c->getOriginalFile(), c->getPosition().getOffset().inSeconds() * c->getSpeedRatio(),
                                                              c->getPosition().getLength().inSeconds() * c->getSpeedRatio()) + c->getGainDB();
                        const float fader = t->getVolumePlugin() != nullptr ? t->getVolumePlugin()->getVolumeDb() : 0.0f;
                        info << t->getName() << ": " << String (db, 1) << " dBFS RMS, fader " << String (fader, 1) << " dB -> about "
                             << String (db + fader, 1) << " dBFS into the mix\n";
                        ++n;
                    }
            if (n == 0) info << "(no audio clips to measure; instrument tracks are not measured)\n";
            done.label = "Measure"; done.kind = "look"; done.info = info; done.to = String (n) + " tracks"; return {};
        }
        if (d == "addTrack")
        {
            const bool inst = st.getProperty ("kind", var()).toString() == "instrument";
            auto* t = addTrack (inst, st.getProperty ("name", var()).toString(), false);
            if (t == nullptr) return "could not add a track";
            aiNewTrack = t;
            done.label = String (inst ? "New instrument track" : "New audio track"); done.to = t->getName(); return {};
        }
        if (d == "command")
        {
            const auto want = st.getProperty ("name", var()).toString().trim();
            for (int id = Cmd::newProject; id < Cmd::lastCmd; ++id)
            {
                auto nm = commands.getNameOfCommand (id).upToFirstOccurrenceOf (String (CharPointer_UTF8 ("\xe2\x80\xa6")), false, false).trim();
                if (nm.equalsIgnoreCase (want))
                {
                    if (aiCommandBlocked (id)) return "Max AI does not run that one - do it from the menu";
                    commands.invokeDirectly (id, false);
                    done.label = nm; return {};
                }
            }
            return "no command \"" + want + "\"";
        }
        // the rest are about a track
        auto* t = aiTrack (st.getProperty ("track", var()));
        if (t == nullptr) return "no track \"" + st.getProperty ("track", var()).toString() + "\"";
        const auto name = t->getName();
        done.track = name;
        auto* at = dynamic_cast<te::AudioTrack*> (t);
        auto* vp = at != nullptr ? at->getVolumePlugin() : nullptr;
        if (d == "volume" || d == "volumeBy")
        {
            if (vp == nullptr) return "that track has no fader";
            const float db = (float) jlimit (-60.0, 12.0, d == "volume" ? num ("db", 0) : vp->getVolumeDb() + num ("db", 0));
            done.from = String (vp->getVolumeDb(), 1) + " dB";
            vp->setVolumeDb (db);
            done.to = String (db, 1) + " dB"; return {};
        }
        if (d == "pan")
        {
            if (vp == nullptr) return "that track has no pan";
            const float p = (float) jlimit (-100.0, 100.0, num ("pan", 0));
            auto panText = [] (float v) { return v == 0 ? String ("centre") : String (std::abs (roundToInt (v))) + (v < 0 ? " L" : " R"); };
            done.from = panText (vp->getPan() * 100.0f);
            vp->setPan (p / 100.0f);
            done.to = panText (p); return {};
        }
        if (d == "mute") { t->setMute (onOff()); done.to = onOff() ? "on" : "off"; return {}; }
        if (d == "solo") { t->setSolo (onOff()); done.to = onOff() ? "on" : "off"; return {}; }
        if (d == "select") { project.selectTrack (t); done.to = name; return {}; }
        if (d == "rename")
        {
            const auto nn = st.getProperty ("name", var()).toString().trim();
            if (nn.isEmpty()) return "no name";
            t->setName (nn); done.from = name; done.to = nn; return {};
        }
        if (d == "colour" || d == "color")
        {
            auto hex = st.getProperty ("colour", st.getProperty ("color", var())).toString().trim().removeCharacters ("#");
            if (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdefABCDEF")) return "a colour as #RRGGBB";
            const auto c = Colour::fromString ("ff" + hex);
            const float hue = c.getHue() * 360.0f;
            if (hue > 35.0f && hue < 70.0f && c.getSaturation() > 0.3f) return "no yellow / amber colours";
            t->setColour (c); done.to = "#" + hex.toUpperCase(); return {};
        }
        if (d == "addPlugin")
        {
            // the name as the brain wrote it ("Pro-Q 4 (FabFilter)", "pro q4", "FabFilter Pro-Q 4"): letters and digits only,
            // the maker in brackets or in front allowed
            auto norm = [] (String x) { String o; for (auto ch : x.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (ch)) o += ch; return o; };
            const auto raw = st.getProperty ("plugin", var()).toString().trim();
            const auto want = raw.endsWithChar (')') && raw.containsChar ('(') ? raw.upToLastOccurrenceOf ("(", false, false).trim() : raw;
            const auto wN = norm (want), rawN = norm (raw);
            auto all = PluginChoice::all (e.engine);
            const PluginChoice* pick = nullptr;
            for (auto& c : all) if (norm (c.name) == wN) { pick = &c; break; }
            if (pick == nullptr) for (auto& c : all) if (norm (c.maker + c.name) == rawN || norm (c.name + c.maker) == rawN) { pick = &c; break; }
            if (pick == nullptr && wN.length() >= 3)
            {
                int best = 1 << 30;   // the shortest name that holds it ("Pro-Q 4" before "Pro-Q 4 (Mono)")
                for (auto& c : all) { const auto n = norm (c.name); if (n.contains (wN) && n.length() < best) { best = n.length(); pick = &c; } }
            }
            if (pick == nullptr) return "no plug-in \"" + want + "\" here";
            if (! TrackHelpers::addPluginToTrack (e, t, *pick, -1, false)) return "it would not load";
            done.to = pick->name; return {};
        }
        if (d == "removePlugin" || d == "bypass")
        {
            const auto want = st.getProperty ("plugin", var()).toString().trim().upToFirstOccurrenceOf (" (bypassed)", false, true);
            for (auto p : t->pluginList)
                if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && (p->getName().equalsIgnoreCase (want) || (want.length() >= 3 && p->getName().containsIgnoreCase (want))))
                {
                    const auto pn = p->getName();
                    if (d == "bypass") { p->setEnabled (! onOff()); done.from = pn; done.to = onOff() ? "bypassed" : "on"; }
                    else { p->deleteFromParent(); done.to = pn; }
                    return {};
                }
            return "no \"" + want + "\" on " + name;
        }
        // a plug-in on this track (as inspect / the project names it: "soothe3", "Pro-Q 4 (FabFilter)")
        auto norm = [] (String x) { String o; for (auto ch : x.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (ch)) o += ch; return o; };
        auto pluginOn = [&] () -> te::Plugin*
        {
            auto raw = st.getProperty ("plugin", var()).toString().trim().upToFirstOccurrenceOf (" (bypassed)", false, true);
            if (raw.endsWithChar (')') && raw.containsChar ('(')) raw = raw.upToLastOccurrenceOf ("(", false, false).trim();
            const auto w = norm (raw);
            te::Plugin* hit = nullptr;
            for (auto p : t->pluginList) if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && norm (p->getName()) == w) return p;
            for (auto p : t->pluginList) if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && w.length() >= 3 && norm (p->getName()).contains (w)) { hit = p; break; }
            return hit;
        };
        if (d == "send")
        {
            // to a return track: by name; a new one when there is none ("Reverb" gets Max Verb, "Delay" MS Delay)
            auto* at = dynamic_cast<te::AudioTrack*> (t);
            if (at == nullptr) return "only an audio / instrument track can send";
            const auto toName = st.getProperty ("to", var()).toString().trim();
            if (toName.isEmpty()) return "send to which return?";
            te::AudioTrack* ret = nullptr; int bus = -1;
            std::set<int> used;
            for (auto x : te::getAudioTracks (e))
                for (auto pl : x->pluginList)
                    if (auto r = dynamic_cast<te::AuxReturnPlugin*> (pl))
                    {
                        used.insert (r->busNumber.get());
                        if (x->getName().equalsIgnoreCase (toName) || (ret == nullptr && toName.length() >= 3 && x->getName().containsIgnoreCase (toName))) { ret = x; bus = r->busNumber.get(); }
                    }
            for (auto x : te::getAudioTracks (e)) for (auto pl : x->pluginList) if (auto s2 = dynamic_cast<te::AuxSendPlugin*> (pl)) used.insert (s2->busNumber.get());
            String made;
            if (ret == nullptr)
            {
                bus = 0; while (used.count (bus) > 0) ++bus;
                if (bus > 31) return "no free bus for a new return";
                ret = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr).get();
                if (ret == nullptr) return "could not make the return track";
                ret->setName (toName);
                if (auto r = dynamic_cast<te::AuxReturnPlugin*> (e.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
                { r->busNumber = bus; ret->pluginList.insertPlugin (*r, 0, nullptr); }
                auto fxName = st.getProperty ("plugin", var()).toString();
                if (fxName.isEmpty()) fxName = toName.containsIgnoreCase ("delay") || toName.containsIgnoreCase ("echo") || toName.containsIgnoreCase ("eho") ? "MS Delay" : "Max Verb";
                for (auto& c : PluginChoice::all (e.engine))
                    if (c.name.equalsIgnoreCase (fxName)) { TrackHelpers::addPluginToTrack (e, ret, c, -1, false); made = " (new return with " + c.name + ")"; break; }
            }
            te::AuxSendPlugin* snd = nullptr;
            for (auto pl : at->pluginList) if (auto s2 = dynamic_cast<te::AuxSendPlugin*> (pl); s2 != nullptr && s2->busNumber.get() == bus) snd = s2;
            done.from = snd != nullptr ? String (snd->getGainDb(), 1) + " dB" : String ("no send");
            if (snd == nullptr)
            {
                snd = dynamic_cast<te::AuxSendPlugin*> (e.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get());
                if (snd == nullptr) return "could not make the send";
                snd->busNumber = bus;
                const int vi = at->pluginList.indexOf (at->getVolumePlugin());
                at->pluginList.insertPlugin (*snd, vi < 0 ? -1 : vi + 1, nullptr);      // post-fader, as the strip makes it
            }
            const float db = (float) jlimit (-60.0, 6.0, num ("db", -12.0));
            snd->setGainDb (db);
            done.label = "Send to " + ret->getName() + made; done.to = String (db, 1) + " dB"; return {};
        }
        if (d == "automate")
        {
            // points at bars on the fader, the pan, or a plug-in's parameter
            const auto what = st.getProperty ("param", var()).toString().trim();
            te::AutomatableParameter* ap = nullptr;
            auto* at = dynamic_cast<te::AudioTrack*> (t);
            auto* vp = at != nullptr ? at->getVolumePlugin() : nullptr;
            const bool isVol = what.isEmpty() || what.equalsIgnoreCase ("volume") || what.equalsIgnoreCase ("fader");
            const bool isPan = what.equalsIgnoreCase ("pan");
            if (isVol || isPan) { if (vp == nullptr) return "that track has no fader"; ap = isVol ? vp->volParam.get() : vp->panParam.get(); }
            else
            {
                te::Plugin* pl = nullptr;
                auto normS = [] (String x) { String o; for (auto ch : x.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (ch)) o += ch; return o; };
                auto rawP = st.getProperty ("plugin", var()).toString().trim();
                if (rawP.endsWithChar (')') && rawP.containsChar ('(')) rawP = rawP.upToLastOccurrenceOf ("(", false, false).trim();
                const auto pw = normS (rawP);
                for (auto x : t->pluginList) if (pl == nullptr && normS (x->getName()).contains (pw) && pw.length() >= 3) pl = x;
                if (pl == nullptr) return "no plug-in \"" + st.getProperty ("plugin", var()).toString() + "\" on " + name;
                for (auto* x : pl->getAutomatableParameters()) if (ap == nullptr && normS (x->getParameterName()) == normS (what)) ap = x;
                for (auto* x : pl->getAutomatableParameters()) if (ap == nullptr && normS (what).length() >= 3 && normS (x->getParameterName()).contains (normS (what))) ap = x;
                if (ap == nullptr) return "no parameter \"" + what + "\" on " + pl->getName();
            }
            auto* pts = st.getProperty ("points", var()).getArray();
            if (pts == nullptr || pts->isEmpty()) return "no points";
            auto& curve = ap->getCurve();
            auto& ts = e.tempoSequence;
            int n = 0; String first, last;
            for (auto& pt : *pts)
            {
                const double bar = (double) pt.getProperty ("bar", var());
                if (bar < 1) continue;
                const int whole = (int) std::floor (bar);
                const auto at0 = ts.toTime (te::tempo::BarsAndBeats { whole - 1, te::BeatDuration::fromBeats ((bar - whole) * AI::Song::beatsPerBar (e)) });
                float v = 0;
                const auto val = pt.getProperty ("value", var());
                if (isVol) v = te::decibelsToVolumeFaderPosition ((float) val.toString().retainCharacters ("+-0123456789.,").replaceCharacter (',', '.').getDoubleValue());
                else if (isPan) v = jlimit (-1.0f, 1.0f, (float) val.toString().retainCharacters ("+-0123456789.,").getDoubleValue() / 100.0f);
                else if (auto err = aiParamValue (*ap, val, pt.getProperty ("norm", var()), v); err.isNotEmpty()) return err;
                curve.addPoint (at0, v, 0.0f, &e.getUndoManager());
                const auto txt = "bar " + String (bar, bar == std::floor (bar) ? 0 : 2) + " " + val.toString();
                if (n == 0) first = txt; last = txt; ++n;
            }
            if (n == 0) return "no point at a bar >= 1";
            done.label = "Automation: " + (isVol ? String ("fader") : isPan ? String ("pan") : ap->getParameterName());
            if (n == 1) { done.to = first; } else { done.from = first; done.to = last + " (" + String (n) + " points)"; }
            arrange.repaintClips(); return {};
        }
        if (d == "bass" || d == "melody")
        {
            auto* at = dynamic_cast<te::AudioTrack*> (t);
            if (at == nullptr || TrackHelpers::findInstrument (at) == nullptr) return name + " has no instrument (add one, e.g. Max Sampler / MS 4OSC Synth)";
            auto [a, b] = AI::Gen::targetBeats (e);
            if (d == "melody") { done.label = "Melody"; done.to = AI::Gen::melody (*at, a, b, aiRandom); }
            else
            {
                const auto sty = st.getProperty ("style", var()).toString().toLowerCase();
                const int idx = sty.contains ("808") ? 0 : sty.contains ("root") || sty.contains ("fifth") ? 2 : 1;
                done.label = "Bass line"; done.to = AI::Gen::bassLine (*at, project.getPatterns(), a, b, idx, aiRandom);
            }
            arrange.repaint(); return {};
        }
        if (d == "sidechain" || d == "inspect" || d == "set" || d == "preset")
        {
            auto* p = pluginOn();
            if (p == nullptr) return "no \"" + st.getProperty ("plugin", var()).toString() + "\" on " + name;
            if (d == "sidechain")
            {
                if (! p->canSidechain()) return p->getName() + " has no sidechain input";
                const auto from = st.getProperty ("from", var()).toString().trim();
                auto oldName = String ("none");
                for (auto x : aiTracks()) if (x->itemID == p->getSidechainSourceID()) oldName = x->getName();
                if (from.isEmpty() || from.equalsIgnoreCase ("none")) { p->setSidechainSourceID ({}); done.from = oldName; done.to = "none"; return {}; }
                auto* src = aiTrack (st.getProperty ("from", var()));
                if (src == nullptr) return "no track \"" + from + "\" to feed it";
                if (src == t) return "a track cannot feed its own plug-in";
                p->setSidechainSourceID (src->itemID);
                p->guessSidechainRouting();
                done.label = "Sidechain " + p->getName(); done.from = oldName; done.to = src->getName(); return {};
            }
            auto params = p->getAutomatableParameters();
            if (d == "inspect")
            {
                String info = "PLUG-IN \"" + p->getName() + "\" on track \"" + name + "\"" + (p->canSidechain() ? " (has a sidechain input)" : "") + "\nPARAMETERS (name = now [lowest .. highest]):\n";
                int n = 0;
                for (auto* ap : params)
                {
                    if (++n > 400) { info << "... (" << params.size() << " in all)\n"; break; }
                    const auto r = ap->getValueRange();
                    info << ap->getParameterName() << " = " << ap->getCurrentValueAsString().trim() << " [" << ap->valueToString (r.getStart()).trim() << " .. " << ap->valueToString (r.getEnd()).trim() << "]\n";
                }
                if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
                {
                    const int np = ext->getNumPrograms();
                    if (np > 1)
                    {
                        info << "PRESETS (factory programs): ";
                        for (int i = 0; i < jmin (np, 200); ++i) info << (i ? " | " : "") << ext->getProgramName (i);
                        info << "\nCURRENT PRESET: " << ext->getCurrentProgramName() << "\n";
                    }
                    else info << "PRESETS: none the plug-in tells the host about (its own preset browser only)\n";
                }
                done.info = info; done.to = p->getName() + " - " + String (params.size()) + " parameters"; return {};
            }
            if (d == "preset")
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (p);
                if (ext == nullptr || ext->getNumPrograms() <= 1) return p->getName() + " gives no presets to the host";
                const auto want = norm (st.getProperty ("name", var()).toString());
                int pick = -1;
                for (int i = 0; i < ext->getNumPrograms() && pick < 0; ++i) if (norm (ext->getProgramName (i)) == want) pick = i;
                for (int i = 0; i < ext->getNumPrograms() && pick < 0; ++i) if (want.length() >= 3 && norm (ext->getProgramName (i)).contains (want)) pick = i;
                if (pick < 0) return "no preset \"" + st.getProperty ("name", var()).toString() + "\"";
                done.from = ext->getCurrentProgramName();
                ext->setCurrentProgram (pick, true);
                done.label = p->getName() + " preset"; done.to = ext->getProgramName (pick); return {};
            }
            // set: the parameter by its name (or "#n"), the value in its own units / words, or "norm" 0..1
            const auto pw = st.getProperty ("param", var()).toString().trim();
            te::AutomatableParameter* ap = nullptr;
            if (pw.startsWithChar ('#')) { const int i = pw.substring (1).getIntValue() - 1; if (isPositiveAndBelow (i, params.size())) ap = params[i]; }
            for (auto* x : params) if (ap == nullptr && norm (x->getParameterName()) == norm (pw)) ap = x;
            for (auto* x : params) if (ap == nullptr && norm (pw).length() >= 3 && norm (x->getParameterName()).contains (norm (pw))) ap = x;
            if (ap == nullptr) return "no parameter \"" + pw + "\" on " + p->getName();
            float v = 0; const auto err = aiParamValue (*ap, st.getProperty ("value", var()), st.getProperty ("norm", var()), v);
            if (err.isNotEmpty()) return err;
            done.from = ap->getCurrentValueAsString().trim();
            ap->setParameter (v, sendNotification);
            done.label = ap->getParameterName() + " (" + p->getName() + ")"; done.to = ap->valueToString (v).trim(); return {};
        }
        return "not a step Max AI knows (" + d + ")";
    }

    void setStatus (const String& s)
    {
        statusMessage = s; statusIsError = looksLikeFailure (s);
        repaint (getLocalBounds().removeFromBottom (statusH));
        Timer::callAfterDelay (statusIsError ? 12000 : 4000, [this, s]
        {
            if (statusMessage == s) { statusMessage = {}; statusIsError = false; repaint (getLocalBounds().removeFromBottom (statusH)); }
        });
    }
    bool statusIsError = false;
    void mouseDown (const MouseEvent& e) override
    {
        // a click on the status bar puts a failure message away
        if (statusIsError && e.y >= getHeight() - statusH) { statusMessage = {}; statusIsError = false; repaint (getLocalBounds().removeFromBottom (statusH)); }
    }

    //==============================================================================
    // File actions
    void openDialog()
    {
        auto fc = std::make_shared<FileChooser> ("Open project", Settings::projectsDir(), "*.maxs;*.tracktionedit");
        fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc] (const FileChooser& c)
        {
            if (c.getResult().existsAsFile())
            {
                if (project.openProject (c.getResult())) setStatus ("Opened " + c.getResult().getFileName());
                else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Studio", "Could not open this project.");
            }
        });
    }

    void openSafeDialog()
    {
        auto fc = std::make_shared<FileChooser> ("Open project in safe mode", project.hasFile() ? project.getFile() : Settings::projectsDir(), "*.maxs;*.tracktionedit");
        fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, fc] (const FileChooser& c)
        {
            auto f = c.getResult();
            if (! f.existsAsFile()) return;
            confirmDiscard ([this, f]
            {
                auto n = project.openProjectSafe (f, f);
                if (n < 0) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Studio", "Could not open this project.");
                else setStatus ("Safe mode: " + String (n) + " plugin(s) taken out. Track > Restore plugins puts them back.");
            });
        });
    }

    void saveAsDialog (std::function<void()> then = {})
    {
        auto fc = std::make_shared<FileChooser> ("Save project", Settings::projectsDir().getChildFile (project.getTitle() + ".maxs"), "*.maxs");
        fc->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, fc, then] (const FileChooser& c)
        {
            auto f = c.getResult();
            if (f == File()) return;
            // every project gets its own folder (with its Backups inside)
            auto dir = f.getParentDirectory();
            if (dir.getFileName() != f.getFileNameWithoutExtension())
                dir = dir.getChildFile (f.getFileNameWithoutExtension());
            const auto target = dir.getChildFile (f.getFileName()).withFileExtension ("maxs");
            auto doIt = [this, dir, target, then]
            {
                dir.createDirectory();
                if (project.saveAs (target))
                {
                    const int n = collectOnSave();
                    if (n > 0) project.save();
                    setStatus (n > 0 ? "Saved (" + String (n) + " file" + (n == 1 ? "" : "s") + " collected into the project folder)" : String ("Saved"));
                    if (then) then();
                }
            };
            // the chooser only warned about the name typed - the project goes into its own folder, so the file actually
            // written may be another one: ask before replacing it (unless it is this very project)
            if (target.existsAsFile() && target != project.getFile())
            {
                AlertWindow::showOkCancelBox (MessageBoxIconType::WarningIcon, "Replace project?",
                                              "A project called \"" + target.getFileNameWithoutExtension() + "\" already exists in\n" + dir.getFullPathName()
                                                + "\n\nReplacing it overwrites that project.",
                                              "Replace", "Cancel", nullptr,
                                              ModalCallbackFunction::create ([doIt] (int r) { if (r == 1) doIt(); }));
                return;
            }
            doIt();
        });
    }

    void doSave()
    {
        if (project.hasFile())
        {
            const int n = collectOnSave();
            if (project.save()) setStatus (n > 0 ? "Saved (" + String (n) + " file" + (n == 1 ? "" : "s") + " collected into the project folder)" : String ("Saved"));
        }
        else saveAsDialog();
    }
    // Settings > General > Saving: audio used from other folders is copied into <project>/Audio when saving
    int collectOnSave()
    {
        if (! Prefs::flag ("project.collect")) return 0;
        return jmax (0, collectMedia());
    }

    void saveTemplateDialog()
    {
        auto* aw = new AlertWindow ("Save as template", "Name of the template:", MessageBoxIconType::NoIcon);
        aw->addTextEditor ("n", project.getTitle());
        aw->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int r)
        {
            if (r == 1 && project.saveAsTemplate (aw->getTextEditorContents ("n"))) setStatus ("Template saved");
        }), true);
    }

    void newFromTemplateMenu()
    {
        PopupMenu m;
        m.addItem ("Empty project", [this] { project.newProject (false); });
        m.addItem ("Beat starter (drums, 808, synth, vocals)", [this] { project.newProject (true); });
        auto files = Settings::templatesDir().findChildFiles (File::findFiles, false, "*.maxs");
        if (! files.isEmpty()) m.addSeparator();
        for (auto& f : files)
            m.addItem (f.getFileNameWithoutExtension(), [this, f] { project.newFromTemplate (f); });
        m.showMenuAsync ({});
    }

    void renderDialog()
    {
        showInWindow ("Render", new RenderDialog (project, [this] (const String& m) { setStatus (m); },
                                                  [this] (const File& f, bool cycle) { RenderQueue::add (f, cycle); setStatus ("Added to render queue"); }),
                      this, true);
    }

    //==============================================================================
    // Melodyne (any ARA 2 plugin): ⌘M opens the selected audio clip(s) in it, inside the clip
    // (no transfer pass). The clip keeps the plugin's edits; "Remove" returns to normal audio.
    static std::optional<PluginDescription> araPlugin (te::Engine& engine)
    {
        auto wanted = Settings::get().getValue ("araPlugin", "Melodyne");
        std::optional<PluginDescription> best;
        for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
            if (d.name.containsIgnoreCase (wanted) && ! d.isInstrument)
                if (! best || (d.pluginFormatName == "VST3" && best->pluginFormatName != "VST3")) best = d;
        return best;
    }

    bool pianoHasFocus() { return pianoVisible && piano.isShowing() && (piano.hasKeyboardFocus (true) || piano.isMouseOver (true)); }

    void editInMelodyne()
    {
        Array<te::WaveAudioClip*> clips;
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) clips.add (c);
        if (clips.isEmpty())
            if (auto at = project.selectedAudioTrack())
                for (auto c : at->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                        if (c->getPosition().time.contains (project.getEdit().getTransport().getPosition())) clips.add (w);
        if (clips.isEmpty()) { setStatus ("Select an audio clip, then Cmd+M"); return; }
        CrashTrail::note ("edit in Melodyne: " + clips.getFirst()->getName());
        // Cmd+M again on the clip that is shown: close the panel
        if (araVisible && araPanel.isShowingClip (clips.getFirst())) { araVisible = false; resized(); return; }
       #if TRACKTION_ENABLE_ARA
        auto desc = araPlugin (project.engine);
        if (! desc) { setStatus ("Melodyne (ARA) not found - scan your plugins in Settings"); return; }
        project.getEdit().getUndoManager().beginNewTransaction ("Edit in Melodyne");
        for (auto* c : clips)
            if (! c->isUsingARA())
            {
                c->araPluginDescription = *desc;
                c->setTimeStretchMode (te::TimeStretcher::ara);
                c->setupARA (false);
            }
        // the editor goes into the panel under the arrange (the project stays visible above it)
        showAraPanel (clips.getFirst(), 0);
        setStatus (desc->name + ": " + String (clips.size()) + " clip(s)");
       #else
        setStatus ("This build has no ARA support");
       #endif
    }

    void showAraPanel (te::WaveAudioClip::Ptr c, int attempt)
    {
        Timer::callAfterDelay (attempt == 0 ? 150 : 300, [sp = Component::SafePointer<MainComponent> (this), c, attempt]
        {
            if (sp == nullptr) return;
            auto* self = sp.getComponent();
            self->showAraPanelNow (c, attempt);
        });
    }
    void showAraPanelNow (te::WaveAudioClip::Ptr c, int attempt)
    {
        {
            if (c->getTrack() == nullptr) return;           // deleted meanwhile
            if (araPanel.showFor (*c)) { araVisible = true; resized(); return; }
            if (attempt < 10) showAraPanel (c, attempt + 1);    // the plugin finishes loading a moment later
            else setStatus ("Melodyne did not open - try again");
        }
    }

    void removeMelodyne()
    {
        CrashTrail::note ("remove Melodyne");
        araPanel.release(); araVisible = false; resized();     // its editor must go before the plugin does
        for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>())
            if (c->isUsingARA()) c->setTimeStretchMode (te::TimeStretcher::defaultMode);
        setStatus ("Melodyne removed from the selected clips");
    }

    //==============================================================================
    // + / - : the cursor glides to the next / previous grid line you can see at this zoom
    struct Glide : public Timer
    {
        std::function<void()> tick;
        void timerCallback() override { if (tick) tick(); }
    } glide;
    double glideFrom = 0, glideTo = 0, glideStart = 0;
    bool gliding = false;

    // Z (as in Logic): the selection fills the window; pressed again, the previous view comes back
    double zoomBackStart = -1, zoomBackPx = 0;
    void zoomToSelection()
    {
        auto& view = arrange.view;
        if (zoomBackStart >= 0) { view.startSec = zoomBackStart; view.pxPerSec = zoomBackPx; zoomBackStart = -1; view.changed(); return; }
        double s = 1.0e12, en = -1;
        for (auto* c : project.getSelection().getItemsOfType<te::Clip>())
        {
            s = jmin (s, c->getPosition().getStart().inSeconds());
            en = jmax (en, c->getPosition().getEnd().inSeconds());
        }
        if (en < 0 && view.hasMarquee()) { s = view.marqueeStart; en = view.marqueeEnd; }
        if (en < 0)
        {
            auto r = project.getEdit().getTransport().getLoopRange();
            if (r.getLength().inSeconds() > 0.01) { s = r.getStart().inSeconds(); en = r.getEnd().inSeconds(); }
        }
        if (en < 0) { arrange.zoomToFit(); return; }
        zoomBackStart = view.startSec; zoomBackPx = view.pxPerSec;
        arrange.zoomToRange (s, en);
    }

    // the end of the song: the end of its last clip
    te::TimeDuration songEnd()
    {
        double end = 0;
        for (auto* t : te::getClipTracks (project.getEdit()))
            for (auto* c : t->getClips()) end = jmax (end, c->getPosition().getEnd().inSeconds());
        return te::TimeDuration::fromSeconds (end);
    }

    // , and . : one bar back / forward (from the bar line the playhead is on)
    void moveBars (int dir)
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto& ts = e.tempoSequence;
        auto pos = tr.getPosition();
        // (2026-11-14, review Q2) by the bars the tempo map really has (6/8, 7/8 and time signature changes): it counted
        // a bar as numerator x 4 / denominator quarter notes while the engine's beat is the denominator's note
        auto bb = ts.toBarsAndBeats (pos);
        const bool onBar = bb.beats.inBeats() < 1.0e-6;
        int target = dir > 0 ? bb.bars + 1 : (onBar ? bb.bars - 1 : bb.bars);
        tracktion::tempo::BarsAndBeats to; to.bars = jmax (0, target);
        tr.setPosition (ts.toTime (to));
    }

    // Option+, / Option+. : the previous / next marker (the start of the song when there is none before)
    void goToMarker (int dir)
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto pos = tr.getPosition().inSeconds();
        double best = dir > 0 ? 1.0e12 : 0.0;
        for (auto* m : e.getMarkerManager().getMarkers())
        {
            auto t = m->getPosition().getStart().inSeconds();
            if (dir > 0 && t > pos + 0.001 && t < best) best = t;
            if (dir < 0 && t < pos - 0.001 && t > best) best = t;
        }
        if (dir > 0 && best > 1.0e11) { setStatus ("No marker after the playhead"); return; }
        tr.setPosition (te::TimePosition::fromSeconds (best));
    }

    // Logic's "Cut Section" / "Insert Silence" between the locators (the loop range), on every track
    // (309) a time range copied from every track (clips, automation), pasted later at the playhead
    te::TimeRange copiedTime;

    // the range [src] of every track (clips trimmed to it, automation points in it) put in again at `at`: room is made
    // first (everything from `at` on moves right by the length), so nothing is written over. One undo step.
    int pasteTimeRange (te::TimeRange src, te::TimePosition at, const String& undoName)
    {
        auto& e = project.getEdit();
        auto& ts = e.tempoSequence;
        const auto len = src.getLength();
        if (len.inSeconds() < 0.01) return 0;
        e.getUndoManager().beginNewTransaction (undoName);
        // the automation of the source, read before anything moves
        struct Auto { te::AutomatableParameter* p; float startV, endV; std::vector<std::pair<double, std::pair<float, float>>> pts; };
        std::vector<Auto> autos;
        for (auto* t : te::getAllTracks (e))
            for (auto* p : t->getAllAutomatableParams())
            {
                auto& c = p->getCurve();
                if (c.getNumPoints() == 0) continue;
                Auto a { p, c.getValueAt (src.getStart(), p->getCurrentValue()), c.getValueAt (src.getEnd(), p->getCurrentValue()), {} };
                for (auto& pt : c.getPointsInRegion (src))
                    a.pts.push_back ({ te::toTime (pt.time, ts).inSeconds() - src.getStart().inSeconds(), { pt.value, pt.curve } });
                autos.push_back (std::move (a));
            }
        te::insertSpaceIntoEdit (e, { at, len });
        if (src.getStart() >= at) src = src + len;               // the source moved right with everything after `at`
        const auto shift = at - src.getStart();
        int copies = 0;
        for (auto* ct : te::getClipTracks (e))
        {
            Array<te::Clip*> over;
            for (auto* c : ct->getClips())
                if (c->getPosition().time.overlaps (src)) over.add (c);
            for (auto* c : over)
            {
                TrackHelpers::captureARAForCopy (*c);
                auto copy = te::duplicateClip (*c);
                TrackHelpers::clearARACapture (*c);
                if (copy == nullptr) continue;
                // trimmed to the range (the audio stays where it plays), then moved to the new place
                if (copy->getPosition().getStart() < src.getStart()) copy->setStart (src.getStart(), true, false);
                if (copy->getPosition().getEnd() > src.getEnd()) copy->setEnd (src.getEnd(), true);
                copy->setStart (copy->getPosition().getStart() + shift, false, true);
                ++copies;
            }
        }
        for (auto& a : autos)
        {
            auto& c = a.p->getCurve();
            auto* um = &e.getUndoManager();
            c.addPoint (at, a.startV, 0.0f, um);
            for (auto& [dt, vc] : a.pts) c.addPoint (at + te::TimeDuration::fromSeconds (dt), vc.first, vc.second, um);
            c.addPoint (at + len - te::TimeDuration::fromSeconds (0.0005), a.endV, 0.0f, um);
        }
        arrange.repaintClips();
        return copies;
    }

    void sectionEdit (bool cut)
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto r = tr.getLoopRange();
        if (r.getLength().inSeconds() < 0.01) { setStatus ("Set a loop range first (Cmd+U from a marquee selection)"); return; }
        e.getUndoManager().beginNewTransaction (cut ? "Cut Section" : "Insert Silence");
        if (cut) te::deleteRegionOfTracks (e, r, false, te::CloseGap::yes, nullptr);
        else     te::insertSpaceIntoEdit (e, r);
        setStatus ((cut ? "Removed " : "Inserted ") + String (r.getLength().inSeconds(), 2) + " s "
                   + (cut ? "from every track" : "of silence on every track"));
        arrange.repaintClips();
    }

    void moveToGridLine (int dir)
    {
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto& ts = e.tempoSequence;
        auto from = gliding ? glideTo : tr.getPosition().inSeconds();
        auto bpm = ts.getTempoAt (te::TimePosition::fromSeconds (from)).getBpm();
        auto pxPerBeat = arrange.view.pxPerSec * 60.0 / jmax (1.0, bpm);
        auto grid = arrange.view.gridBeats;
        while (grid * pxPerBeat < 10.0) grid *= 2.0;        // lines too close together aren't drawn
        auto b = ts.toBeats (te::TimePosition::fromSeconds (from)).inBeats();
        auto target = dir > 0 ? (std::floor (b / grid + 1.0e-6) + 1.0) * grid : (std::ceil (b / grid - 1.0e-6) - 1.0) * grid;
        target = jmax (0.0, target);
        auto to = ts.toTime (te::BeatPosition::fromBeats (target)).inSeconds();
        if (tr.isPlaying()) { tr.setPosition (te::TimePosition::fromSeconds (to)); return; }
        glideFrom = tr.getPosition().inSeconds(); glideTo = to;
        glideStart = Time::getMillisecondCounterHiRes();
        gliding = true;
        glide.tick = [this]
        {
            auto t = jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() - glideStart) / 45.0);
            auto eased = 1.0 - std::pow (1.0 - t, 3.0);
            project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (glideFrom + (glideTo - glideFrom) * eased));
            if (t >= 1.0) { gliding = false; glide.stopTimer(); }
        };
        glide.startTimerHz (120);
    }

    //==============================================================================
    // Actions that live in menus, also in the Action List (so they can get a shortcut)
    struct Extra { String name, category; std::function<void()> fn; };
    std::vector<Extra> extras;
    static constexpr int extraBase = 10000, macroBase = 20000;
    // (307) custom actions: as many as are made (one DAW has no limit; it was 12). The ids run from macroBase; at
    // least 12 are listed so the first empty slots still show, then one per saved action, up to 1000
    static int macroCount() { return jlimit (12, 1000, QuickMacros::load().size() + 1); }

    void buildExtras()
    {
        auto add = [this] (const String& n, const String& c, std::function<void()> f) { extras.push_back ({ n, c, std::move (f) }); };
        auto audio = [this] (const String& what, std::function<void (te::WaveAudioClip&)> fn) { return [this, what, fn] { forSelectedAudio (fn, what); arrange.repaintClips(); }; };
        add ("Strip Silence", "Item", audio ("Strip silence", [] (te::WaveAudioClip& c) { Tools::stripSilence (c); }));
        add ("Normalize Clip (peak -1 dB)", "Item", audio ("Normalize", [] (te::WaveAudioClip& c) { Tools::normaliseClip (c, -1.0f, false); }));
        add ("Gain Staging (RMS -18 dBFS)", "Item", audio ("Gain staging", [] (te::WaveAudioClip& c) { Tools::normaliseClip (c, -18.0f, true); }));
        add ("Audio Quantize 100%", "Item", audio ("Audio quantize", [this] (te::WaveAudioClip& c) { Tools::quantizeAudio (c, arrange.view.gridBeats, 1.0f); }));
        add ("Audio Quantize 50%", "Item", audio ("Audio quantize", [this] (te::WaveAudioClip& c) { Tools::quantizeAudio (c, arrange.view.gridBeats, 0.5f); }));
        add ("Warp Transients to Grid", "Item", audio ("Warp to grid", [this] (te::WaveAudioClip& c) { Warp::warpToGrid (c, arrange.view.gridBeats, 1.0f); }));
        // (308) a straight 4/4 played in 6/8 / 12/8 feel: the hits onto 1/8 triplets (stretched between, or cut)
        add ("Warp to 6/8 Feel (by the beat)", "Item", audio ("Warp to 6/8 feel", [] (te::WaveAudioClip& c) { Warp::toSixEightFeel (c); }));
        add ("Warp Transients to 1/8 Triplets", "Item", audio ("Warp to triplets", [] (te::WaveAudioClip& c) { maxdsp::QuantizeGrid q; q.gridBeats = 0.5; q.triplet = true; Warp::warpToGrid (c, q); }));
        add ("Audio Quantize to 6/8 Feel (1/8 triplets, cut)", "Item", audio ("Audio quantize 6/8", [] (te::WaveAudioClip& c) { maxdsp::QuantizeGrid q; q.gridBeats = 0.5; q.triplet = true; Tools::quantizeAudio (c, q); }));
        add ("Follow Project Tempo", "Item", audio ("Follow tempo", [] (te::WaveAudioClip& c) { Warp::followTempo (c, Warp::analyse (c.edit.engine, c.getOriginalFile())); }));
        add ("Follow Project Key", "Item", audio ("Follow key", [] (te::WaveAudioClip& c) { Warp::followKey (c, Warp::analyse (c.edit.engine, c.getOriginalFile())); }));
        add ("Follow Chord Track", "Item", audio ("Follow chords", [] (te::WaveAudioClip& c) { Warp::followChords (c, Warp::analyse (c.edit.engine, c.getOriginalFile())); }));
        add ("Reverse Clip", "Item", audio ("Reverse", [] (te::WaveAudioClip& c) { c.setIsReversed (! c.getIsReversed()); }));
        add ("Save FX Chain...", "Track", [this] { saveChainDialog(); });
        add ("Freeze / Unfreeze Track", "Track", [this] { toggleFreeze(); });
        add ("AI: Name, Icon & Colour Tracks", "Track", [this] { aiNameTracks (false, false); });
        add ("AI: Rename Every Audio Track", "Track", [this] { aiNameTracks (true, false); });
        add ("AI: What Is On This Track?", "Track", [this] { aiWhatIsThis(); });
        for (int i = 0; i < (int) AI::Gen::styles().size(); ++i)
            add ("AI: Drum Beat " + String (AI::Gen::styles()[(size_t) i].name), "Track", [this, i] { aiBeat (i); });
        add ("AI: Chord Progression", "Track", [this] { aiChords(); });
        add ("AI: Find Song Parts", "Track", [this] { aiSong (-1); });
        add ("AI: Balance the Mix", "Track", [this] { aiMix(); });
        add ("AI: 808 Line", "Track", [this] { aiBass (0); });
        add ("AI: Bass Line", "Track", [this] { aiBass (1); });
        add ("AI: Melody", "Track", [this] { aiMelody(); });
        add ("Chop Sample to Step Rack", "Item", [this] { chopToRack(); });
        add ("Comp Takes...", "Item", [this] { showCompEditor(); });
        add ("Convert Audio to MIDI: Melody", "Item", [this] { audioToMidi (false); });
        add ("Convert Audio to MIDI: Drums", "Item", [this] { audioToMidi (true); });
        add ("Convert Audio to MIDI: Polyphonic", "Item", [this] { audioToMidi (2); });
        add (String (juce::CharPointer_UTF8 ("Stem Splitter\xe2\x80\xa6")), "Item", [this] { stemSplit(); });
        add (String (juce::CharPointer_UTF8 ("Match to Reference\xe2\x80\xa6")), "Item", [this] { matchToReference(); });
        add (String (juce::CharPointer_UTF8 ("Auto FX\xe2\x80\xa6")), "Item", [this] { autoFx(); });
        add ("Gain Staging: Every Audio Clip in the Project (RMS -18 dBFS)", "Item", [this]
        {
            auto& e = project.getEdit();
            e.getUndoManager().beginNewTransaction ("Gain staging (project)");
            int n = 0;
            for (auto t : te::getAudioTracks (e))
                for (auto c : t->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c)) { Tools::normaliseClip (*w, -18.0f, true); ++n; }
            arrange.repaintClips();
            setStatus ("Gain staging: " + String (n) + " audio clips set to about -18 dBFS RMS (faders untouched)");
        });
        add (ExternalEditors::name (1).isEmpty() ? String ("Open in External Editor 2") : "Open in " + ExternalEditors::name (1), "Item", [this] { for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) { ClipProperties::openInEditor (project, c, 1); break; } });
        add ("Choose External Editors...", "Options", [this]
        {
            PopupMenu m;
            for (int i = 0; i < 2; ++i)
            {
                auto key = String (i == 0 ? "externalEditor1" : "externalEditor2");
                File app (Settings::get().getValue (key));
                m.addItem ("Editor " + String (i + 1) + ": " + (app.exists() ? app.getFileNameWithoutExtension() : String ("(none)")) + String (juce::CharPointer_UTF8 ("  \xe2\x80\x94 change\xe2\x80\xa6")), [key]
                {
                    Settings::get().setValue (key, String());
                    auto fc = std::make_shared<FileChooser> ("Choose the external audio editor app", File ("/Applications"), "*.app");
                    fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                                     [fc, key] (const FileChooser& c) { if (c.getResult().exists()) Settings::get().setValue (key, c.getResult().getFullPathName()); });
                });
            }
            m.showMenuAsync ({});
        });
        add ("Tempo Detect: Set Project Tempo from Clip", "Item", [this] { smartTempo (false); });
        add ("Tempo Detect: Follow the Playing (tempo map)", "Item", [this] { smartTempo (true); });
        add ("MIDI Learn (on/off)", "Track", [this] { toggleMidiLearn(); });
        add ("MIDI Controller Mappings...", "Track", [this] { showToolWindow ("MIDI Controller Mappings", new MappingsPanel (project.getEdit()), this, true, commands.getKeyMappings()); });
        add ("Capture MIDI (keep what was just played)", "Record", [this] { captureMidi(); });
        add ("Add Clip FX...", "Item", [this] { for (auto c : project.getSelection().getItemsOfType<te::AudioClipBase>()) { showClipFxSearch (*c); break; } });
        add ("Load FX Chain...", "Track", [this] { loadChainMenu(); });
        for (int i = 1; i <= 4; ++i)
        {
            add ("Store Mix Snapshot " + String (i), "Track", [this, i] { Tools::storeSnapshot (project.getEdit(), i); setStatus ("Mix snapshot " + String (i) + " stored"); });
            add ("Recall Mix Snapshot " + String (i), "Track", [this, i] { Tools::recallSnapshot (project.getEdit(), i); setStatus ("Mix snapshot " + String (i) + " recalled"); });
        }
        add ("Restore Plugins Taken Out in Safe Mode", "Track", [this] { setStatus (String (project.restoreSafeModePlugins()) + " plugin(s) restored"); });
        add ("Open in Safe Mode...", "File", [this] { openSafeDialog(); });
        add ("Render Queue...", "File", [this] { showToolWindow ("Render Queue", new RenderQueue (project), this, true, commands.getKeyMappings()); });
        add ("Add to Render Queue", "File", [this] { project.save(); project.waitForWrites(); if (project.hasFile()) { RenderQueue::add (project.getFile(), false); setStatus ("Added to render queue"); } });
        add ("Spectrum Analyzer (full screen)", "View", [] { SpectrumWindow::show(); });
        // (302) window layouts, 5 of them (one DAW keeps 10 "screensets"): which panels are open, the zoom and track height
        for (int i = 1; i <= 5; ++i)
        {
            add ("Save Layout " + String (i), "View", [this, i] { saveLayout (i); setStatus ("Layout " + String (i) + " saved"); });
            add ("Recall Layout " + String (i), "View", [this, i] { setStatus (recallLayout (i) ? "Layout " + String (i) + " recalled" : "Layout " + String (i) + " is empty: save it first"); });
        }
        add ("Media Browser: Dock Right / Bottom", "View", [this] { Settings::get().setValue ("browserDock", browser.isBottom() ? "right" : "bottom"); resized(); });
        add ("Dropped Loops Follow Tempo & Key (on/off)", "Options", [this] { auto on = ! Settings::get().getBoolValue ("followOnDrop", true); Settings::get().setValue ("followOnDrop", on); setStatus (on ? "Loops follow the project" : "Loops stay as they are"); });
        add ("New Tracks Start with EQ (on/off)", "Options", [this] { auto on = ! Settings::get().getBoolValue ("defaultEqOnNewTracks", true); Settings::get().setValue ("defaultEqOnNewTracks", on); setStatus (on ? "New tracks get the channel EQ" : "New tracks start empty"); });
        add ("Metronome: Only While Recording (on/off)", "Transport", [this] { Prefs::S().set ("metronome.when", project.getEdit().clickTrackRecordingOnly.get() ? 0 : 1); });
    }

    //==============================================================================
    // ApplicationCommandTarget
    ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }

    void getAllCommands (Array<CommandID>& c) override
    {
        for (int i = Cmd::newProject; i < Cmd::lastCmd; ++i) c.add (i);
        for (int i = 0; i < (int) extras.size(); ++i) c.add (extraBase + i);
        for (int i = 0, n = macroCount(); i < n; ++i) c.add (macroBase + i);
    }

    void getCommandInfo (CommandID id, ApplicationCommandInfo& info) override
    {
        using K = KeyPress;
        auto cmdK = ModifierKeys::commandModifier, sh = ModifierKeys::shiftModifier, alt = ModifierKeys::altModifier;
        // Control as its own key: on the Mac it differs from Command; elsewhere Command IS Control, so the
        // Control shortcuts take Control+Shift+Alt there (Ctrl+Z was both Undo and Insert Silence, Ctrl+A both
        // Select All and Show Automation, ...)
       #if JUCE_MAC
        const int ctrlX = ModifierKeys::ctrlModifier;
       #else
        const int ctrlX = ModifierKeys::ctrlModifier | ModifierKeys::shiftModifier | ModifierKeys::altModifier;
       #endif
        if (id >= extraBase && id - extraBase < (int) extras.size())
        {
            auto& x = extras[(size_t) (id - extraBase)];
            info.setInfo (x.name, {}, x.category, 0);
            return;
        }
        if (id >= macroBase && id < macroBase + 1000)
        {
            auto ms = QuickMacros::load();
            auto i = id - macroBase;
            info.setInfo ("Quick Action " + String (i + 1) + (isPositiveAndBelow (i, ms.size()) ? ": " + ms[i].name : String (" (empty)")), {}, "Quick Actions", 0);
            return;
        }
        switch (id)
        {
            case Cmd::newProject:     info.setInfo ("New Project", {}, "File", 0); info.addDefaultKeypress ('n', cmdK); break;
            case Cmd::openProject:    info.setInfo (String (juce::CharPointer_UTF8 ("Open\xe2\x80\xa6")), {}, "File", 0); info.addDefaultKeypress ('o', cmdK); break;
            case Cmd::save:           info.setInfo ("Save", {}, "File", 0); info.addDefaultKeypress ('s', cmdK); break;
            case Cmd::saveAs:         info.setInfo (String (juce::CharPointer_UTF8 ("Save As\xe2\x80\xa6")), {}, "File", 0); info.addDefaultKeypress ('s', cmdK | sh); break;
            case Cmd::saveNewVersion: info.setInfo ("Save New Version", {}, "File", 0); info.addDefaultKeypress (K::returnKey, cmdK); break;
            case Cmd::saveTemplate:   info.setInfo (String (juce::CharPointer_UTF8 ("Save as Template\xe2\x80\xa6")), {}, "File", 0); break;
            case Cmd::newFromTemplate:info.setInfo (String (juce::CharPointer_UTF8 ("New from Template\xe2\x80\xa6")), {}, "File", 0); break;
            case Cmd::render:         info.setInfo (String (juce::CharPointer_UTF8 ("Render to File\xe2\x80\xa6")), {}, "File", 0); info.addDefaultKeypress ('r', cmdK | sh); break;
            case Cmd::backupNow:      info.setInfo ("Back Up Now", {}, "File", 0); break;
            case Cmd::about:          info.setInfo ("About Max Studio", {}, "Help", 0); break;
            case Cmd::shortcutSheet:  info.setInfo ("Keyboard Shortcuts", {}, "Help", 0); info.addDefaultKeypress ('/', cmdK); break;
            case Cmd::scrollInPlay:   info.setInfo ("Scroll in Play (playhead in the middle)", "While playing, the playhead stays in the middle and the song glides under it", "View", 0); info.addDefaultKeypress ('f', ctrlX | ModifierKeys::shiftModifier); info.setTicked (arrange.view.scrollInPlay); break;
            case Cmd::chordPads:      info.setInfo (String (juce::CharPointer_UTF8 ("Chord Pads & Keyboard\xe2\x80\xa6")), {}, "Window", 0); info.addDefaultKeypress ('k', alt); break;
            case Cmd::trackManager:   info.setInfo (String (juce::CharPointer_UTF8 ("Track Manager\xe2\x80\xa6")), "Every track in one table: show / hide, on, mute, solo, record, freeze, output", "Track", 0); break;
            case Cmd::maxAI:          info.setInfo (String (CharPointer_UTF8 ("Max AI\xe2\x80\xa6")), "Say what you want done in the project", "Window", 0); info.addDefaultKeypress ('k', cmdK | sh); break;
            case Cmd::bigClock:       info.setInfo (String (juce::CharPointer_UTF8 ("Big Clock\xe2\x80\xa6")), "The playhead in large type (bars, time, tempo)", "Window", 0); break;
            case Cmd::performanceWin: info.setInfo (String (juce::CharPointer_UTF8 ("Performance\xe2\x80\xa6")), "What the audio engine and each track cost now", "Window", 0); break;
            case Cmd::settings:       info.setInfo (String (juce::CharPointer_UTF8 ("Settings\xe2\x80\xa6")), {}, "Options", 0); info.addDefaultKeypress (',', cmdK); break;
            case Cmd::playStop:       info.setInfo ("Play / Stop", {}, "Transport", 0); info.addDefaultKeypress (K::spaceKey, 0); break;
            case Cmd::record:         info.setInfo ("Record", {}, "Transport", 0); info.addDefaultKeypress ('*', 0); break;
            case Cmd::goStart:        info.setInfo ("Go to Start", {}, "Transport", 0); info.addDefaultKeypress (K::homeKey, cmdK); info.addDefaultKeypress (K::returnKey, 0); info.addDefaultKeypress (K::homeKey, 0); break;
            case Cmd::goEnd:          info.setInfo ("Go to End", "The end of the last clip", "Transport", 0); info.addDefaultKeypress (K::endKey, 0); info.addDefaultKeypress (K::endKey, cmdK); break;
            case Cmd::rewindBar:      info.setInfo ("Rewind One Bar", {}, "Transport", 0); info.addDefaultKeypress (',', 0); break;
            case Cmd::forwardBar:     info.setInfo ("Forward One Bar", {}, "Transport", 0); info.addDefaultKeypress ('.', 0); break;
            case Cmd::prevMarker:     info.setInfo ("Go to Previous Marker", {}, "Transport", 0); info.addDefaultKeypress (',', alt); break;
            case Cmd::nextMarker:     info.setInfo ("Go to Next Marker", {}, "Transport", 0); info.addDefaultKeypress ('.', alt); break;
            case Cmd::copyTime:       info.setInfo ("Copy Time Between Locators", "Every track's clips and automation between the locators, for Paste Time", "Edit", 0); break;
            case Cmd::pasteTime:      info.setInfo ("Paste Time at Playhead", "Puts the copied time in at the playhead on every track; what was after it moves right", "Edit", 0); break;
            case Cmd::duplicateTime:  info.setInfo ("Duplicate Time Between Locators", "Every track's clips and automation between the locators again right after them; the rest moves right", "Edit", 0); break;
            case Cmd::cutSection:     info.setInfo ("Cut Section Between Locators", "Removes the loop range from every track (markers and later clips move left)", "Edit", 0);
                                      info.addDefaultKeypress ('x', cmdK | ctrlX); break;
            case Cmd::insertSilence:  info.setInfo ("Insert Silence Between Locators", "Pushes everything from the loop start to the right by the loop length", "Edit", 0);
                                      info.addDefaultKeypress ('z', cmdK | ctrlX); break;
            case Cmd::toggleLoop:     info.setInfo ("Cycle", "Play / record the cycle range over and over", "Transport", 0); info.addDefaultKeypress ('l', cmdK | alt); info.setTicked (project.getEditPtr() != nullptr && project.getEdit().getTransport().looping.get()); break;
            case Cmd::toggleMaster:   info.setInfo ("Master Channel", "The master channel on the right; off hides it (e.g. while its analyser is shown on another device)", "View", 0); info.addDefaultKeypress (KeyPress::F4Key, 0); info.setTicked (masterVisible); break;
            case Cmd::prevClip:       info.setInfo ("Select Previous Clip", "The clip before the selected one on its track", "Edit", 0); info.addDefaultKeypress (KeyPress::leftKey, 0); break;
            case Cmd::extendLeft:     info.setInfo ("Extend Selection Left", "Shift + Left: the selection grows to the clip before (or shrinks back), as in the Finder", "Edit", 0); info.addDefaultKeypress (KeyPress::leftKey, sh); break;
            case Cmd::extendRight:    info.setInfo ("Extend Selection Right", "Shift + Right: the selection grows to the clip after (or shrinks back), as in the Finder", "Edit", 0); info.addDefaultKeypress (KeyPress::rightKey, sh); break;
            case Cmd::clipTrackUp:    info.setInfo ("Move Clips to Track Above", "The selected clips go to the track above, at the same time (Ctrl + Option + Cmd + Up)", "Item", 0); info.addDefaultKeypress (KeyPress::upKey, cmdK | alt | ModifierKeys::ctrlModifier); break;
            case Cmd::clipTrackDown:  info.setInfo ("Move Clips to Track Below", "The selected clips go to the track below, at the same time (Ctrl + Option + Cmd + Down)", "Item", 0); info.addDefaultKeypress (KeyPress::downKey, cmdK | alt | ModifierKeys::ctrlModifier); break;
            case Cmd::extendUp:       info.setInfo ("Extend Selection Up", "Shift + Up: clips - to the track above; tracks - the track above joins (or leaves), as in the Finder", "Edit", 0); info.addDefaultKeypress (KeyPress::upKey, sh); break;
            case Cmd::extendDown:     info.setInfo ("Extend Selection Down", "Shift + Down: clips - to the track below; tracks - the track below joins (or leaves), as in the Finder", "Edit", 0); info.addDefaultKeypress (KeyPress::downKey, sh); break;
            case Cmd::nextClip:       info.setInfo ("Select Next Clip", "The clip after the selected one on its track", "Edit", 0); info.addDefaultKeypress (KeyPress::rightKey, 0); break;
            case Cmd::waveZoomIn:     info.setInfo ("Waveform Zoom In", "Bigger waveforms (the sound does not change)", "View", 0); info.addDefaultKeypress (KeyPress::upKey, cmdK | alt | ModifierKeys::shiftModifier); break;
            case Cmd::waveZoomOut:    info.setInfo ("Waveform Zoom Out", "Smaller waveforms (the sound does not change)", "View", 0); info.addDefaultKeypress (KeyPress::downKey, cmdK | alt | ModifierKeys::shiftModifier); break;
            case Cmd::cycleToSelection: info.setInfo ("Cycle the Selection", "Makes the time selection, the selected clips or the bar under the playhead the cycle, and turns the cycle on", "Transport", 0); info.addDefaultKeypress ('p', 0); break;
            case Cmd::toggleClick:    info.setInfo ("Metronome", {}, "Transport", 0); info.addDefaultKeypress ('k', 0); info.addDefaultKeypress ('k', cmdK); info.setTicked (project.getEditPtr() && project.getEdit().clickTrackEnabled.get()); break;
            case Cmd::tapTempo:       info.setInfo ("Tap Tempo", {}, "Transport", 0); info.addDefaultKeypress ('t', cmdK | alt | sh); break;
            case Cmd::mixerWindow:    info.setInfo ("Mixer in Its Own Window", "The mixer in a window of its own, on the second screen when there is one", "Window", 0); info.setTicked (mixerOwnWindow != nullptr); break;
            case Cmd::showMixer:      info.setInfo ("Mixer", {}, "Window", 0); info.addDefaultKeypress (K::F3Key, 0); info.setTicked (mixerVisible); break;
            case Cmd::showBrowser:    info.setInfo ("Media Browser", {}, "Window", 0); info.addDefaultKeypress (K::F5Key, 0); info.setTicked (browserVisible); break;
            case Cmd::showRack:       info.setInfo ("Step Rack", {}, "Window", 0); info.addDefaultKeypress (K::F6Key, 0); info.setTicked (rackVisible); break;
            case Cmd::toggleInspector: info.setInfo ("Inspector", {}, "View", 0); info.addDefaultKeypress ('i', 0); info.setTicked (inspectorVisible); break;
            case Cmd::toggleLibrary:   info.setInfo ("Library", {}, "View", 0); info.addDefaultKeypress ('y', 0); info.setTicked (browserVisible); break;
            case Cmd::toggleQuickHelp: info.setInfo ("Quick Help", {}, "Help", 0); info.addDefaultKeypress ('/', sh); info.addDefaultKeypress ('?', sh); info.setTicked (tooltips != nullptr); break;
            case Cmd::toggleToolbar:   info.setInfo ("Toolbar", {}, "View", 0); info.addDefaultKeypress ('t', ctrlX); info.setTicked (toolbarVisible); break;
            case Cmd::toggleSmart:     info.setInfo ("Quick Controls", {}, "View", 0); info.addDefaultKeypress ('b', 0); info.setTicked (smartVisible); break;
            case Cmd::showEditors:     info.setInfo ("Editors", {}, "View", 0); info.setTicked (pianoVisible || audioEdVisible); break;
            case Cmd::loopToMarquee:  info.setInfo ("Set Loop to Marquee Selection", {}, "Edit", 0); info.addDefaultKeypress ('u', cmdK); break;
            case Cmd::takeVol:   info.setInfo ("Show Take Volume Envelope", {}, "Item", 0); break;
            case Cmd::takePan:   info.setInfo ("Show Take Pan Envelope", {}, "Item", 0); break;
            case Cmd::takePitch: info.setInfo ("Show Take Pitch Envelope", {}, "Item", 0); break;
            case Cmd::toggleSmartTool: info.setInfo ("Smart Tool", {}, "Options", 0); info.addDefaultKeypress (K::F6Key, ModifierKeys::altModifier); info.setTicked (Settings::get().getBoolValue ("smartTool", true)); break;
            case Cmd::nextTransient:  info.setInfo ("Tab to Next Transient", {}, "Transport", 0); info.addDefaultKeypress (K::tabKey, 0); break;
            case Cmd::prevTransient:  info.setInfo ("Tab to Previous Transient", {}, "Transport", 0); info.addDefaultKeypress (K::tabKey, ModifierKeys::shiftModifier); break;
            case Cmd::toggleChordTrack: info.setInfo ("Chord Track", {}, "View", 0); info.addDefaultKeypress ('c', ModifierKeys::altModifier | ModifierKeys::shiftModifier); info.setTicked (arrange.showChords); break;
            case Cmd::detectChords:   info.setInfo ("Detect Chords from Audio", {}, "Item", 0); break;
            case Cmd::clipGainUp:     info.setInfo ("Clip Gain +1 dB", {}, "Item", 0); info.addDefaultKeypress (K::numberPad8, 0); break;
            case Cmd::slipLeft:       info.setInfo ("Slip Contents Left", "The audio / notes inside every selected clip one grid step left (the clips stay); Shift: a fine step", "Item", 0); info.addDefaultKeypress (K::leftKey, ModifierKeys::altModifier); info.addDefaultKeypress (K::leftKey, ModifierKeys::altModifier | ModifierKeys::shiftModifier); break;
            case Cmd::slipRight:      info.setInfo ("Slip Contents Right", "The audio / notes inside every selected clip one grid step right (the clips stay); Shift: a fine step", "Item", 0); info.addDefaultKeypress (K::rightKey, ModifierKeys::altModifier); info.addDefaultKeypress (K::rightKey, ModifierKeys::altModifier | ModifierKeys::shiftModifier); break;
            case Cmd::clipGainDown:   info.setInfo ("Clip Gain -1 dB", {}, "Item", 0); info.addDefaultKeypress (K::numberPad5, 0); break;
            case Cmd::clipGainReset:  info.setInfo ("Clip Gain Reset (0 dB)", {}, "Item", 0); info.addDefaultKeypress (K::numberPad0, 0); break;
            case Cmd::clipPitchUp:    info.setInfo ("Clip Pitch +1 Semitone", {}, "Item", 0); info.addDefaultKeypress (K::numberPad8, cmdK); break;
            case Cmd::clipPitchDown:  info.setInfo ("Clip Pitch -1 Semitone", {}, "Item", 0); info.addDefaultKeypress (K::numberPad5, cmdK); break;
            case Cmd::clipOctaveUp:   info.setInfo ("Clip Pitch +1 Octave", {}, "Item", 0); info.addDefaultKeypress (K::numberPad8, cmdK | alt); break;
            case Cmd::clipOctaveDown: info.setInfo ("Clip Pitch -1 Octave", {}, "Item", 0); info.addDefaultKeypress (K::numberPad5, cmdK | alt); break;
            case Cmd::clipPitchReset: info.setInfo ("Clip Pitch Reset", {}, "Item", 0); info.addDefaultKeypress (K::numberPad0, cmdK); break;
            case Cmd::automateLastTouched: info.setInfo ("Automate Last Touched Parameter", {}, "Track", 0); info.addDefaultKeypress (K::F9Key, 0); break;
            case Cmd::trackColour:    info.setInfo (String (juce::CharPointer_UTF8 ("Track Colour\xe2\x80\xa6")), {}, "Track", 0); info.addDefaultKeypress ('c', ModifierKeys::altModifier); break;
            case Cmd::importFromProject: info.setInfo (String (juce::CharPointer_UTF8 ("Import from Project\xe2\x80\xa6")), {}, "File", 0); info.addDefaultKeypress ('i', cmdK | sh); break;
            case Cmd::copy:           info.setInfo ("Copy (tracks or clips)", {}, "Edit", 0); info.addDefaultKeypress ('c', cmdK); break;
            case Cmd::paste:          info.setInfo ("Paste", {}, "Edit", 0); info.addDefaultKeypress ('v', cmdK); break;
            case Cmd::toggleGlobal:   info.setInfo ("Global Tracks", "Arrange, markers, signature, tempo and chords above the first track", "View", 0); info.addDefaultKeypress ('g', sh); info.setTicked (GlobalLanes::isOpen()); break;
            case Cmd::toggleArranger: info.setInfo ("Arranger Track", {}, "View", 0); info.addDefaultKeypress ('a', ModifierKeys::altModifier | ModifierKeys::shiftModifier); info.setTicked (arrange.showArranger); break;
            case Cmd::cut:            info.setInfo ("Cut (marquee range or clips)", {}, "Edit", 0); info.addDefaultKeypress ('x', cmdK); break;
            case Cmd::rippleCycle:    info.setInfo ("Ripple Edit: Off / Per Track / All Tracks", {}, "Edit", 0); info.addDefaultKeypress ('p', alt);
                                      info.setTicked (rippleMode() != 0); break;
            case Cmd::closePluginWindows: info.setInfo ("Close Plugin Windows", {}, "Window", 0); info.addDefaultKeypress (K::escapeKey, 0); break;
            case Cmd::openSlot1: case Cmd::openSlot2: case Cmd::openSlot3: case Cmd::openSlot4: case Cmd::openSlot5:
            case Cmd::openSlot6: case Cmd::openSlot7: case Cmd::openSlot8: case Cmd::openSlot9: case Cmd::openSlot10:
            {
                auto n = id - Cmd::openSlot1 + 1;
                info.setInfo ("Open Plugin in Slot " + String (n), {}, "Track", 0);
                info.addDefaultKeypress (n == 10 ? '0' : '0' + n, ModifierKeys::altModifier);   // top-row digits, not the numpad
                break;
            }
            case Cmd::actionList:     info.setInfo (String (juce::CharPointer_UTF8 ("Action List\xe2\x80\xa6")), {}, "Options", 0); info.addDefaultKeypress ('a', cmdK | sh); break;
            case Cmd::mouseActions:   info.setInfo (String (juce::CharPointer_UTF8 ("Mouse Actions\xe2\x80\xa6")), "What a click or a drag does in each place, with each modifier", "Options", 0); break;
            case Cmd::toggleMonoStereo: info.setInfo ("Mono / Stereo (two clips selected: merge to stereo)", {}, "Edit", 0); break;
            case Cmd::takeReset: info.setInfo ("Reset Take Envelopes", {}, "Item", 0); break;
            case Cmd::nextTake:         info.setInfo ("Next Take", {}, "Item", 0); info.addDefaultKeypress ('t', ModifierKeys::shiftModifier); break;
            case Cmd::prevTake:         info.setInfo ("Previous Take", {}, "Item", 0); info.addDefaultKeypress ('t', ModifierKeys::shiftModifier | ctrlX); break;
            case Cmd::explodeTakes:     info.setInfo ("Explode Takes to New Tracks", {}, "Item", 0); break;
            case Cmd::showRouting:      info.setInfo (String (juce::CharPointer_UTF8 ("Routing Matrix\xe2\x80\xa6")), {}, "Track", 0); info.addDefaultKeypress ('r', ModifierKeys::altModifier); break;
            case Cmd::toggleTempoTrack: info.setInfo ("Tempo Track", {}, "View", 0); info.addDefaultKeypress ('g', ModifierKeys::altModifier); info.setTicked (arrange.showTempo && GlobalLanes::isOpen()); break;
            case Cmd::toggleAutomation: info.setInfo ("Automation", {}, "Track", 0); info.addDefaultKeypress ('a', ctrlX); info.setTicked (project.selectedTrack != nullptr && Automation::isShown (*project.selectedTrack)); break;
            case Cmd::showPiano:      info.setInfo ("Piano Roll", {}, "Window", 0); info.addDefaultKeypress (K::F7Key, 0); info.setTicked (pianoVisible); break;
            case Cmd::showArrange:    info.setInfo ("Arrange", {}, "Window", 0); break;
            case Cmd::quickFx:        info.setInfo (String (juce::CharPointer_UTF8 ("Quick FX\xe2\x80\xa6")), {}, "Track", 0); info.addDefaultKeypress ('f', ctrlX); break;
            case Cmd::addTrack:       info.setInfo (String (juce::CharPointer_UTF8 ("New Track\xe2\x80\xa6")), {}, "Track", 0); info.addDefaultKeypress (K::insertKey, 0); break;
            case Cmd::addAudioTrack:  info.setInfo ("New Audio Track", {}, "Track", 0); info.addDefaultKeypress ('a', cmdK | alt); break;
            case Cmd::addMidiTrack:   info.setInfo ("New Instrument Track", {}, "Track", 0); info.addDefaultKeypress ('s', cmdK | alt); break;
            case Cmd::deleteTracks:   info.setInfo ("Delete Track", {}, "Track", 0); info.addDefaultKeypress (K::deleteKey, sh); break;
            case Cmd::prevTrack:      info.setInfo ("Previous Track", {}, "Track", 0); info.addDefaultKeypress (K::upKey, 0); break;
            case Cmd::nextTrack:      info.setInfo ("Next Track", {}, "Track", 0); info.addDefaultKeypress (K::downKey, 0); break;
            case Cmd::muteTrack:      info.setInfo ("Mute Track", {}, "Track", 0); info.addDefaultKeypress ('m', 0); info.setTicked (project.selectedTrack != nullptr && project.selectedTrack->isMuted (false)); break;
            case Cmd::soloTrack:      info.setInfo ("Solo Track", {}, "Track", 0); info.addDefaultKeypress ('s', 0); info.setTicked (project.selectedTrack != nullptr && project.selectedTrack->isSolo (false)); break;
            case Cmd::split:          info.setInfo ("Split at Playhead", {}, "Item", 0); info.addDefaultKeypress ('a', 0); break;
            case Cmd::deleteItems:    info.setInfo ("Delete", {}, "Item", 0); info.addDefaultKeypress (K::deleteKey, 0); info.addDefaultKeypress (K::backspaceKey, 0); break;
            case Cmd::muteItem:       info.setInfo ("Mute Item", {}, "Item", 0); info.addDefaultKeypress ('w', 0); break;
            case Cmd::glue:           info.setInfo ("Glue Items", "Joins the selected clips on a track into one (audio is rendered, MIDI notes are merged)", "Item", 0); info.addDefaultKeypress ('j', ModifierKeys::commandModifier); break;
            case Cmd::duplicate:      info.setInfo ("Duplicate", {}, "Item", 0); info.addDefaultKeypress ('d', cmdK); break;
            case Cmd::itemProps:      info.setInfo (String (juce::CharPointer_UTF8 ("Item Properties\xe2\x80\xa6")), {}, "Item", 0); info.addDefaultKeypress (K::F1Key, 0); break;
            case Cmd::tempoMatch:     info.setInfo (String (juce::CharPointer_UTF8 ("Tempo Match\xe2\x80\xa6")), {}, "Item", 0); info.addDefaultKeypress ('7', cmdK | alt | sh | ctrlX); break;
            case Cmd::externalEdit:   info.setInfo (ExternalEditors::name (0).isEmpty() ? String ("Open in External Editor") : "Open in " + ExternalEditors::name (0), {}, "Item", 0); info.addDefaultKeypress ('e', cmdK | alt | sh); break;
            case Cmd::undo:           info.setInfo ("Undo", {}, "Edit", 0); info.addDefaultKeypress ('z', cmdK); break;
            case Cmd::redo:           info.setInfo ("Redo", {}, "Edit", 0); info.addDefaultKeypress ('z', cmdK | sh); break;
            case Cmd::undoHistory:    info.setInfo ("Undo History", "Every change in order: click one to go back to it", "Edit", 0); info.addDefaultKeypress ('z', alt); break;
            case Cmd::selectAll:      info.setInfo ("Select All", {}, "Edit", 0); info.addDefaultKeypress ('a', cmdK); break;
            case Cmd::zoomFit:        info.setInfo ("Zoom to Project", {}, "View", 0); info.addDefaultKeypress ('f', sh); break;
            case Cmd::zoomSelection:  info.setInfo ("Zoom to Selection", "The selected clips (or the marquee / loop range) fill the window; again = back", "View", 0); info.addDefaultKeypress ('z', 0); break;
            case Cmd::unsoloAll:      info.setInfo ("Unsolo All Tracks", {}, "Track", 0); info.addDefaultKeypress ('s', cmdK | alt | ctrlX); break;
            case Cmd::unmuteAll:      info.setInfo ("Unmute All Tracks", {}, "Track", 0); info.addDefaultKeypress ('m', cmdK | alt | ctrlX); break;
            case Cmd::selectFollowing: info.setInfo ("Select All Following", "Every clip from the playhead on (on the selected track, or all tracks when none is selected)", "Edit", 0);
                                      info.addDefaultKeypress ('f', alt | sh); break;
            case Cmd::zoomIn:         info.setInfo ("Zoom In", {}, "View", 0); info.addDefaultKeypress ('h', 0); info.addDefaultKeypress (K::rightKey, cmdK); break;
            case Cmd::zoomOut:        info.setInfo ("Zoom Out", {}, "View", 0); info.addDefaultKeypress ('g', 0); info.addDefaultKeypress (K::leftKey, cmdK); break;
            case Cmd::addStretchMarker: info.setInfo ("Add Stretch Marker", "At the mouse on an audio clip (or the playhead on the selected clip): the audio there jumps to the nearest grid line", "Item", 0); info.addDefaultKeypress ('w', ModifierKeys::shiftModifier); break;
            case Cmd::zoomVIn:        info.setInfo ("Zoom In Vertically", "Taller tracks (or taller notes in the piano roll)", "View", 0); info.addDefaultKeypress (K::downKey, cmdK); break;
            case Cmd::zoomVOut:       info.setInfo ("Zoom Out Vertically", "Lower tracks (or smaller notes in the piano roll)", "View", 0); info.addDefaultKeypress (K::upKey, cmdK); break;
            case Cmd::toggleSnap:     info.setInfo ("Snap to Grid", {}, "Options", 0); info.addDefaultKeypress ('j', 0); info.setTicked (arrange.view.snap); break;
            case Cmd::gridHalf:       info.setInfo ("Grid 1/2", {}, "Options", 0); info.addDefaultKeypress ('1', 0); info.setTicked (std::abs (arrange.view.gridBeats - 2.0) < 1e-6); break;
            case Cmd::grid1_4:        info.setInfo ("Grid 1/4", {}, "Options", 0); info.addDefaultKeypress ('2', 0); info.setTicked (std::abs (arrange.view.gridBeats - 1.0) < 1e-6); break;
            case Cmd::grid1_8:        info.setInfo ("Grid 1/8", {}, "Options", 0); info.addDefaultKeypress ('3', 0); info.setTicked (std::abs (arrange.view.gridBeats - 0.5) < 1e-6); break;
            case Cmd::grid1_16:       info.setInfo ("Grid 1/16", {}, "Options", 0); info.addDefaultKeypress ('4', 0); info.setTicked (std::abs (arrange.view.gridBeats - 0.25) < 1e-6); break;
            case Cmd::grid1_32:       info.setInfo ("Grid 1/32", {}, "Options", 0); info.addDefaultKeypress ('5', 0); info.setTicked (std::abs (arrange.view.gridBeats - 0.125) < 1e-6); break;
            case Cmd::gridBar:        info.setInfo ("Grid 1 bar", {}, "Options", 0); info.addDefaultKeypress ('\'', 0); info.setTicked (std::abs (arrange.view.gridBeats - 4.0) < 1e-6); break;
            case Cmd::grid1_64:       info.setInfo ("Grid 1/64", {}, "Options", 0); info.addDefaultKeypress ('6', 0); info.setTicked (std::abs (arrange.view.gridBeats - 0.0625) < 1e-6); break;
            case Cmd::grid1_128:      info.setInfo ("Grid 1/128", {}, "Options", 0); info.addDefaultKeypress ('7', 0); info.setTicked (std::abs (arrange.view.gridBeats - 0.03125) < 1e-6); break;
            case Cmd::toggleTheme:    info.setInfo ("Switch Theme", {}, "View", 0); info.addDefaultKeypress ('t', cmdK | alt); break;
            case Cmd::addMarker:      info.setInfo ("Insert Marker", {}, "Insert", 0); info.addDefaultKeypress ('m', cmdK | alt); break;
            case Cmd::quickActions:   info.setInfo (String (juce::CharPointer_UTF8 ("Quick Actions\xe2\x80\xa6")), {}, "Track", 0); info.addDefaultKeypress ('q', ctrlX); break;
            case Cmd::nextGridLine:   info.setInfo ("Move Cursor to Next Grid Line", {}, "Transport", 0); info.addDefaultKeypress ('=', 0); info.addDefaultKeypress ('+', sh); info.addDefaultKeypress (K::numberPadAdd, 0); break;
            case Cmd::prevGridLine:   info.setInfo ("Move Cursor to Previous Grid Line", {}, "Transport", 0); info.addDefaultKeypress ('-', 0); info.addDefaultKeypress (K::numberPadSubtract, 0); break;
            case Cmd::editInMelodyne: info.setInfo ("Edit in Melodyne (ARA)", {}, "Item", 0); info.addDefaultKeypress ('m', cmdK); break;
            case Cmd::removeMelodyne: info.setInfo ("Remove Melodyne from Clip", {}, "Item", 0); break;
            case Cmd::unlinkMelodyne: info.setInfo ("Unlink Melodyne Copy", "The selected Melodyne clips get their own edits again (a copy of the shared ones)", "Item", 0); break;
            case Cmd::toggleAutoScroll: info.setInfo ("Follow the Playhead", "The view scrolls along while playing", "View", 0); info.addDefaultKeypress ('f', 0); info.setTicked (arrange.view.autoScroll); break;
            case Cmd::collectMedia:   info.setInfo (String (juce::CharPointer_UTF8 ("Collect Media into Project Folder\xe2\x80\xa6")), "Copies every audio file the project uses from elsewhere into its Audio folder", "File", 0); break;
            case Cmd::exportMidi:     info.setInfo (String (juce::CharPointer_UTF8 ("Export MIDI\xe2\x80\xa6")), "The selected MIDI clips (or every MIDI clip) as a standard MIDI file", "File", 0); break;
            case Cmd::saveTrackTemplate: info.setInfo (String (juce::CharPointer_UTF8 ("Save Track as Template\xe2\x80\xa6")), "The selected track with its plugins, sends and settings (no clips)", "Track", 0); break;
            case Cmd::findTrack:      info.setInfo (String (juce::CharPointer_UTF8 ("Find Track\xe2\x80\xa6")), "Type part of a name: the track is selected and shown", "Track", 0); info.addDefaultKeypress ('f', cmdK | alt); break;
            case Cmd::autoFx:         info.setInfo (String (CharPointer_UTF8 ("Auto FX\xe2\x80\xa6")), "Vocal throws on the project's tempo for the selected vocal clip: delays, stutters, reverb, pan, doubles - on FX tracks", "Item", 0); break;
            case Cmd::audioQuantize:  info.setInfo (String (juce::CharPointer_UTF8 ("Audio Quantize\xe2\x80\xa6")), "The selected audio clips' hits onto the grid: stretch or cut, triplets / 6/8 feel, strength, swing, range", "Item", 0); break;
            case Cmd::batchFades:     info.setInfo (String (juce::CharPointer_UTF8 ("Batch Fades\xe2\x80\xa6")), "Fade in / crossfade / fade out for every selected clip at once", "Item", 0);
                                      info.addDefaultKeypress ('f', ModifierKeys::commandModifier | ModifierKeys::shiftModifier); break;
            case Cmd::bounceInPlace:  info.setInfo ("Bounce in Place", "The selected clips (or track) with its plugins become audio on a new track; the original is muted", "Item", 0); info.addDefaultKeypress ('b', cmdK | alt); break;
            case Cmd::toggleFlex:     info.setInfo ("Word Stretch", "Stretch markers on the waveform: click a word on the waveform and drag it onto the beat: only that part stretches", "Item", 0);
                                      info.setTicked (Settings::get().getBoolValue ("flexView", false)); info.addDefaultKeypress ('f', ModifierKeys::commandModifier); break;
            case Cmd::monoMaster:     info.setInfo ("Master Mono", {}, "Options", 0); info.addDefaultKeypress ('m', sh); info.setTicked (MonitorPlugin::mono.load()); break;
            default: break;
        }
        // greyed when there is nothing for them to act on (menus and the toolbar ask here each time they show)
        if (project.hasEdit())
        {
            auto& um = project.getEdit().getUndoManager();
            const bool clipsSelected = ! project.getSelection().getItemsOfType<te::Clip>().isEmpty();
            switch (id)
            {
                case Cmd::undo:          info.setActive (um.canUndo()); break;
                case Cmd::redo:          info.setActive (um.canRedo()); break;
                case Cmd::split:         info.setActive (clipsSelected || project.selectedTrack != nullptr); break;
                case Cmd::muteItem: case Cmd::glue: case Cmd::duplicate: case Cmd::itemProps:
                case Cmd::tempoMatch: case Cmd::externalEdit:
                                         info.setActive (clipsSelected); break;
                case Cmd::editInMelodyne: case Cmd::removeMelodyne: case Cmd::unlinkMelodyne: case Cmd::detectChords: case Cmd::audioQuantize:
                                         info.setActive (! project.getSelection().getItemsOfType<te::WaveAudioClip>().isEmpty()); break;
                default: break;
            }
        }
    }

    bool perform (const InvocationInfo& info) override
    {
        CrashTrail::note ("command: " + commands.getNameOfCommand (info.commandID));
        if (RenderView::busy())             // (2026-11-14, review W1: the project stays as it is while a render runs)
        {
            setStatus ("A render is running - wait until it finishes");
            return true;
        }
        if (info.commandID >= macroBase && info.commandID < macroBase + 1000)
        {
            auto ms = QuickMacros::load();
            auto i = info.commandID - macroBase;
            if (isPositiveAndBelow (i, ms.size())) QuickMacros::run (commands, ms[i]);
            return true;
        }
        if (info.commandID >= extraBase && info.commandID - extraBase < (int) extras.size())
        {
            extras[(size_t) (info.commandID - extraBase)].fn();
            return true;
        }
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        auto selClips = project.getSelection().getItemsOfType<te::Clip>();
        auto setGrid = [this] (double b) { arrange.view.gridBeats = b; setStatus ("Grid " + String (b == 4 ? "1 bar" : "1/" + String (roundToInt (4.0 / b)))); };

        switch (info.commandID)
        {
            case Cmd::newProject:       confirmDiscard ([this] { project.newProject (false); }); break;
            case Cmd::openProject:      confirmDiscard ([this] { openDialog(); }); break;
            case Cmd::save:             doSave(); break;
            case Cmd::saveAs:           saveAsDialog(); break;
            case Cmd::saveNewVersion:   if (project.saveNewVersion()) setStatus ("Saved " + project.getFile().getFileName()); else saveAsDialog(); break;
            case Cmd::saveTemplate:     saveTemplateDialog(); break;
            case Cmd::newFromTemplate:  confirmDiscard ([this] { newFromTemplateMenu(); }); break;
            case Cmd::render:           if (Prefs::flag ("render.saveFirst") && project.hasFile()) project.save(); renderDialog(); break;
            case Cmd::backupNow:        project.backupNow(); setStatus ("Backup saved"); break;
            case Cmd::about:            showInWindow ("About Max Studio", new AboutBox(), this); break;
            case Cmd::shortcutSheet:    showToolWindow ("Keyboard Shortcuts", new ShortcutSheet (commands), this, true, commands.getKeyMappings()); break;
            case Cmd::scrollInPlay:     arrange.setScrollInPlay (! arrange.view.scrollInPlay); setStatus (arrange.view.scrollInPlay ? "Scroll in Play on" : "Scroll in Play off"); break;
            case Cmd::chordPads:        showToolWindow ("Chord Pads", new ChordPad::Keyboard (project), this, true, commands.getKeyMappings()); break;
            case Cmd::trackManager:     showToolWindow ("Track Manager", new TrackManager (project), this, true, commands.getKeyMappings()); break;
            case Cmd::bigClock:         showToolWindow ("Big Clock", new BigClock (project), this, true, commands.getKeyMappings()); break;
            case Cmd::performanceWin:   showToolWindow ("Performance", new PerformanceWindowContent (project), this, true, commands.getKeyMappings()); break;
            case Cmd::settings:         showToolWindow ("Settings", new PrefsUI::SettingsWindow(), this, true, commands.getKeyMappings()); break;
            case Cmd::playStop:         top.togglePlay(); break;
            case Cmd::record:           top.startRecording(); break;
            case Cmd::goStart:          tr.setPosition (te::TimePosition()); break;
            case Cmd::goEnd:            tr.setPosition (te::TimePosition() + songEnd()); break;
            case Cmd::rewindBar:        moveBars (-1); break;
            case Cmd::forwardBar:       moveBars (1); break;
            case Cmd::prevMarker:       goToMarker (-1); break;
            case Cmd::nextMarker:       goToMarker (1); break;
            case Cmd::cutSection:       sectionEdit (true); break;
            case Cmd::copyTime:
            {
                auto r = project.getEdit().getTransport().getLoopRange();
                if (r.getLength().inSeconds() < 0.01) { setStatus ("Set the locators first (the loop range)"); break; }
                copiedTime = r;
                setStatus ("Copied " + String (r.getLength().inSeconds(), 2) + " s of every track (Paste Time puts it in at the playhead)");
                break;
            }
            case Cmd::pasteTime:
            {
                if (copiedTime.getLength().inSeconds() < 0.01) { setStatus ("Copy Time first (the range between the locators)"); break; }
                auto n = pasteTimeRange (copiedTime, project.getEdit().getTransport().getPosition(), "Paste Time");
                setStatus ("Pasted " + String (copiedTime.getLength().inSeconds(), 2) + " s at the playhead (" + String (n) + " clips); what was after it moved right");
                break;
            }
            case Cmd::duplicateTime:
            {
                auto r = project.getEdit().getTransport().getLoopRange();
                if (r.getLength().inSeconds() < 0.01) { setStatus ("Set the locators first (the loop range)"); break; }
                auto n = pasteTimeRange (r, r.getEnd(), "Duplicate Time");
                setStatus ("Duplicated " + String (r.getLength().inSeconds(), 2) + " s of every track after itself (" + String (n) + " clips)");
                break;
            }
            case Cmd::insertSilence:    sectionEdit (false); break;
            case Cmd::toggleLoop:       toggleCycle(); break;
            case Cmd::waveZoomIn:       arrange.view.setWaveScale (arrange.view.waveScale * 1.41421f); arrange.repaintClips(); break;
            case Cmd::waveZoomOut:      arrange.view.setWaveScale (arrange.view.waveScale / 1.41421f); arrange.repaintClips(); break;
            case Cmd::cycleToSelection: cycleToSelection(); break;
            case Cmd::toggleClick:
                e.clickTrackEnabled = ! e.clickTrackEnabled.get();
                if (e.clickTrackEnabled.get()) e.clickTrackRecordingOnly = Prefs::choice ("metronome.when") == 1;
                setStatus (e.clickTrackEnabled.get() ? "Metronome on" : "Metronome off");
                break;
            case Cmd::tapTempo:         top.lcd.tap(); break;
            case Cmd::showMixer:        toggleMixer(); break;
            case Cmd::mixerWindow:      setMixerOwnWindow (mixerOwnWindow == nullptr); break;
            case Cmd::showBrowser:      toggleBrowser(); break;
            case Cmd::showRack:         toggleRack(); break;
            case Cmd::showPiano:        showPianoForSelection(); break;
            case Cmd::loopToMarquee:
                if (arrange.view.hasMarquee())
                {
                    auto& t = project.getEdit().getTransport();
                    t.setLoopRange ({ te::TimePosition::fromSeconds (arrange.view.marqueeStart), te::TimePosition::fromSeconds (arrange.view.marqueeEnd) });
                    t.looping = true;
                }
                break;
            case Cmd::takeVol: case Cmd::takePan: case Cmd::takePitch:
            {
                auto k = info.commandID == Cmd::takeVol ? Take::Kind::vol : info.commandID == Cmd::takePan ? Take::Kind::pan : Take::Kind::pitch;
                if (selClips.isEmpty()) setStatus ("Select one or more clips first");
                for (auto c : selClips) Take::show (*c, Take::shown (*c) == k ? Take::Kind::none : k);
                arrange.repaintClips();
                break;
            }
            case Cmd::toggleMonoStereo:
                if (selClips.size() == 2)
                {
                    // two clips: merge into one stereo clip (first = left, second = right)
                    auto a = dynamic_cast<te::WaveAudioClip*> (selClips[0]), b = dynamic_cast<te::WaveAudioClip*> (selClips[1]);
                    if (a != nullptr && b != nullptr)
                    {
                        e.getUndoManager().beginNewTransaction ("Merge to stereo");
                        auto folder = project.hasFile() ? project.getFile().getParentDirectory().getChildFile ("Audio") : Settings::userDir().getChildFile ("Audio");
                        if (auto nc = Tools::mergeToStereo (*a, *b, folder))
                        {
                            project.getSelection().selectOnly (nc.get());
                            setStatus ("Merged to stereo: " + nc->getName() + " (originals muted)");
                        }
                        arrange.repaintClips();
                        break;
                    }
                }
                for (auto c : selClips)
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                        w->setActiveChannelConfiguration (w->getActiveChannelConfiguration().getNumChannels() == 1 ? te::ChannelConfiguration::stereo()
                                                                                                                   : te::ChannelConfiguration::mono());
                arrange.repaintClips();
                break;
            case Cmd::takeReset:
                for (auto c : selClips)
                    if (auto* l = c->getAutomationCurveList (false))
                        for (int i = (int) l->getItems().size(); --i >= 0;) l->removeCurve (i);
                arrange.repaintClips();
                break;
            case Cmd::nextTake: case Cmd::prevTake:
            {
                int n = 0;
                for (auto c : selClips)
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                        if (w->hasAnyTakes())
                        {
                            auto num = w->getNumTakes (true);
                            if (num < 2) continue;
                            auto cur = TrackHelpers::currentTake (*w);
                            TrackHelpers::selectTake (*w, (cur + (info.commandID == Cmd::nextTake ? 1 : num - 1)) % num);
                            ++n;
                        }
                setStatus (n > 0 ? String ("Take changed") : String ("Select a clip with takes (loop-record to create them)"));
                arrange.repaintClips();
                break;
            }
            case Cmd::explodeTakes:
                for (auto c : selClips)
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                        if (w->hasAnyTakes()) w->unpackTakes (true);
                break;
            case Cmd::actionList:       showInWindow ("Action List", new ActionList (commands, importTable()), this, true); break;
            case Cmd::mouseActions:     showToolWindow ("Mouse Actions", new MouseActions::View(), this, true, commands.getKeyMappings()); break;
            case Cmd::showRouting:      showToolWindow ("Routing", new RoutingMatrix (project), this, true, commands.getKeyMappings()); break;
            case Cmd::toggleTempoTrack: arrange.setShowTempo (! (arrange.showTempo && GlobalLanes::isOpen())); break;
            case Cmd::trackColour:      arrange.showColourPaletteForSelected(); break;
            case Cmd::closePluginWindows: closeTopPluginWindow(); break;
            case Cmd::copy:             copySelection(); break;
            case Cmd::editInMelodyne:   editInMelodyne(); break;
            case Cmd::nextGridLine:     moveToGridLine (1); break;
            case Cmd::quickActions:     showQuickActions(); break;
            case Cmd::prevGridLine:     moveToGridLine (-1); break;
            case Cmd::removeMelodyne:   removeMelodyne(); break;
            case Cmd::unlinkMelodyne:
            {
                int n = 0;
                e.getUndoManager().beginNewTransaction ("Unlink Melodyne Copy");
                for (auto c : selClips) if (auto acb = dynamic_cast<te::AudioClipBase*> (c); acb != nullptr && acb->isUsingARA() && TrackHelpers::isLinkedARACopy (*c)) { TrackHelpers::unlinkARACopy (*c); ++n; }
                setStatus (n > 0 ? "Unlinked " + String (n) + " Melodyne clip(s): their edits are their own now" : String ("No linked Melodyne clip selected"));
                break;
            }
            case Cmd::importFromProject:
                showInWindow ("Import from Project", new ImportProjectPanel (project, [this] (const String& m) { setStatus (m); }), this, true);
                break;
            case Cmd::paste:            pasteClipboard(); break;
            case Cmd::cut:              cutSelection(); break;
            case Cmd::toggleArranger:   arrange.setShowArranger (! (arrange.showArranger && GlobalLanes::isOpen())); break;
            case Cmd::toggleGlobal:     arrange.toggleGlobal(); commands.commandStatusChanged(); break;
            case Cmd::rippleCycle:
            {
                auto m = (rippleMode() + 1) % 3;
                Settings::get().setValue ("rippleMode", m);
                const char* n[] = { "Ripple edit off", "Ripple edit: per track", "Ripple edit: all tracks" };
                setStatus (n[m]);
                arrange.repaint();
                break;
            }
            case Cmd::openSlot1: case Cmd::openSlot2: case Cmd::openSlot3: case Cmd::openSlot4: case Cmd::openSlot5:
            case Cmd::openSlot6: case Cmd::openSlot7: case Cmd::openSlot8: case Cmd::openSlot9: case Cmd::openSlot10:
                toggleSlotWindow (info.commandID - Cmd::openSlot1 + 1);
                break;
            case Cmd::automateLastTouched:
            {
                auto p = lastTouched.get();
                auto* t = p != nullptr ? p->getTrack() : nullptr;
                if (p == nullptr || t == nullptr) { setStatus ("Move a plugin knob first, then press F9"); break; }
                t->state.setProperty (Automation::paramID, Automation::keyFor (*p), nullptr);
                Automation::setShown (*t, true);
                project.selectTrack (t);
                arrange.view.changed();
                setStatus ("Automation lane: " + t->getName() + String (juce::CharPointer_UTF8 (" \xe2\x80\xba ")) + Automation::displayName (*p));
                break;
            }
            case Cmd::toggleAutomation:
                if (auto t = project.selectedTrack) { Automation::setShown (*t, ! Automation::isShown (*t)); arrange.view.changed(); }
                break;
            case Cmd::toggleInspector:  inspectorVisible = ! inspectorVisible; resized(); break;
            case Cmd::toggleLibrary:    toggleBrowser(); break;
            case Cmd::toggleQuickHelp:
                Prefs::S().set ("tooltips.show", tooltips == nullptr);      // (the setting's listener makes / removes the window)
                break;
            case Cmd::toggleToolbar:    toolbarVisible = ! toolbarVisible; toolbar->setVisible (toolbarVisible); resized(); break;
            case Cmd::toggleSmart:      smartVisible = ! smartVisible; smart.setVisible (smartVisible); if (smartVisible) smart.refresh(); resized(); break;
            case Cmd::showEditors:
            {
                bool pattern = false;
                for (auto c : project.getSelection().getItemsOfType<te::Clip>()) pattern = c->state.hasProperty (IDs::patternId);
                if (pattern) { for (auto c : project.getSelection().getItemsOfType<te::Clip>()) openClip (*c); }
                else showPianoForSelection();
                break;
            }
            case Cmd::showArrange:      if (rackVisible) toggleRack(); if (mixerVisible) toggleMixer(); break;
            case Cmd::quickFx:          showQuickFx(); break;
            case Cmd::addTrack:         showAddTrack (&top); break;
            case Cmd::addAudioTrack:    addTrack (false); break;
            case Cmd::addMidiTrack:     addTrack (true); break;
            case Cmd::deleteTracks:
                if (auto t = project.selectedTrack) { project.selectTrack (nullptr); e.deleteTrack (t.get()); }
                break;
            case Cmd::toggleMaster:
                Prefs::S().set ("masterVisible", ! masterVisible);         // (the listener shows / hides it)
                break;
            // (290) moving between items and growing the selection as in the Finder (FinderSel, Arrange.h)
            case Cmd::prevClip: case Cmd::nextClip:
            case Cmd::extendLeft: case Cmd::extendRight:
            {
                const int dir = info.commandID == Cmd::nextClip || info.commandID == Cmd::extendRight ? 1 : -1;
                const bool extend = info.commandID == Cmd::extendLeft || info.commandID == Cmd::extendRight;
                if (selClips.isEmpty()) { stepClip (dir); break; }       // nothing selected: the clip at the playhead on the selected track
                if (auto* c = FinderSel::stepClips (project, arrange.view, dir, 0, extend)) revealClip (*c);
                break;
            }
            case Cmd::prevTrack: case Cmd::nextTrack:
            case Cmd::clipTrackUp: case Cmd::clipTrackDown:
            {
                const int dir = info.commandID == Cmd::clipTrackDown ? 1 : -1;
                Array<te::Clip::Ptr> cl; for (auto c : selClips) cl.add (c);
                if (cl.isEmpty()) { setStatus ("Select clips first"); break; }
                // all or nothing: every clip needs an audio track in that direction
                {
                    auto all = te::getAllTracks (e);
                    for (auto& c : cl)
                    {
                        auto* to = arrange.landingTrack (c->getTrack(), dir);
                        const int a = all.indexOf (c->getTrack()), b = to != nullptr ? all.indexOf (to) : -1;
                        if (to == nullptr || b < 0 || (dir < 0 ? b >= a : b <= a)) { setStatus (dir < 0 ? "No track above" : "No track below"); return true; }
                    }
                }
                e.getUndoManager().beginNewTransaction (dir < 0 ? "Clips to track above" : "Clips to track below");
                for (auto& c : cl) TrackHelpers::captureARAForCopy (*c);     // Melodyne edits travel with the clip
                arrange.moveClipsByTracks (cl, dir);
                if (auto first = cl.getFirst()) if (auto* t = first->getTrack()) arrange.scrollToTrack (t);
                break;
            }
            case Cmd::extendUp: case Cmd::extendDown:
            {
                const int dir = info.commandID == Cmd::nextTrack || info.commandID == Cmd::extendDown ? 1 : -1;
                const bool extend = info.commandID == Cmd::extendUp || info.commandID == Cmd::extendDown;
                // clips selected: to the clip on the track above / below (the one nearest in time); else the tracks
                if (! selClips.isEmpty()) { if (auto* c = FinderSel::stepClips (project, arrange.view, 0, dir, extend)) revealClip (*c); break; }
                if (auto* t = FinderSel::stepTracks (project, arrange.view, dir, extend)) arrange.scrollToTrack (t);
                break;
            }
            case Cmd::muteTrack:        if (auto t = project.selectedTrack) t->setMute (! t->isMuted (false)); break;
            case Cmd::soloTrack:        if (auto t = project.selectedTrack) t->setSolo (! t->isSolo (false)); break;
            case Cmd::split:
            {
                auto pos = tr.getPosition();
                Array<te::Clip*> targets;
                for (auto c : selClips) targets.add (c);
                if (targets.isEmpty())
                    if (auto ct = dynamic_cast<te::ClipTrack*> (project.selectedTrack.get()))
                        for (auto c : ct->getClips()) if (c->getPosition().time.contains (pos)) targets.add (c);
                if (! targets.isEmpty()) { e.getUndoManager().beginNewTransaction ("Split"); SplitHold::begin (e); }   // (review C5: its own undo step)
                for (auto c : targets)
                    if (auto ct = dynamic_cast<te::ClipTrack*> (c->getTrack()))
                        if (c->getPosition().time.contains (pos)) ct->splitClip (*c, pos);
                break;
            }
            case Cmd::deleteItems:
                if (arrange.view.hasMarquee()) deleteMarqueeRange();
                else deleteClipsRippling (selClips);
                break;
            case Cmd::muteItem:         e.getUndoManager().beginNewTransaction ("Mute Item"); for (auto c : selClips) c->setMuted (! c->isMuted()); break;
            case Cmd::glue:             MessageManager::callAsync ([this] { glueSelected(); }); break;
            case Cmd::duplicate:
            {
                // ⌘D: the copy starts on the next bar line after the selection, even if the clip
                // ends before the bar (a 1-bar loop trimmed short keeps landing on the downbeat).
                // The copies get selected, so pressing ⌘D again keeps going.
                if (selClips.isEmpty()) break;
                auto& ts = e.tempoSequence;
                double startB = 1.0e12, endB = 0;
                for (auto c : selClips)
                {
                    startB = jmin (startB, ts.toBeats (c->getPosition().getStart()).inBeats());
                    endB = jmax (endB, ts.toBeats (c->getPosition().getEnd()).inBeats());
                }
                // the bar where the selection starts (not the song's first time signature)
                auto& sig = ts.getTimeSigAt (ts.toTime (te::BeatPosition::fromBeats (startB)));
                auto bpb = (double) jmax (1, sig.numerator.get());   // (review Q2: engine beats are the denominator's note)
                auto len = endB - startB;
                // whole bars; shorter than a bar -> the next half / quarter bar that fits
                double step = std::ceil (len / bpb - 1.0e-6) * bpb;
                if (len < bpb)
                    for (double f : { 0.25, 0.5, 1.0 })
                        if (len <= bpb * f + 1.0e-6) { step = bpb * f; break; }
                if (step <= 0) step = bpb;
                e.getUndoManager().beginNewTransaction ("Duplicate");
                Array<te::Clip*> copies;
                for (auto c : selClips)
                {
                    TrackHelpers::captureARAForCopy (*c);          // the copy keeps the Melodyne edits
                    auto copy = te::duplicateClip (*c);
                    TrackHelpers::clearARACapture (*c);
                    if (copy != nullptr)
                    {
                        auto b = ts.toBeats (c->getPosition().getStart()).inBeats() + step;
                        copy->setStart (ts.toTime (te::BeatPosition::fromBeats (b)), false, true);
                        copies.add (copy.get());
                    }
                }
                auto& sel = project.getSelection();
                sel.deselectAll();
                for (auto* c : copies) sel.addToSelection (c);
                arrange.repaintClips();
                break;
            }
            case Cmd::itemProps:        if (! selClips.isEmpty()) showClipProps (*selClips.getFirst()); break;
            case Cmd::tempoMatch:       tempoMatch(); break;
            case Cmd::externalEdit:     if (! selClips.isEmpty()) openClip (*selClips.getFirst()); break;
            case Cmd::undo:             e.getUndoManager().undo(); break;
            case Cmd::redo:             e.getUndoManager().redo(); break;
            case Cmd::undoHistory:      UndoHistoryWindow::toggle (project, this); break;
            case Cmd::selectAll:
                project.getSelection().deselectAll();
                for (auto t : te::getAudioTracks (e)) for (auto c : t->getClips()) project.getSelection().addToSelection (c);
                break;
            case Cmd::zoomFit:          arrange.zoomToFit(); break;
            case Cmd::zoomSelection:    zoomToSelection(); break;
            case Cmd::unsoloAll:
            case Cmd::unmuteAll:
            {
                e.getUndoManager().beginNewTransaction (info.commandID == Cmd::unsoloAll ? "Unsolo All" : "Unmute All");
                int n = 0;
                for (auto t : te::getAudioTracks (e))
                {
                    if (info.commandID == Cmd::unsoloAll && t->isSolo (false)) { t->setSolo (false); ++n; }
                    if (info.commandID == Cmd::unmuteAll && t->isMuted (false)) { t->setMute (false); ++n; }
                }
                setStatus (String (n) + (info.commandID == Cmd::unsoloAll ? " track(s) unsoloed" : " track(s) unmuted"));
                break;
            }
            case Cmd::selectFollowing:
            {
                auto from = tr.getPosition().inSeconds() - 0.0005;
                project.getSelection().deselectAll();
                for (auto t : te::getAudioTracks (e))
                    if (project.selectedTrack == nullptr || t == project.selectedTrack.get())
                        for (auto c : t->getClips())
                            if (c->getPosition().getStart().inSeconds() >= from) project.getSelection().addToSelection (c);
                break;
            }
            case Cmd::zoomIn:           if (pianoHasFocus()) piano.zoomBy (1.25, 1.0); else arrange.zoomAroundPlayhead (1.25); break;
            case Cmd::zoomOut:          if (pianoHasFocus()) piano.zoomBy (1.0 / 1.25, 1.0); else arrange.zoomAroundPlayhead (1.0 / 1.25); break;
            case Cmd::addStretchMarker: arrange.addStretchMarkerAtMouse(); break;
            case Cmd::zoomVIn:          if (pianoHasFocus()) piano.zoomBy (1.0, 1.2); else arrange.zoomTracks (1.2); break;
            case Cmd::zoomVOut:         if (pianoHasFocus()) piano.zoomBy (1.0, 1.0 / 1.2); else arrange.zoomTracks (1.0 / 1.2); break;
            case Cmd::toggleSnap:       Prefs::S().set ("edit.snap", ! arrange.view.snap); setStatus (arrange.view.snap ? "Snap on" : "Snap off"); break;
            case Cmd::gridHalf:         setGrid (2.0); break;
            case Cmd::grid1_4:          setGrid (1.0); break;
            case Cmd::grid1_8:          setGrid (0.5); break;
            case Cmd::grid1_16:         setGrid (0.25); break;
            case Cmd::grid1_32:         setGrid (0.125); break;
            case Cmd::gridBar:          setGrid (4.0); break;
            case Cmd::grid1_64:         setGrid (0.0625); break;
            case Cmd::grid1_128:        setGrid (0.03125); break;
            case Cmd::toggleTheme:
            {
                // Max 2026 -> Studio Grey -> Dark -> Max 2026
                auto cur = ThemeManager::get().getMode();
                auto next = cur == ThemeManager::Mode::dark ? ThemeManager::Mode::logic : ThemeManager::Mode::dark;
                ThemeManager::get().setMode (next);
                Prefs::S().set ("theme2", (int) next);
                break;
            }
            case Cmd::addMarker:
            {
                auto& mm = e.getMarkerManager();
                auto m = mm.createMarker (-1, tr.getPosition(), {}, nullptr);
                if (m) m->setName ("Marker " + String (mm.getMarkers().size()));
                break;
            }
            case Cmd::toggleFlex:
            {
                auto on = ! Settings::get().getBoolValue ("flexView", false);
                Prefs::S().set ("flexView", on);
                setStatus (on ? "Word Stretch on: click a word in the waveform and drag it onto the beat (Shift = off the grid, double-click a marker = remove)" : "Word Stretch off");
                arrange.repaintClips();
                arrange.syncFlexButton();
                commands.commandStatusChanged();
                break;
            }
            case Cmd::exportMidi:       exportMidi(); break;
            case Cmd::collectMedia:     { auto n = collectMedia(); setStatus (n < 0 ? String ("Save the project first, then collect its media") : String (n) + " audio files copied into the project's Audio folder"); break; }
            case Cmd::saveTrackTemplate: saveTrackTemplate(); break;
            case Cmd::findTrack:        findTrack(); break;
            case Cmd::bounceInPlace:    bounceInPlace(); break;
            case Cmd::audioQuantize:
            {
                Array<te::WaveAudioClip*> sel;
                for (auto c : project.getSelection().getItemsOfType<te::WaveAudioClip>()) sel.add (c);
                if (sel.isEmpty()) { setStatus ("Select the audio clips to quantize first"); break; }
                Tools::QuantizeRange r;
                if (arrange.view.hasMarquee()) { r.from = arrange.view.marqueeStart; r.to = arrange.view.marqueeEnd; }
                auto* d = new AudioQuantize::Dialog (project, sel, r);
                d->onDone = [this] (int n) { arrange.repaintClips(); setStatus ("Audio quantize: " + String (n) + " hit" + (n == 1 ? "" : "s") + " moved (Cmd+Z undoes it)"); };
                showInWindow ("Audio Quantize", d, this, false);
                break;
            }
            case Cmd::batchFades:
            {
                Array<te::AudioClipBase*> sel;
                for (auto c : project.getSelection().getItemsOfType<te::AudioClipBase>()) sel.add (c);
                if (sel.isEmpty()) { setStatus ("Select the clips to fade first"); break; }
                auto* d = new BatchFades::Dialog (project, sel);
                d->onDone = [this] (int n) { arrange.repaintClips(); setStatus ("Batch fades: " + String (n) + " fade" + (n == 1 ? "" : "s") + " (Cmd+Z undoes them)"); };
                showInWindow ("Batch Fades", d, this, false);
                break;
            }
            case Cmd::autoFx:           autoFx(); break;
            case Cmd::maxAI:            toggleMaxAI(); break;
            case Cmd::toggleAutoScroll: Prefs::S().set ("view.follow", ! arrange.view.autoScroll); setStatus (arrange.view.autoScroll ? "Follow playhead on" : "Follow playhead off"); break;
            case Cmd::clipGainUp:     clipGain (1.0f, false); break;
            case Cmd::slipLeft:       slipContents (-1); break;
            case Cmd::slipRight:      slipContents (1); break;
            case Cmd::clipGainDown:   clipGain (-1.0f, false); break;
            case Cmd::clipGainReset:  clipGain (0.0f, true); break;
            case Cmd::clipPitchUp:    clipPitch (1, false); break;
            case Cmd::clipPitchDown:  clipPitch (-1, false); break;
            case Cmd::clipOctaveUp:   clipPitch (12, false); break;
            case Cmd::clipOctaveDown: clipPitch (-12, false); break;
            case Cmd::clipPitchReset: clipPitch (0, true); break;
            case Cmd::toggleChordTrack: arrange.setShowChords (! (arrange.showChords && GlobalLanes::isOpen())); break;
            case Cmd::detectChords:     detectChords(); break;
            case Cmd::nextTransient:    tabToTransient (true); break;
            case Cmd::prevTransient:    tabToTransient (false); break;
            case Cmd::toggleSmartTool:
            {
                auto on = ! Settings::get().getBoolValue ("smartTool", true);
                Settings::get().setValue ("smartTool", on);
                setStatus (on ? "Smart Tool on: top corners fade, upper half selects, lower half moves, bottom edges crossfade"
                              : "Smart Tool off");
                commands.commandStatusChanged();
                break;
            }
            case Cmd::monoMaster:       MonitorPlugin::mono = ! MonitorPlugin::mono.load(); setStatus (MonitorPlugin::mono ? "Master MONO (monitoring only)" : "Master stereo"); break;
            default: return false;
        }
        return true;
    }

    //==============================================================================
    // MenuBarModel — File, Edit, View, Insert, Item, Track, Options, Actions, Window, Help
    StringArray getMenuBarNames() override
    {
        // the last entry shows the audio sample rate ([48 kHz]); its menu switches it
        // Logic Pro's menu bar (the sample rate at the end switches the audio rate)
        return { "File", "Edit", "Track", "Navigate", "Record", "Mix", "View", "Window", "Help", sampleRateTitle() };
    }

    String sampleRateTitle() const
    {
        auto sr = project.engine.getDeviceManager().getSampleRate();
        if (sr <= 0) return "[no audio]";
        auto k = sr / 1000.0;
        return "[" + (std::abs (k - std::round (k)) < 0.01 ? String ((int) std::round (k)) : String (k, 1)) + " kHz]";
    }

    PopupMenu sampleRateMenu()
    {
        PopupMenu m;
        auto& dm = project.engine.getDeviceManager().deviceManager;
        auto* dev = dm.getCurrentAudioDevice();
        if (dev == nullptr) { m.addItem ("No audio device", false, false, [] {}); return m; }
        m.addSectionHeader (dev->getName());
        auto cur = dev->getCurrentSampleRate();
        for (auto r : dev->getAvailableSampleRates())
            m.addItem (String (r / 1000.0, 1) + " kHz", true, std::abs (r - cur) < 1.0, [this, r]
            {
                auto& adm = project.engine.getDeviceManager().deviceManager;
                auto setup = adm.getAudioDeviceSetup();
                setup.sampleRate = r;
                adm.setAudioDeviceSetup (setup, true);
                menuItemsChanged();
            });
        m.addSeparator();
        m.addItem (String (juce::CharPointer_UTF8 ("Audio settings\xe2\x80\xa6")), [this] { commands.invokeDirectly (Cmd::settings, true); });
        return m;
    }

    // the menus, in Logic's order; their content comes from the earlier menus (legacyMenu) plus the commands
    // Logic keeps under Navigate / Record / Mix
    PopupMenu getMenuForIndex (int index, const String&) override
    {
        PopupMenu m;
        auto add = [&] (int id) { m.addCommandItem (&commands, id); };
        switch (index)
        {
            case 0: return legacyMenu (0);                                   // File
            case 1:                                                          // Edit (+ region functions)
                m = legacyMenu (1);
                m.addSeparator();
                m.addSubMenu ("Region", legacyMenu (4));
                return m;
            case 2:                                                          // Track
                m = legacyMenu (3);
                m.addSeparator();
                {
                    auto src = legacyMenu (5);
                    for (PopupMenu::MenuItemIterator it (src); it.next();) m.addItem (it.getItem());
                }
                return m;
            case 3:                                                          // Navigate
                add (Cmd::goStart); add (Cmd::goEnd); add (Cmd::rewindBar); add (Cmd::forwardBar);
                m.addSeparator(); add (Cmd::prevMarker); add (Cmd::nextMarker); add (Cmd::addMarker);
                m.addSeparator(); add (Cmd::toggleLoop); add (Cmd::loopToMarquee); add (Cmd::cycleToSelection);
                m.addSeparator(); add (Cmd::prevTrack); add (Cmd::nextTrack); add (Cmd::prevClip); add (Cmd::nextClip); add (Cmd::extendLeft); add (Cmd::extendRight); add (Cmd::extendUp); add (Cmd::extendDown);
                add (Cmd::prevTransient); add (Cmd::nextTransient);
                return m;
            case 4:                                                          // Record
            {
                add (Cmd::record); add (Cmd::playStop); m.addSeparator();
                add (Cmd::toggleLoop); add (Cmd::toggleClick);
                auto& e = project.getEdit();
                PopupMenu ci;
                auto cur = e.getCountInMode();
                auto c = [&] (const String& n, te::Edit::CountIn v) { ci.addItem (n, true, cur == v, [this, v] { project.getEdit().setCountInMode (v); }); };
                c ("None", te::Edit::CountIn::none); c ("1 beat", te::Edit::CountIn::oneBeat); c ("2 beats", te::Edit::CountIn::twoBeat);
                c ("1 bar", te::Edit::CountIn::oneBar); c ("2 bars", te::Edit::CountIn::twoBar);
                m.addItem ("Punch In / Out (record only inside the cycle)", true, e.recordingPunchInOut.get(), [this] { auto& ed = project.getEdit(); ed.recordingPunchInOut = ! ed.recordingPunchInOut.get(); });
                {
                    const char* cn[] = { "None", "1 bar", "2 bars", "1 beat", "2 beats" };
                    const int ix = cur == te::Edit::CountIn::oneBar ? 1 : cur == te::Edit::CountIn::twoBar ? 2 : cur == te::Edit::CountIn::oneBeat ? 3 : cur == te::Edit::CountIn::twoBeat ? 4 : 0;
                    m.addSubMenu (String ("Count-in:  ") + cn[ix], ci);
                }
                PopupMenu pr;
                auto preRoll = (int) e.state.getProperty ("maxPreRoll", 0);
                for (int bars : { 0, 1, 2, 4 })
                    pr.addItem (bars == 0 ? String ("Off") : String (bars) + (bars == 1 ? " bar" : " bars"), true, preRoll == bars,
                                [this, bars] { project.getEdit().state.setProperty ("maxPreRoll", bars, nullptr); });
                m.addSubMenu ("Pre-roll:  " + (preRoll == 0 ? String ("Off") : String (preRoll) + (preRoll == 1 ? " bar" : " bars")), pr);
                m.addSeparator();
                add (Cmd::tapTempo);
                m.addItem ("Capture MIDI (keep what was just played)", [this] { captureMidi(); });
                add (Cmd::nextTake); add (Cmd::prevTake); add (Cmd::explodeTakes);
                m.addItem (String (juce::CharPointer_UTF8 ("Comp takes\xe2\x80\xa6")), [this] { showCompEditor(); });
                return m;
            }
            case 5:                                                          // Mix
            {
                add (Cmd::showMixer); add (Cmd::quickFx); add (Cmd::showRouting); add (Cmd::monoMaster);
                m.addSeparator(); add (Cmd::toggleAutomation); add (Cmd::automateLastTouched);
                m.addSeparator(); add (Cmd::bounceInPlace); add (Cmd::render);
                return m;
            }
            case 6:                                                          // View (design/menu_ticks.png, 2026-11-09)
            {
                // every on / off item is named after the thing itself and carries a tick; choices show their value
                auto pref = [&] (const char* key, const String& name)
                {
                    const bool on = Prefs::flag (key);
                    m.addItem (name, true, on, [key, on] { Prefs::S().set (key, ! on); });
                };
                m.addSectionHeader ("Show");
                add (Cmd::toggleLibrary); add (Cmd::toggleInspector); add (Cmd::toggleMaster); add (Cmd::toggleToolbar); add (Cmd::toggleSmart); add (Cmd::toggleAutomation);
                m.addSectionHeader ("Global tracks");
                add (Cmd::toggleGlobal); add (Cmd::toggleTempoTrack); add (Cmd::toggleChordTrack); add (Cmd::toggleArranger);
                m.addSectionHeader ("Playhead");
                add (Cmd::toggleAutoScroll); add (Cmd::scrollInPlay);
                pref ("edit.clickLocates", "Clicking in the Arrange Moves It");
                pref ("returnOnStop", "Return to Start on Stop");
                pref ("playback.scrub", "Hear Audio While Dragging It");
                m.addSectionHeader ("Editing");
                add (Cmd::toggleSnap);
                {
                    PopupMenu gm;
                    for (auto id : { (int) Cmd::gridBar, (int) Cmd::gridHalf, (int) Cmd::grid1_4, (int) Cmd::grid1_8, (int) Cmd::grid1_16, (int) Cmd::grid1_32, (int) Cmd::grid1_64, (int) Cmd::grid1_128 })
                        gm.addCommandItem (&commands, id);
                    m.addSubMenu ("Grid:  " + LCDDisplay::gridName (arrange.view.gridBeats), gm);
                }
                add (Cmd::toggleSmartTool); add (Cmd::toggleFlex);
                m.addSeparator();
                {
                    PopupMenu z;
                    for (auto id : { (int) Cmd::zoomFit, (int) Cmd::zoomSelection, (int) Cmd::zoomIn, (int) Cmd::zoomOut, (int) Cmd::zoomVIn, (int) Cmd::zoomVOut })
                        z.addCommandItem (&commands, id);
                    m.addSubMenu ("Zoom", z);
                }
                {
                    PopupMenu th;
                    const int cur = Prefs::choice ("theme2");
                    const char* names[] = { "Match System", "Dark", "Studio Grey" };
                    for (int i = 0; i < 3; ++i) th.addItem (names[i], true, cur == i, [i] { Prefs::S().set ("theme2", i); });
                    m.addSubMenu (String ("Theme:  ") + names[jlimit (0, 2, cur)], th);
                }
                m.addSeparator();
                m.addSubMenu ("More options", legacyMenu (6));
                return m;
            }
            case 7:                                                          // Window
                m = legacyMenu (8);
                m.addSeparator();
                {
                    // from the old Actions menu: the action list and Key Shortcuts (the transport is under Navigate / Record)
                    auto src = legacyMenu (7);
                    for (PopupMenu::MenuItemIterator it (src); it.next();)
                        if (it.getItem().commandManager == nullptr || it.getItem().itemID == Cmd::actionList) m.addItem (it.getItem());
                }
                add (Cmd::settings);
                return m;
            case 8: return legacyMenu (9);                                   // Help
            case 9: return sampleRateMenu();
            default: break;
        }
        return m;
    }

    PopupMenu legacyMenu (int index)
    {
        bool anyAudio = false;
        PopupMenu m;
        auto add = [&] (int id) { m.addCommandItem (&commands, id); };
        switch (index)
        {
            case 0:
            {
                add (Cmd::newProject); add (Cmd::newFromTemplate); add (Cmd::openProject);
                m.addItem (String (juce::CharPointer_UTF8 ("Startup Window\xe2\x80\xa6")), [this] { if (showStartup) showStartup(); });
                PopupMenu recent;
                for (auto& f : project.getRecent())
                    recent.addItem (File (f).getFileNameWithoutExtension(), [this, f] { confirmDiscard ([this, f] { project.openProject (File (f)); }); });
                m.addSubMenu ("Open Recent", recent);
                m.addSeparator();
                add (Cmd::save); add (Cmd::saveAs); add (Cmd::saveNewVersion); add (Cmd::saveTemplate); add (Cmd::exportMidi); add (Cmd::collectMedia);
                m.addItem (String (juce::CharPointer_UTF8 ("Clean Unused Audio\xe2\x80\xa6")), project.hasFile(), false, [this] { cleanUnusedAudio(); });
                {
                    // the versions saved with Save New Version (name-v02, -v03...), newest first
                    PopupMenu vers;
                    if (project.hasFile())
                    {
                        auto f = project.getFile();
                        auto base = f.getFileNameWithoutExtension();
                        if (auto m2 = base.fromLastOccurrenceOf ("-v", false, false); m2.isNotEmpty() && m2.containsOnly ("0123456789"))
                            base = base.upToLastOccurrenceOf ("-v", false, false);
                        Array<File> list;
                        for (auto x : f.getParentDirectory().findChildFiles (File::findFiles, false, "*.maxs"))
                        {
                            auto n = x.getFileNameWithoutExtension();
                            if (n == base || (n.startsWith (base + "-v") && n.fromLastOccurrenceOf ("-v", false, false).containsOnly ("0123456789"))) list.add (x);
                        }
                        struct ByDate { int compareElements (const File& a, const File& b) const { return a.getLastModificationTime() > b.getLastModificationTime() ? -1 : 1; } } cmp;
                        list.sort (cmp);
                        for (auto& x : list)
                            vers.addItem (x.getFileNameWithoutExtension() + "   " + x.getLastModificationTime().formatted ("%d.%m.%Y %H:%M"), x != f, x == f,
                                          [this, x] { confirmDiscard ([this, x] { project.openProject (x); }); });
                    }
                    m.addSubMenu ("Versions", vers, vers.getNumItems() > 0);
                }
                m.addSeparator();
                add (Cmd::importFromProject); m.addSeparator();
                add (Cmd::render); add (Cmd::backupNow);
                m.addItem ("Add to Render Queue (whole song)", project.hasFile(), false, [this] { project.save(); project.waitForWrites(); RenderQueue::add (project.getFile(), false); setStatus ("Added to render queue"); });
                m.addItem ("Add to Render Queue (cycle range)", project.hasFile(), false, [this] { project.save(); project.waitForWrites(); RenderQueue::add (project.getFile(), true); setStatus ("Added to render queue"); });
                m.addItem (String (juce::CharPointer_UTF8 ("Render Queue\xe2\x80\xa6")), [this] { showToolWindow ("Render Queue", new RenderQueue (project), this, true, commands.getKeyMappings()); });
                {
                    // restore an earlier version from this project's Backups folder (newest first)
                    PopupMenu backups;
                    auto files = project.backupDirForProject().findChildFiles (File::findFiles, false, "*.maxs");
                    std::sort (files.begin(), files.end(), [] (const File& x, const File& y) { return x.getLastModificationTime() > y.getLastModificationTime(); });
                    int n = 0;
                    for (auto& f : files)
                    {
                        if (++n > 30) break;
                        backups.addItem (f.getLastModificationTime().formatted ("%d.%m.%Y  %H:%M:%S") + "   " + f.getFileNameWithoutExtension().upToFirstOccurrenceOf ("_", false, false),
                                         [this, f] { confirmDiscard ([this, f] { project.restoreBackup (f); setStatus ("Restored backup " + f.getFileName() + " (save to keep it)"); }); });
                    }
                    if (files.isEmpty()) backups.addItem ("No backups yet", false, false, [] {});
                    backups.addSeparator();
                    backups.addItem (String (juce::CharPointer_UTF8 ("Show backups folder\xe2\x80\xa6")), [this] { project.backupDirForProject().revealToUser(); });
                    m.addSubMenu ("Restore from backup", backups);
                }
                m.addItem (String (juce::CharPointer_UTF8 ("Open in Safe Mode (plugins off)\xe2\x80\xa6")), [this] { openSafeDialog(); });
                {
                    PopupMenu pd;
                    pd.addItem (String (juce::CharPointer_UTF8 ("Write plugin diagnostics report\xe2\x80\xa6")), [this] { BridgeSupport::writeDiagnostics (project.engine).revealToUser(); });
                    pd.addItem ("Show Max Bridge log", [] { BridgeSupport::logFile().revealToUser(); });
                    auto bl = BridgeSupport::blacklist();
                    PopupMenu blm;
                    for (auto& path : bl) blm.addItem ("Allow again: " + File (path).getFileName(), [path] { BridgeSupport::removeFromBlacklist (path); });
                    if (bl.isEmpty()) blm.addItem ("(none)", false, false, [] {});
                    pd.addSubMenu ("Blocked plugins (crashed while scanning)", blm);
                    m.addSubMenu ("Plugin diagnostics", pd);
                }
               #if ! JUCE_MAC
                // (the Mac has Quit in the application menu; elsewhere it belongs at the end of File)
                m.addSeparator();
                m.addItem ("Quit", [] { JUCEApplication::getInstance()->systemRequestedQuit(); });
               #endif
                break;
            }
            case 1: add (Cmd::undo); add (Cmd::redo); add (Cmd::undoHistory); m.addSeparator(); add (Cmd::cut); add (Cmd::copy); add (Cmd::paste); m.addSeparator(); add (Cmd::selectAll); add (Cmd::selectFollowing); add (Cmd::loopToMarquee); add (Cmd::cycleToSelection); add (Cmd::cutSection); add (Cmd::insertSilence); add (Cmd::copyTime); add (Cmd::pasteTime); add (Cmd::duplicateTime); add (Cmd::split); add (Cmd::duplicate); add (Cmd::deleteItems); m.addSeparator(); add (Cmd::toggleMonoStereo);
                    {
                        PopupMenu rp;
                        auto cur = rippleMode();
                        const char* n[] = { "Off", "Per track", "All tracks" };
                        for (int i = 0; i < 3; ++i) rp.addItem (n[i], true, cur == i, [this, i] { Settings::get().setValue ("rippleMode", i); arrange.repaint(); });
                        m.addSubMenu (String ("Ripple Edit:  ") + n[jlimit (0, 2, cur)], rp);
                    }
                    break;
            case 2: add (Cmd::toggleFlex); m.addSeparator(); add (Cmd::toggleLibrary); add (Cmd::toggleInspector); add (Cmd::toggleMaster); add (Cmd::toggleToolbar); add (Cmd::toggleSmart); add (Cmd::toggleGlobal); add (Cmd::toggleTempoTrack); add (Cmd::toggleChordTrack); add (Cmd::toggleArranger); m.addSeparator(); add (Cmd::zoomFit); add (Cmd::zoomSelection); add (Cmd::zoomIn); add (Cmd::zoomOut); add (Cmd::zoomVIn); add (Cmd::zoomVOut); add (Cmd::toggleAutoScroll); add (Cmd::scrollInPlay); m.addSeparator(); add (Cmd::toggleTheme); break;
            case 3: add (Cmd::addTrack); add (Cmd::addAudioTrack); add (Cmd::addMidiTrack); add (Cmd::addMarker); m.addSeparator();
                    add (Cmd::findTrack); add (Cmd::saveTrackTemplate);
                    {
                        PopupMenu tt;
                        auto files = trackTemplatesDir().findChildFiles (File::findFiles, false, "*.maxtrack");
                        files.sort();
                        for (auto f : files) tt.addItem (f.getFileNameWithoutExtension(), [this, f] { insertTrackTemplate (f); });
                        if (files.isEmpty()) tt.addItem ("(no track templates yet)", false, false, [] {});
                        tt.addSeparator();
                        tt.addItem ("Show templates folder", [this] { trackTemplatesDir().revealToUser(); });
                        m.addSubMenu ("Insert Track from Template", tt);
                    }
                    m.addSeparator(); m.addItem ("Re-colour Tracks by Type", [] { if (Prefs::ctx().recolour) Prefs::ctx().recolour(); }); break;
            case 4: add (Cmd::itemProps); add (Cmd::batchFades); add (Cmd::audioQuantize); add (Cmd::muteItem); add (Cmd::glue); add (Cmd::bounceInPlace); add (Cmd::autoFx); add (Cmd::tempoMatch); add (Cmd::externalEdit); m.addSeparator(); add (Cmd::nextTake); add (Cmd::prevTake); add (Cmd::explodeTakes); m.addSeparator(); add (Cmd::takeVol); add (Cmd::takePan); add (Cmd::takePitch); add (Cmd::takeReset);
                m.addSeparator();
                // the audio-only entries are greyed unless an audio clip is selected (a MIDI clip offered them all)
                anyAudio = ! project.getSelection().getItemsOfType<te::WaveAudioClip>().isEmpty();
                {
                    PopupMenu q;
                    for (auto pct : { 100, 75, 50, 25 })
                        q.addItem ("Quantize to grid, strength " + String (pct) + "%", [this, pct]
                        {
                            int moved = 0;
                            forSelectedAudio ([this, pct, &moved] (te::WaveAudioClip& c)
                                { moved += Tools::quantizeAudio (c, arrange.view.gridBeats, pct / 100.0f); }, "Audio quantize");
                            setStatus ("Audio quantize: " + String (moved) + " hits moved to the grid");
                            transientCache.clear();
                        });
                    q.addSeparator();
                    q.addItem ("Sensitive (soft hits), strength 100%", [this]
                    {
                        forSelectedAudio ([this] (te::WaveAudioClip& c) { Tools::quantizeAudio (c, arrange.view.gridBeats, 1.0f, 0.85f); }, "Audio quantize");
                        transientCache.clear();
                    });
                    m.addSubMenu ("Audio quantize (transients)", q, anyAudio);
                }
                add (Cmd::detectChords);
                add (Cmd::editInMelodyne); add (Cmd::removeMelodyne); add (Cmd::unlinkMelodyne);
                {
                    PopupMenu gp;
                    for (auto id : { Cmd::clipGainUp, Cmd::clipGainDown, Cmd::clipGainReset, Cmd::clipPitchUp, Cmd::clipPitchDown,
                                     Cmd::clipOctaveUp, Cmd::clipOctaveDown, Cmd::clipPitchReset })
                        gp.addCommandItem (&commands, id);
                    m.addSubMenu ("Clip gain & pitch", gp);
                    m.addCommandItem (&commands, Cmd::slipLeft); m.addCommandItem (&commands, Cmd::slipRight);
                }
                m.addItem ("Strip silence (selected audio clips)", anyAudio, false, [this] { forSelectedAudio ([] (te::WaveAudioClip& c) { Tools::stripSilence (c); }, "Strip silence"); });
                m.addItem ("Normalize clip gain (peak -1 dB)", anyAudio, false, [this] { forSelectedAudio ([] (te::WaveAudioClip& c) { Tools::normaliseClip (c, -1.0f, false); }, "Normalize"); });
                m.addItem ("Chop sample to Step Rack (one channel per hit)", anyAudio, false, [this] { chopToRack(); });
                {
                    PopupMenu am;
                    am.addItem ("Melody (vocal, bass, lead line)", [this] { audioToMidi (false); });
                    am.addItem ("Drums (kick, snare, hi-hat)", [this] { audioToMidi (true); });
                    am.addItem ("Polyphonic (piano, guitar, chords)", NeuralModels::haveNotes(), false, [this] { audioToMidi (2); });
                    m.addSubMenu ("Convert audio to MIDI", am, anyAudio);
                }
                m.addItem (String (juce::CharPointer_UTF8 ("Stem Splitter: vocals, drums, bass, other\xe2\x80\xa6")), anyAudio, false, [this] { stemSplit(); });
                m.addItem (String (juce::CharPointer_UTF8 ("Auto FX: vocal throws on the tempo\xe2\x80\xa6")), anyAudio, false, [this] { autoFx(); });
                m.addItem (String (juce::CharPointer_UTF8 ("Match to Reference: tune a vocal to a reference vocal\xe2\x80\xa6")), anyAudio, false, [this] { matchToReference(); });
                m.addItem (String (juce::CharPointer_UTF8 ("Comp takes\xe2\x80\xa6")), anyAudio, false, [this] { showCompEditor(); });
                {
                    PopupMenu st;
                    st.addItem ("Set the project tempo from the selected clip", [this] { smartTempo (false); });
                    st.addItem ("Follow the playing (a tempo point every bar)", [this] { smartTempo (true); });
                    m.addSubMenu ("Tempo Detect (recorded without a click)", st, anyAudio);
                }
                m.addItem (String (juce::CharPointer_UTF8 ("Add Clip FX\xe2\x80\xa6")), [this] { for (auto c : project.getSelection().getItemsOfType<te::AudioClipBase>()) { showClipFxSearch (*c); break; } });
                m.addItem ("Gain staging: clip RMS to -18 dBFS", anyAudio, false, [this] { forSelectedAudio ([] (te::WaveAudioClip& c) { Tools::normaliseClip (c, -18.0f, true); }, "Gain staging"); });
                break;
            case 5: add (Cmd::trackManager); m.addSeparator(); add (Cmd::quickFx); add (Cmd::muteTrack); add (Cmd::soloTrack); add (Cmd::unmuteAll); add (Cmd::unsoloAll); add (Cmd::prevTrack); add (Cmd::nextTrack); add (Cmd::deleteTracks); m.addSeparator(); add (Cmd::toggleAutomation); add (Cmd::automateLastTouched); add (Cmd::trackColour); add (Cmd::showRouting);
                m.addSeparator();
                {
                    auto at = project.selectedAudioTrack();
                    m.addItem ("Freeze track (render to audio, frees CPU)", at != nullptr, at != nullptr && at->isFrozen (te::Track::individualFreeze), [this] { toggleFreeze(); });
                }
                m.addItem ("Capture MIDI (keep what was just played)", [this] { captureMidi(); });
                m.addSeparator();
                m.addSubMenu (String (juce::CharPointer_UTF8 ("\xe2\x9c\xa6 AI")), aiTrackMenu());
                m.addItem ("MIDI Learn  (touch a knob, move a controller)", true, project.engine.getMidiLearnState().isActive(), [this] { toggleMidiLearn(); });
                m.addItem (String (juce::CharPointer_UTF8 ("MIDI controller mappings\xe2\x80\xa6")), [this] { showToolWindow ("MIDI Controller Mappings", new MappingsPanel (project.getEdit()), this, true, commands.getKeyMappings()); });
                m.addItem (String (juce::CharPointer_UTF8 ("Save FX chain of selected track\xe2\x80\xa6")), project.selectedTrack != nullptr, false, [this] { saveChainDialog(); });
                m.addItem (String (juce::CharPointer_UTF8 ("Load FX chain onto selected track\xe2\x80\xa6")), project.selectedTrack != nullptr, false, [this] { loadChainMenu(); });
                {
                    PopupMenu snaps;
                    for (int i = 1; i <= 4; ++i)
                    {
                        auto has = Tools::hasSnapshot (project.getEdit(), i);
                        snaps.addItem ("Recall snapshot " + String (i), has, false, [this, i] { Tools::recallSnapshot (project.getEdit(), i); setStatus ("Mix snapshot " + String (i) + " recalled"); });
                    }
                    snaps.addSeparator();
                    for (int i = 1; i <= 4; ++i)
                        snaps.addItem ("Store current mix as snapshot " + String (i), [this, i] { Tools::storeSnapshot (project.getEdit(), i); setStatus ("Mix snapshot " + String (i) + " stored"); });
                    m.addSubMenu ("Mix snapshots", snaps);
                    {
                        auto n = project.countSafeModePlugins();
                        m.addItem ("Restore plugins taken out in safe mode" + (n > 0 ? " (" + String (n) + ")" : String()), n > 0, false, [this]
                        {
                            auto r = project.restoreSafeModePlugins();
                            setStatus (String (r) + " plugin(s) restored");
                        });
                    }

                }
                break;
            case 6:      // View > More options (Snap, Smart Tool, Grid and Settings are in the View / Window menus themselves)
                    {
                        PopupMenu fm;
                        auto tick = [&fm] (const String& key, const String& name)
                        {
                            auto on = Prefs::S().getBool (key);
                            fm.addItem (name, true, on, [key, on] { Prefs::S().set (key, ! on); });
                        };
                        tick ("followOnDrop", "Dropped loops follow project tempo and key");
                        tick ("followChordsOnDrop", "...and the chord track (cut at chord changes)");
                        m.addSubMenu ("Samples", fm);

                        // channel EQ that every new track starts with
                        PopupMenu eq;
                        auto on = Prefs::flag ("defaultEqOnNewTracks");
                        auto cur = TrackHelpers::defaultEq (project.engine);
                        eq.addItem ("New tracks start with an EQ" + (cur ? "  (" + cur->name + ")" : String ("  (none found)")), true, on,
                                    [on] { Prefs::S().set ("defaultEqOnNewTracks", ! on); });
                        eq.addSeparator();
                        for (auto& c : PluginChoice::all (project.engine, false))
                            if (c.category == "EQ" && c.xmlType == te::ExternalPlugin::xmlTypeName)
                                eq.addItem (c.name + "  " + c.desc.pluginFormatName, true, cur && cur->id == c.id, [id = c.id] { Settings::get().setValue ("defaultEqId", id); });
                        m.addSubMenu ("Channel EQ", eq);
                    }
                    break;
            case 7: add (Cmd::playStop); add (Cmd::record); add (Cmd::goStart); add (Cmd::goEnd); add (Cmd::rewindBar); add (Cmd::forwardBar); add (Cmd::prevMarker); add (Cmd::nextMarker); add (Cmd::toggleLoop); add (Cmd::toggleClick); add (Cmd::tapTempo);
                    m.addSeparator(); add (Cmd::actionList); add (Cmd::mouseActions); m.addItem (String (juce::CharPointer_UTF8 ("Key Shortcuts\xe2\x80\xa6")), [this] { showKeyEditor(); }); break;
            case 8: add (Cmd::showArrange); add (Cmd::showMixer); add (Cmd::mixerWindow); add (Cmd::showBrowser); add (Cmd::showRack); add (Cmd::showPiano); add (Cmd::chordPads); add (Cmd::maxAI); m.addSeparator(); add (Cmd::trackManager); add (Cmd::performanceWin); add (Cmd::bigClock); break;
            case 9: add (Cmd::toggleQuickHelp); add (Cmd::shortcutSheet); add (Cmd::about); break;
            default: break;
        }
        return m;
    }

    void menuItemSelected (int, int) override {}

    // Action names / ids from imported key maps -> our commands
    static std::map<String, CommandID> importTable()
    {
        std::map<String, CommandID> t;
        auto add = [&] (const char* name, CommandID id) { t[String (name).toLowerCase()] = id; };
        add ("Transport: Play/stop", Cmd::playStop);            add ("#40044", Cmd::playStop);
        add ("Transport: Play", Cmd::playStop);
        add ("Transport: Record", Cmd::record);                  add ("#1013", Cmd::record);
        add ("Transport: Go to start of project", Cmd::goStart); add ("#40042", Cmd::goStart);
        add ("Transport: Toggle repeat", Cmd::toggleLoop);       add ("#1068", Cmd::toggleLoop);
        add ("Options: Toggle metronome", Cmd::toggleClick);     add ("#40364", Cmd::toggleClick);
        add ("Transport: Tap tempo", Cmd::tapTempo);             add ("#1134", Cmd::tapTempo);
        add ("Track: Toggle mute for selected tracks", Cmd::muteTrack); add ("#6", Cmd::muteTrack);
        add ("Track: Toggle solo for selected tracks", Cmd::soloTrack); add ("#7", Cmd::soloTrack);
        add ("Track: Remove tracks", Cmd::deleteTracks);         add ("#40005", Cmd::deleteTracks);
        add ("Item: Remove items", Cmd::deleteItems);            add ("#40006", Cmd::deleteItems);
        add ("Item: Split items at edit or play cursor (select right)", Cmd::split); add ("#40759", Cmd::split);
        add ("Item: Split items at edit or play cursor", Cmd::split); add ("#40012", Cmd::split);
        add ("Item: Split items at edit cursor (no change selection)", Cmd::split); add ("#40757", Cmd::split);
        add ("Edit: Undo", Cmd::undo);                           add ("#40029", Cmd::undo);
        add ("Edit: Undo History", Cmd::undoHistory);
        add ("Item: Word Stretch (stretch markers on the waveform)", Cmd::toggleFlex);
        add ("Edit: Redo", Cmd::redo);                           add ("#40030", Cmd::redo);
        add ("File: Save project", Cmd::save);                   add ("#40026", Cmd::save);
        add ("File: Save project as...", Cmd::saveAs);           add ("#40022", Cmd::saveAs);
        add ("File: Save new version of project (automatically increment project name)", Cmd::saveNewVersion);
        add ("File: Render project to disk...", Cmd::render);    add ("#40015", Cmd::render);
        add ("File: New project", Cmd::newProject);              add ("#40023", Cmd::newProject);
        add ("File: Open project", Cmd::openProject);            add ("#40025", Cmd::openProject);
        add ("Track: Insert new track", Cmd::addAudioTrack);     add ("#40001", Cmd::addAudioTrack);
        add ("Insert virtual instrument on new track...", Cmd::addMidiTrack);
        add ("Track: Go to next track", Cmd::nextTrack);         add ("#40285", Cmd::nextTrack);
        add ("Track: Go to previous track", Cmd::prevTrack);     add ("#40286", Cmd::prevTrack);
        add ("View: Zoom out project", Cmd::zoomFit);            add ("#40295", Cmd::zoomFit);
        add ("View: Zoom in horizontal", Cmd::zoomIn);           add ("#1012", Cmd::zoomIn);
        add ("View: Zoom out horizontal", Cmd::zoomOut);         add ("#1011", Cmd::zoomOut);
        add ("Markers: Insert marker at current position", Cmd::addMarker); add ("#40157", Cmd::addMarker);
        add ("Markers: Insert and/or edit marker at current position", Cmd::addMarker);
        add ("View: Toggle mixer visible", Cmd::showMixer);      add ("#40078", Cmd::showMixer);
        add ("Item properties: Toggle mute", Cmd::muteItem);     add ("#40175", Cmd::muteItem);
        add ("Item: Duplicate items", Cmd::duplicate);           add ("#41295", Cmd::duplicate);
        add ("Item properties: Toggle show media item/take properties", Cmd::itemProps); add ("#41589", Cmd::itemProps);
        add ("Item properties: Show media item source properties", Cmd::itemProps);
        add ("View: Toggle auto-view-scroll during playback", Cmd::toggleAutoScroll); add ("#40036", Cmd::toggleAutoScroll);
        add ("Take: Switch items to next take", Cmd::nextTake);  add ("#40125", Cmd::nextTake);
        add ("Take: Switch items to previous take", Cmd::prevTake); add ("#40126", Cmd::prevTake);
        add ("Take: Explode takes of items across tracks", Cmd::explodeTakes);
        add ("Item: Open item copies in primary external editor", Cmd::externalEdit);
        add ("Item: Open items in primary external editor", Cmd::externalEdit);
        add ("Master track: Toggle stereo/mono (L+R)", Cmd::monoMaster);
        add ("Toggle show master tempo envelope", Cmd::toggleTempoTrack);
        add ("Track: View routing and I/O for current/last touched track", Cmd::showRouting);
        add ("View: Show routing matrix window", Cmd::showRouting);
        add ("Track: View FX chain for current/last touched track", Cmd::quickFx);
        add ("Edit: Select all items", Cmd::selectAll);          add ("#40182", Cmd::selectAll);
        add ("Options: Toggle snapping", Cmd::toggleSnap);       add ("#1157", Cmd::toggleSnap);
        add ("Options: Switch to next color theme", Cmd::toggleTheme);
        add ("Loop points: Set loop points to time selection", Cmd::loopToMarquee);
        add ("Grid: Set to 1/2", Cmd::gridHalf);  add ("Grid: Set to 1/4", Cmd::grid1_4);  add ("Grid: Set to 1/8", Cmd::grid1_8);
        add ("Grid: Set to 1/16", Cmd::grid1_16); add ("Grid: Set to 1/32", Cmd::grid1_32); add ("Grid: Set to 1", Cmd::gridBar);
        add ("Xenakios/SWS: Nudge item volume up", Cmd::clipGainUp);
        add ("Xenakios/SWS: Nudge item volume down", Cmd::clipGainDown);
        add ("Xenakios/SWS: Reset item volume to 0.0 dB", Cmd::clipGainReset);
        add ("Item properties: Pitch item up one semitone", Cmd::clipPitchUp);   add ("#40204", Cmd::clipPitchUp);
        add ("Item properties: Pitch item down one semitone", Cmd::clipPitchDown); add ("#40205", Cmd::clipPitchDown);
        add ("Item properties: Pitch item up one octave", Cmd::clipOctaveUp);
        add ("Item properties: Pitch item down one octave", Cmd::clipOctaveDown);
        add ("Item properties: Reset item pitch", Cmd::clipPitchReset);
        add ("FX: Show/hide track/take envelope for last touched FX parameter", Cmd::automateLastTouched); add ("#41142", Cmd::automateLastTouched);
        add ("Script: amagalma_Move edit cursor to next visible grid line.lua", Cmd::nextGridLine);
        add ("Script: amagalma_Move edit cursor to previous visible grid line.lua", Cmd::prevGridLine);
        add ("Show action list", Cmd::actionList);
        for (int i = 1; i <= 8; ++i)
            t[("SWS/S&M: Float FX " + String (i) + " for selected tracks").toLowerCase()] = Cmd::openSlot1 + i - 1; add ("#40605", Cmd::actionList);
        add ("Options: Preferences...", Cmd::settings);           add ("#40016", Cmd::settings);
        return t;
    }

    // Key Shortcuts with a search box: filters by command name, category or the key itself
    struct SearchableKeyEditor : public Component
    {
        struct Editor : public KeyMappingEditorComponent
        {
            using KeyMappingEditorComponent::KeyMappingEditorComponent;
            StringArray words;
            bool shouldCommandBeIncluded (CommandID id) override
            {
                if (! KeyMappingEditorComponent::shouldCommandBeIncluded (id)) return false;
                if (words.isEmpty()) return true;
                auto& cm = getCommandManager();
                String hay = cm.getNameOfCommand (id);
                if (auto* ci = cm.getCommandForID (id)) hay << " " << ci->categoryName << " " << ci->description;
                for (auto& k : getMappings().getKeyPressesAssignedToCommand (id))
                    hay << " " << k.getTextDescription().removeCharacters (" ") << " " << k.getTextDescriptionWithIcons();
                hay = hay.toLowerCase();
                for (auto& w : words) if (! hay.contains (w)) return false;
                return true;
            }
            void refilter() { parentHierarchyChanged(); }
        };

        SearchableKeyEditor (KeyPressMappingSet& m) : editor (m, true)
        {
            addAndMakeVisible (search);
            search.setTextToShowWhenEmpty (String (CharPointer_UTF8 ("Search commands or keys\xe2\x80\xa6  (e.g. melodyne, cmd+m)")), P().text3);
            search.setFont (FontOptions (UI::fs (14.0f)));
            search.onTextChange = [this]
            {
                editor.words = StringArray::fromTokens (search.getText().toLowerCase().replace ("cmd", "command"), " ", {});
                editor.words.removeEmptyStrings();
                editor.refilter();
            };
            search.onEscapeKey = [this]
            {
                if (! search.isEmpty()) { search.clear(); search.onTextChange(); return; }
                if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0);
                else if (auto* d = findParentComponentOfClass<DocumentWindow>()) d->closeButtonPressed();      // (a tool window, 0.1.6)
            };
            addAndMakeVisible (editor);
            setSize (680, 640);
        }
        void parentHierarchyChanged() override
        {
            Component::SafePointer<TextEditor> sp (&search);
            Timer::callAfterDelay (150, [sp] { if (sp != nullptr && sp->isShowing()) sp->grabKeyboardFocus(); });
        }
        void paint (Graphics& g) override { g.fillAll (P().bg2); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8);
            search.setBounds (r.removeFromTop (32));
            r.removeFromTop (6);
            editor.setBounds (r);
        }
        TextEditor search;
        Editor editor;
    };

    // (302) layouts: the panels shown (mixer, library, step rack, editors, inspector, toolbar, quick controls, master),
    // the horizontal zoom and the track height, saved per slot in the settings
    String layoutNow() const
    {
        StringArray f;
        for (bool b : { mixerVisible, browserVisible, rackVisible, pianoVisible || audioEdVisible, inspectorVisible, toolbarVisible, smartVisible, masterVisible })
            f.add (b ? "1" : "0");
        return f.joinIntoString (",") + "|" + String (arrange.view.pxPerSec, 4) + "|" + String (arrange.view.defaultTrackH);
    }
    void saveLayout (int slot) { Settings::get().setValue ("layout." + String (slot), layoutNow()); }
    bool recallLayout (int slot)
    {
        auto v = Settings::get().getValue ("layout." + String (slot));
        auto parts = StringArray::fromTokens (v, "|", {});
        auto f = StringArray::fromTokens (parts[0], ",", {});
        if (parts.size() < 3 || f.size() < 8) return false;
        auto want = [&] (int i) { return f[i] == "1"; };
        auto set = [&] (bool now, bool w, int cmd) { if (now != w) commands.invokeDirectly (cmd, false); };
        set (mixerVisible, want (0), Cmd::showMixer);
        set (browserVisible, want (1), Cmd::toggleLibrary);
        set (rackVisible, want (2), Cmd::showRack);
        set (pianoVisible || audioEdVisible, want (3), Cmd::showEditors);
        set (inspectorVisible, want (4), Cmd::toggleInspector);
        set (toolbarVisible, want (5), Cmd::toggleToolbar);
        set (smartVisible, want (6), Cmd::toggleSmart);
        if (masterVisible != want (7)) Prefs::S().set ("masterVisible", want (7));
        if (auto px = parts[1].getDoubleValue(); px > 0) arrange.view.pxPerSec = px;
        if (auto th = parts[2].getIntValue(); th > 10) arrange.view.defaultTrackH = th;
        arrange.view.changed();
        resized();
        return true;
    }

    void showKeyEditor()
    {
        showToolWindow ("Key Shortcuts", new SearchableKeyEditor (*commands.getKeyMappings()), this, true);
    }

    void confirmDiscard (std::function<void()> then)
    {
        if (! project.hasChanged()) { then(); return; }
        AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Save changes?",
            "Do you want to save the changes to \"" + project.getTitle() + "\"?", "Save", "Don't Save", "Cancel", nullptr,
            ModalCallbackFunction::create ([this, then] (int r)
            {
                if (r == 1)
                {
                    if (! project.hasFile()) { saveAsDialog (then); return; }
                    if (project.saveBlocking()) then();          // (written now and checked; no picture taken now)
                    else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Save failed",
                             "The project could not be written to\n" + project.getFile().getFullPathName()
                             + "\n\nNothing was closed. Check the drive, then save again (or Save As).");
                }
                else if (r == 2) then();
            }));
    }

private:
    Project& project;
    TopBar top;
    ArrangeComponent arrange;
    ChannelRack rack;
    MixerView mixer;
    // (309) the mixer in a window of its own (a second screen: arrange on one, mixer on the other); the same mixer moved
    // there, so nothing runs twice. Closed = back in the main window.
    struct MixerWindow : public DocumentWindow
    {
        MixerWindow() : DocumentWindow ("Mixer", P().bg1, DocumentWindow::allButtons) {}
        std::function<void()> onClose;
        void closeButtonPressed() override { if (onClose) onClose(); }
    };
    std::unique_ptr<MixerWindow> mixerOwnWindow;

    void setMixerOwnWindow (bool on)
    {
        if (on && mixerOwnWindow == nullptr)
        {
            if (mixerVisible) { mixerVisible = false; resized(); }
            mixer.setBufferedToImage (false);
            removeChildComponent (&mixer);
            auto w = std::make_unique<MixerWindow>();
            w->setUsingNativeTitleBar (true);
            w->setResizable (true, false);
            w->setContentNonOwned (&mixer, false);
            mixer.setVisible (true);
            // on another screen when there is one (the one the main window is not on), filling it
            Rectangle<int> where;
            const auto centre = getScreenBounds().getCentre();
            for (auto& d : Desktop::getInstance().getDisplays().displays)
                if (! d.totalArea.contains (centre)) { where = d.userArea; break; }
            if (auto saved = Settings::get().getValue ("mixer.windowBounds"); where.isEmpty() && saved.isNotEmpty())
                where = Rectangle<int>::fromString (saved);
            if (where.isEmpty()) where = getScreenBounds().withSizeKeepingCentre (jmin (1400, getWidth()), jmin (760, getHeight()));
            w->setBounds (where);
            w->onClose = [this] { MessageManager::callAsync ([sp = SafePointer<Component> (this), this] { if (sp != nullptr) setMixerOwnWindow (false); }); };
            w->addKeyListener (commands.getKeyMappings());      // the shortcuts work there too
            w->setVisible (true);
            mixerOwnWindow = std::move (w);
            setStatus ("Mixer in its own window (close it to bring the mixer back here)");
        }
        else if (! on && mixerOwnWindow != nullptr)
        {
            Settings::get().setValue ("mixer.windowBounds", mixerOwnWindow->getBounds().toString());
            mixerOwnWindow->clearContentComponent();
            mixerOwnWindow = nullptr;
            addChildComponent (mixer);
            mixer.setVisible (false);
            resized();
        }
    }
    MediaBrowser browser;
    PianoRoll piano;
    GroupLinker groupLinker { project };
    RegionInspector regionInspector { project };
    SmartInspector smartInspector { project };

    // the Smart Inspector's buttons: the clip it shows is selected first (the commands work on the selection)
    void smartAction (const String& a, te::Clip* c, Component* origin)
    {
        if (c != nullptr && a != "addfx" && a != "addsend" && a != "openautofx" && a != "readkey") project.getSelection().selectOnly (c);
        if (a == "addfx")       { if (auto* t = project.masterSelected ? nullptr : project.selectedTrack.get(); t != nullptr || project.masterSelected) showSlotSearch (t, TrackHelpers::nextSlot (project.getEdit(), t), origin); return; }
        if (a == "readkey")     { smartInspector.readTempoKey (c); return; }
        if (a == "addsend")     { sideStrip.openAddSendMenu(); return; }
        if (a.startsWith ("sendmenu:"))
        {
            const auto id = te::EditItemID::fromVar (a.fromFirstOccurrenceOf (":", false, false));
            if (auto* t = project.selectedTrack.get())
                for (auto p : t->pluginList) if (p->itemID == id) sideStrip.openSendOptions (dynamic_cast<te::AuxSendPlugin*> (p));
            return;
        }
        if (a == "autofx" || a == "openautofx") { autoFx(); return; }
        if (a == "stems")       { stemSplit(); return; }
        if (a == "matchref")    { matchToReference(); return; }
        if (a.startsWith ("replacefx:"))
        {
            // the inspector chain's Replace...: the plug-in search, the pick goes where the old one was
            const auto id = te::EditItemID::fromVar (a.fromFirstOccurrenceOf (":", false, false));
            te::Plugin::Ptr old;
            for (auto p : te::getAllPlugins (project.getEdit(), false)) if (p->itemID == id) old = p;
            if (old == nullptr || old->getOwnerList() == nullptr) return;
            auto pal = std::make_unique<QuickFXPalette> (project, QuickFXPalette::Mode::slot, old->getOwnerTrack(), 1);
            pal->onChoose = [this, old] (const PluginChoice& choice)
            {
                auto* list = old->getOwnerList();
                if (list == nullptr) return;
                auto& edit = project.getEdit();
                edit.getUndoManager().beginNewTransaction ("Replace " + old->getName());
                if (auto p = choice.create (edit))
                {
                    const int index = list->indexOf (old.get());
                    old->deleteFromParent();
                    list->insertPlugin (p, index, nullptr);
                    p->showWindowExplicitly();
                    setStatus ("Replaced with " + p->getName());
                }
            };
            auto* raw = pal.get();
            auto& box = CallOutBox::launchAsynchronously (std::move (pal), Rectangle<int> (getMouseXYRelative().x + getScreenX() - 20, getMouseXYRelative().y + getScreenY() - 10, 40, 20), nullptr);
            raw->onClose = [&box] { box.dismiss(); };
            return;
        }
        if (a == "chords")      { detectChords(); return; }
        if (a == "tempo")       { smartTempo (false); return; }
        if (a == "bounce")      { bounceInPlace(); return; }
        if (a == "comp")        { showCompEditor (c); return; }
        if (a == "piano" && c != nullptr) { openClip (*c); return; }
        if (a == "props" && c != nullptr) { showClipProps (*c); return; }
        if (a == "editor")      { if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) openAudioEditor (w); return; }
        if (a == "tochords")    { if (auto* m = dynamic_cast<te::MidiClip*> (c)) midiToChordTrack (*m); return; }
        if (a == "freeze")      { toggleFreeze(); return; }
        if (a == "bouncetrack") { commands.invokeDirectly (Cmd::bounceInPlace, true); return; }
        if (a == "template")    { commands.invokeDirectly (Cmd::saveTrackTemplate, true); return; }
        if (a == "loadtemplate") { showTemplateMenu (origin); return; }
    }
    SmartControls smart;
    std::unique_ptr<ToolbarRow> toolbar;
    std::unique_ptr<FaderPortDriver> faderPort;
    std::unique_ptr<PerfLog::Monitor> perfMonitor;
    std::unique_ptr<KompleteKontrolDriver> kk;
    std::unique_ptr<TooltipWindow> tooltips;
    bool inspectorVisible = true, toolbarVisible = false, smartVisible = false;
    ChannelStrip sideStrip, masterStrip;
    std::unique_ptr<FolderStrip> sideFolder;      // instead of sideStrip while a folder bus is selected
    bool mixerVisible = false, browserVisible = false, rackVisible = false, pianoVisible = false, audioEdVisible = false;
    AudioEditor audioEd { project };
    int pianoH = Settings::get().getIntValue ("pianoH", 360);
    String statusMessage, statusDevice;
    static constexpr int topH = 66, statusH = 26;
    // user-resizable panel sizes (drag the thin lines between panels; remembered)
    bool masterVisible = Settings::get().getBoolValue ("masterVisible", true);
    int sideW = jmax (100, Settings::get().getIntValue ("sideW", 104)), masterW = Settings::get().getIntValue ("masterW", 250);
    int browserH = Settings::get().getIntValue ("browserH", 270);
    Splitter sideSplit { true }, masterSplit { true }, browserSplit { false }, pianoSplit { false }, browserSideSplit { true }, araSplit { false };
    AraPanel araPanel;
    bool araVisible = false;
    ContextKeys::Listener contextKeys;
    int araH = Settings::get().getIntValue ("araH", 380);
    int browserW = Settings::get().getIntValue ("browserW", 340);
    int dragStartSize = 0;

    void setupSplitters()
    {
        for (auto* sp : { &sideSplit, &masterSplit, &browserSplit, &pianoSplit }) addAndMakeVisible (sp);
        auto save = [this]
        {
            Settings::get().setValue ("sideW", sideW); Settings::get().setValue ("masterW", masterW);
            Settings::get().setValue ("browserH", browserH); Settings::get().setValue ("pianoH", pianoH);
        };
        sideSplit.onDragStart = [this] { dragStartSize = sideW; };
        sideSplit.onDrag = [this] (int d) { sideW = jlimit (100, 260, dragStartSize + d); resized(); };
        masterSplit.onDragStart = [this] { dragStartSize = masterW; };
        masterSplit.onDrag = [this] (int d) { masterW = jlimit (170, 440, dragStartSize - d); resized(); };
        addChildComponent (browserSideSplit);
        addChildComponent (araSplit);
        addChildComponent (araPanel);
        araPanel.onClose = [this] { araVisible = false; resized(); };
        araSplit.onDragStart = [this] { dragStartSize = araH; };
        araSplit.onDrag = [this] (int d) { araH = jlimit (160, jmax (160, getHeight() - 260), dragStartSize - d); resized(); };
        araSplit.onDragEnd = [this] { Settings::get().setValue ("araH", araH); };
        browserSideSplit.onDragStart = [this] { dragStartSize = browserW; };
        browserSideSplit.onDrag = [this] (int d) { browserW = jlimit (240, jmax (240, getWidth() - 600), dragStartSize - d); resized(); };
        browserSideSplit.onDragEnd = [this] { Settings::get().setValue ("browserW", browserW); };
        browserSplit.onDragStart = [this] { dragStartSize = browserH; };
        browserSplit.onDrag = [this] (int d) { browserH = jlimit (140, getHeight() - 260, dragStartSize - d); resized(); };
        pianoSplit.onDragStart = [this] { dragStartSize = pianoH; };
        pianoSplit.onDrag = [this] (int d) { pianoH = jlimit (160, getHeight() - 260, dragStartSize - d); resized(); };
        for (auto* sp : { &sideSplit, &masterSplit, &browserSplit, &pianoSplit }) sp->onDragEnd = save;
    }

    void rebindStrips()
    {
        if (project.getEditPtr() == nullptr) return;
        lastTouched.attach (project.getEdit());
        sideStrip.setTrack (project.selectedAudioTrack(), false);
        // (user, 22:36) a selected folder bus gets its own strip under the inspector: level, pan, mute / solo, inserts
        auto* selFolder = dynamic_cast<te::FolderTrack*> (project.selectedTrack.get());
        if (selFolder == nullptr || ! TrackHelpers::hasFolderLevel (*selFolder)) selFolder = nullptr;
        if (selFolder == nullptr ? sideFolder != nullptr : (sideFolder == nullptr || sideFolder->getTrack() != selFolder))
        {
            sideFolder.reset();
            if (selFolder != nullptr)
            {
                sideFolder = std::make_unique<FolderStrip> (project, *selFolder);
                sideFolder->onEmptySlot = [this] (te::Track* t, int slot, Component* c) { showSlotSearch (t, slot, c); };
                addChildComponent (*sideFolder);
            }
            resized();
        }
        masterStrip.setTrack (nullptr, true);
        auto key = project.getEdit().state.getProperty ("maxKey", "Cm").toString();
        top.lcd.keyName = key;
    }

    void changeListenerCallback (ChangeBroadcaster* src) override
    {
        if (src == commands.getKeyMappings())
        {
            if (auto xml = commands.getKeyMappings()->createXml (true))
                Settings::get().setValue ("keyMappings", xml.get());
            menuItemsChanged();          // the menus show the new keys (the Mac menu bar is built again)
            return;
        }
        if (src == &ThemeManager::get())
        {
            sendLookAndFeelChange();
            repaint();
            return;
        }
        if (src == &project)
        {
            rack.refresh();
            if (piano.getClip() != nullptr && &piano.getClip()->edit != project.getEditPtr()) piano.setClip (nullptr);
        }
        // (290) a selection that keeps the same track (a clip, a note, more tracks): the strips stay bound and nothing of
        // the window is drawn again (it was the whole window, and both strips bound again, at every click)
        if (src == &project.selectionChanged && project.getEditPtr() == boundEdit && selectedTrackID() == boundTrack) return;
        boundEdit = project.getEditPtr();
        boundTrack = selectedTrackID();
        rebindStrips();
        if (src != &project.selectionChanged) repaint();
    }
    te::Edit* boundEdit = nullptr;
    te::EditItemID boundTrack;
    te::EditItemID selectedTrackID() const { return project.selectedTrack != nullptr ? project.selectedTrack->itemID : te::EditItemID(); }

    void syncViewButtons()
    {
        top.setViewState (TopBar::vLibrary, browserVisible);
        top.setViewState (TopBar::vInspector, inspectorVisible);
        top.setViewState (TopBar::vHelp, tooltips != nullptr);
        top.setViewState (TopBar::vToolbar, toolbarVisible);
        top.setViewState (TopBar::vSmart, smartVisible);
        top.setViewState (TopBar::vMixer, mixerVisible);
        top.setViewState (TopBar::vEditors, pianoVisible || rackVisible);
    }

    String shownRate;

    // the inspector column only has something to show once the project has an audio / MIDI track
    bool hasTracksForInspector()
    {
        auto* e = project.getEditPtr();
        return e != nullptr && ! te::getAudioTracks (*e).isEmpty();
    }
    bool shownInspectorHasTracks = true;

    // The song's key and chord track, as ARA plug-ins (Melodyne) read them: the key goes into the engine's pitch
    // sequence, the chords are handed over through Edit::hostChords. When either changes, the plug-ins are told
    // (their scale / chord display and "snap to chords" follow the project)
    int64 lastMusicalContext = 0;
    te::Edit* musicalContextEdit = nullptr;
    // A project with tracks always has one selected (the inspector never shows an empty "Track:" or the master
    // when nobody chose it): after a delete / load the nearest track is taken; an empty project selects nothing.
    void ensureTrackSelected()
    {
        if (! project.hasEdit() || project.masterSelected) return;
        auto cur = project.selectedTrack;
        if (cur != nullptr && cur->state.getParent().isValid()) return;
        te::Track* pick = nullptr;
        for (auto* t : te::getAllTracks (project.getEdit()))
            if (t->isAudioTrack() || t->isFolderTrack()) { pick = t; break; }
        if (pick != nullptr || cur != nullptr) project.selectTrack (pick);
    }

    void syncMusicalContext()
    {
        if (! project.hasEdit()) return;
        auto& e = project.getEdit();
        if (! e.hostChords || musicalContextEdit != &e)
        {
            musicalContextEdit = &e; lastMusicalContext = 0;
            e.hostChords = [&e]
            {
                std::vector<te::Edit::HostChord> out;
                auto l = Chords::list (e, false);
                if (! l.isValid()) return out;
                for (auto ch : l)
                {
                    const auto name = ch[Chords::nameID].toString();
                    const auto notes = Chords::notesOf (name);
                    if (notes.isEmpty()) continue;
                    te::Edit::HostChord h;
                    h.startBeat = (double) ch[Chords::beatID]; h.lengthBeats = (double) ch[Chords::lenID];
                    h.root = ((notes[0] % 12) + 12) % 12;
                    h.bass = Chords::bassOf (name) >= 0 ? Chords::bassOf (name) : h.root;
                    for (auto n : notes) h.intervals[(((n - notes[0]) % 12) + 12) % 12] = true;
                    h.name = name;
                    out.push_back (h);
                }
                std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.startBeat < b.startBeat; });
                return out;
            };
        }
        const auto key = e.state.getProperty ("maxKey", "Cm").toString();
        const int64 h = UI::treeHash (Chords::list (e, false)) * 31 + key.hashCode64();
        if (h == lastMusicalContext) return;
        lastMusicalContext = h;
        int root; bool minor;
        if (Warp::parseKey (key, root, minor) && e.pitchSequence.getNumPitches() > 0)
            if (auto* ps = e.pitchSequence.getPitch (0))
            {
                ps->setPitch (60 + root);
                ps->setScaleID (minor ? te::Scale::minor : te::Scale::major);
                // flats for the flat keys (F, Bb, Eb ... Dm, Gm, Cm ...), as the chord lane names them
                static const StringArray flatKeys { "F", "Bb", "Eb", "Ab", "Db", "Gb", "Dm", "Gm", "Cm", "Fm", "Bbm", "Ebm" };
                ps->accidentalsSharp = ! flatKeys.contains (key);
            }
        e.sendTempoOrPitchSequenceChangedUpdates();
    }

    void timerCallback() override
    {
        PerfLog::Activity act ("main window timer");
        syncViewButtons();
        syncMusicalContext();
        ensureTrackSelected();
        if (hasTracksForInspector() != shownInspectorHasTracks) resized();
        if (toolbar != nullptr) toolbar->refreshLabels();          // the external editor's name on its button
        if (araPanel.hasEditor() && ! araPanel.checkStillValid()) { araVisible = false; resized(); }
        if (auto r = sampleRateTitle(); r != shownRate) { shownRate = r; menuItemsChanged(); }
        if (auto* w = findParentComponentOfClass<DocumentWindow>())
            w->setName (String (juce::CharPointer_UTF8 ("Max Studio \xe2\x80\x94 ")) + project.getTitle() + (project.hasChanged() ? " (edited)" : ""));
    }
};

//==============================================================================
//==============================================================================
// Windows that open (dialogs, panels, call-out boxes, the analysis / stream windows) fade in
// over ~160 ms instead of popping up. Plugin windows and menus are left alone.
class WindowFader : private Timer
{
public:
    WindowFader() { startTimerHz (30); }
private:
    std::vector<Component::SafePointer<Component>> seen;
    void timerCallback() override
    {
        if (! Settings::get().getBoolValue ("animateWindows", false)) return;
        auto& d = Desktop::getInstance();
        seen.erase (std::remove_if (seen.begin(), seen.end(), [] (auto& p) { return p == nullptr || ! p->isVisible(); }), seen.end());
        for (int i = 0; i < d.getNumComponents(); ++i)
        {
            auto* c = d.getComponent (i);
            if (c == nullptr || ! c->isVisible()) continue;
            if (std::find_if (seen.begin(), seen.end(), [c] (auto& p) { return p.getComponent() == c; }) != seen.end()) continue;
            seen.emplace_back (c);
            bool fade = (dynamic_cast<DialogWindow*> (c) != nullptr || dynamic_cast<CallOutBox*> (c) != nullptr
                         || dynamic_cast<AlertWindow*> (c) != nullptr || dynamic_cast<DocumentWindow*> (c) != nullptr)
                        && dynamic_cast<PluginWindow*> (c) == nullptr && c->getProperties()["mainWindow"].isVoid();
            if (fade && ! firstPass)
            {
                c->setAlpha (0.0f);
                d.getAnimator().fadeIn (c, 90);
            }
        }
        firstPass = false;
    }
    bool firstPass = true;
};

class MainWindow : public DocumentWindow, private ChangeListener
{
    WindowFader fader;
    // the title bar in the top bar's colour (Studio Grey: grey, as Logic's window; Dark: dark)
    void applyTitleBar()
    {
        if (auto* peer = getPeer())
            maxSetTitleBar (peer->getNativeHandle(), P().topBar.getARGB(), ! ThemeManager::get().isLogicTheme());
    }
    void changeListenerCallback (ChangeBroadcaster*) override { applyTitleBar(); }
public:
    // startHidden: the Startup window comes first (user 2026-11-09 18:50); the main window appears with the chosen project
    MainWindow (Project& p, bool startHidden = false) : DocumentWindow ("Max Studio", Colours::black, DocumentWindow::allButtons), project (p)
    {
        setUsingNativeTitleBar (true);
        getProperties().set ("mainWindow", true);
        auto* mc = new MainComponent (p);
        main = mc;
        setContentOwned (mc, true);
       #if JUCE_MAC
        // the "Max Studio" menu next to the Apple logo: About and Settings (Cmd+,)
        {
            PopupMenu appMenu;
            appMenu.addCommandItem (&mc->commands, Cmd::about, "About Max Studio");
            appMenu.addSeparator();
            appMenu.addCommandItem (&mc->commands, Cmd::settings, String (juce::CharPointer_UTF8 ("Settings\xe2\x80\xa6")));
            MenuBarModel::setMacMainMenu (mc, &appMenu, "Max Studio");
        }
       #else
        setMenuBar (mc);
       #endif
        setResizable (true, true);
        setResizeLimits (1280, 760, 10000, 10000);     // (smaller broke the top bar and the master panel)
        auto* disp = Desktop::getInstance().getDisplays().getPrimaryDisplay();
        auto ua = disp != nullptr ? disp->userArea : Rectangle<int> (0, 0, 1700, 1050);
        // the size and place it had last time (on a screen that is still there); the first time: the whole screen
        auto saved = Settings::get().getValue ("mainWindowState");
        const bool testMode = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isNotEmpty();
        if (testMode)
        {
            // (screenshots at a given window size: MAXSTUDIO_WINSIZE=1280x760)
            auto ws = SystemStats::getEnvironmentVariable ("MAXSTUDIO_WINSIZE", {});
            if (ws.containsChar ('x')) centreWithSize (ws.upToFirstOccurrenceOf ("x", false, false).getIntValue(), ws.fromFirstOccurrenceOf ("x", false, false).getIntValue());
            else centreWithSize (jmin (1700, ua.getWidth()), jmin (1050, ua.getHeight()));
        }
        else if (saved.isEmpty() || ! restoreWindowStateFromString (saved)) setBounds (ua);
        trackState = ! testMode;
        ThemeManager::get().addChangeListener (this);
        if (! startHidden) reveal();
    }

    // on screen (after the Startup window's choice, or straight away)
    void reveal()
    {
        if (isVisible()) return;
        setVisible (true);
        applyTitleBar();
        toFront (true);
        if (main != nullptr) main->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
        ThemeManager::get().removeChangeListener (this);
        saveState();
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
    }

    void moved() override   { DocumentWindow::moved();   saveState(); }
    void resized() override { DocumentWindow::resized(); saveState(); }
    void saveState()
    {
        if (trackState && isOnDesktop() && ! isMinimised())
            Settings::get().setValue ("mainWindowState", getWindowStateAsString());
    }
    bool trackState = false;

    void closeButtonPressed() override
    {
        JUCEApplication::getInstance()->systemRequestedQuit();
    }

    MainComponent* main = nullptr;

private:
    Project& project;
};

//==============================================================================
//==============================================================================
class MaxStudioApp : public JUCEApplication
{
public:
    const String getApplicationName() override       { return "Max Studio"; }
    const String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override       { return true; }   // the plugin-scan helper is a second instance

    static void stage (const char* what) { StartupLog::stage (what); }

    //==============================================================================
    // the Startup window (File > Startup Window..., and at start when Settings > General says so)
    std::unique_ptr<DocumentWindow> startupWin;
    void showStartupWindow()
    {
        if (window == nullptr || window->main == nullptr) return;
        if (startupWin != nullptr) { startupWin->toFront (true); return; }
        auto* mc = window->main;
        const bool crashed = project->crashedLastTime() && ! crashHandled;
        StartupWindow::Actions a;
        // every choice: the window goes first, then the choice is carried out (a new project closes dialogs; the
        // window must not be deleted while its own click is still running)
        // (at start the main window waits hidden: it comes on screen once the choice is made, with that project)
        auto then = [this] (std::function<void()> fn) { MessageManager::callAsync ([this, fn]
        {
            startupWin = nullptr;
            if (fn) fn();
            if (window != nullptr) window->reveal();
        }); };
        a.close = [then] { then ({}); };
        a.newProject = [this, then] { then ([this] { project->newProject (false); }); };
        a.openDialog = [this, mc, then] { then ([this, mc] { if (window != nullptr) window->reveal(); mc->commands.invokeDirectly (Cmd::openProject, true); }); };
        a.open = [this, then] (const File& f) { crashHandled = true; then ([this, f] { project->openProject (f); }); };
        a.fromTemplate = [this, then] (const File& f) { then ([this, f] { if (f == File()) project->newProject (true); else project->newFromTemplate (f); }); };
        a.dropFiles = [this, mc, then] (const StringArray& files) { then ([this, mc, files] { project->newProject (false); mc->startFromFiles (files); }); };
        a.crash = [this, then] (int r)
        {
            crashHandled = true;
            then ([this, r]
            {
                auto recent = project->getRecent();
                // (2026-11-14) Restore = the newest state (never an older recovery copy than the saved project); 2 = the last project
                const File f = r == 1 ? project->bestRecoverySource (recent)
                                      : (! recent.isEmpty() && File (recent[0]).existsAsFile() ? File (recent[0]) : project->bestRecoverySource (recent));
                const bool isRecovery = f == project->recoveryFile();
                const auto since = f.getLastModificationTime();
                if (r == 1 || r == 2) { if (isRecovery) project->openRecovery(); else project->openProject (f); }
                if (r == 3) project->openProjectSafe (f, isRecovery ? project->recoveryProject() : f);
                if (r >= 1 && r <= 3 && window != nullptr) window->main->offerOrphanedRecordings (since);
            });
        };
        a.audioSettings = [mc] { Settings::get().setValue ("prefsWin.section", "Audio & Performance"); mc->commands.invokeDirectly (Cmd::settings, true); };
        a.settings = [mc] { mc->commands.invokeDirectly (Cmd::settings, true); };
        struct W : public DocumentWindow
        {
            std::function<void()> onClose;
            W() : DocumentWindow ("Max Studio", P().bg1, DocumentWindow::closeButton) { setUsingNativeTitleBar (true); }
            void closeButtonPressed() override { if (onClose) onClose(); }
        };
        auto w = std::make_unique<W>();
        w->onClose = [then] { then ({}); };
        w->setContentOwned (new StartupWindow (project->engine, project->getRecent(), crashed, a), true);
        if (window->isVisible()) w->centreAroundComponent (window.get(), w->getWidth(), w->getHeight());
        else w->centreWithSize (w->getWidth(), w->getHeight());
        w->setVisible (true);
        w->toFront (true);
        startupWin = std::move (w);
    }
    bool crashHandled = false;

    void initialise (const String& commandLine) override
    {
        stage ("initialise");
        if (auto lf = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SELFTEST_LOG", {}); lf.isNotEmpty())
            File (lf).appendText ("INIT [" + commandLine + "]\n");
        // child process used for crash-safe plugin scanning
        // the Plugin Lab helper: no window, measure what Plugin Lab/request.txt asks for, then quit
        if (commandLine.contains ("--plugin-lab"))
        {
            isScanner = true;
            #if JUCE_MAC
             Process::setDockIconVisible (false);
            #endif
            labEngine = std::make_unique<te::Engine> ("Max Studio", std::make_unique<MaxUIBehaviour>(), std::make_unique<MaxEngineBehaviour>());
            MessageManager::callAsync ([this]
            {
                PluginLab::runRequestIfAny (*labEngine, PluginLab::labFolder().getChildFile ("_voice.wav"), {});
                labEngine.reset();
                quit();
            });
            return;
        }
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
        {
            isScanner = true;
            #if JUCE_MAC
             Process::setDockIconVisible (false);
            #endif
            return;
        }

        CrashTrail::install();          // (after the helper-process branches above: their crashes are not the app's)
        ThemeManager::get().setMode ((ThemeManager::Mode) Settings::get().getIntValue ("theme2", (int) ThemeManager::Mode::logic));   // default: Studio Grey
        if (auto th = SystemStats::getEnvironmentVariable ("MAXSTUDIO_THEME", {}); th.isNotEmpty())
            ThemeManager::get().setMode (th == "logic" ? ThemeManager::Mode::logic : th == "aurora" ? ThemeManager::Mode::aurora : ThemeManager::Mode::dark);
        UI::textScale = (float) jlimit (0.85, 1.4, Prefs::number ("ui.textSize") / 100.0);
        if (Prefs::number ("ui.textSize") <= 0) UI::textScale = 1.07f;
        laf = std::make_unique<MaxLookAndFeel>();
        LookAndFeel::setDefaultLookAndFeel (laf.get());
        stage ("look and feel (fonts)");
        auto testMode = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isNotEmpty();
        // the start-up window: MAX STUDIO and the stage (Settings > General > Startup)
        // tests: the start-up window's picture (MAXSTUDIO_SPLASH_PNG = where)
        if (auto png = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SPLASH_PNG", {}); png.isNotEmpty())
        {
            SplashWindow sw;
            sw.stage (String (CharPointer_UTF8 ("Reading the plugin list\xe2\x80\xa6 132 / 214")), 0.62f);
            File f (png); f.deleteFile();
            FileOutputStream os (f); PNGImageFormat fmt; fmt.writeImageToStream (sw.snapshot(), os);
            std::cout << "SPLASHPNG " << f.getFullPathName() << std::endl;
        }
        if (! testMode && SplashWindow::enabled())
        {
            splash = std::make_unique<SplashWindow>();
            splash->show();
            splash->stage (String (CharPointer_UTF8 ("Starting the audio engine and reading the plugin list\xe2\x80\xa6")), 0.08f);
        }
        StartupLog::stage ("  making the engine...");
        project = std::make_unique<Project>();
        stage ("engine + project");
        auto arg = commandLine.unquoted().trim();
        auto recent = project->getRecent();
        // the project to open: the one double-clicked, else the last one (continue where you left off). It is
        // opened before the window is made, so the views are built once (not for an empty project first)
        File toOpen;
        if (arg.endsWithIgnoreCase (".maxs") && File (arg).existsAsFile()) toOpen = File (arg);
        else if (! testMode && ! project->crashedLastTime() && Prefs::choice ("startup.mode") == 1
                 && ! recent.isEmpty() && File (recent[0]).existsAsFile()) toOpen = File (recent[0]);
        // the Startup window (design/startup_window.png): also after a crash (its red bar offers the backup)
        const bool askOnStart = ! testMode && toOpen == File() && Prefs::choice ("startup.mode") == 2;
        bool opened = false;
        if (splash != nullptr)
            splash->stage (toOpen.existsAsFile() ? "Opening \"" + toOpen.getFileNameWithoutExtension() + String (CharPointer_UTF8 ("\"\xe2\x80\xa6"))
                                                 : String (CharPointer_UTF8 ("Making a new project\xe2\x80\xa6")), 0.6f);
        if (toOpen.existsAsFile())
        {
            stage ("opening the project...");
            opened = project->openProject (toOpen);
            stage (opened ? "project open" : "project could not be opened");
        }
        if (! opened) { project->newProject (testMode); stage ("new project"); }   // empty project (demo content only for UI tests)
        if (splash != nullptr) splash->stage (String (CharPointer_UTF8 ("Building the window\xe2\x80\xa6")), 0.85f);
        window = std::make_unique<MainWindow> (*project, askOnStart);
        stage ("main window");
        if (splash != nullptr) { splash->setAlwaysOnTop (false); SplashWindow::finish (splash); }
        if (window != nullptr && window->main != nullptr) window->main->showStartup = [this] { showStartupWindow(); };
        // the engine's own waveform cache (thumbnails) is cleaned once at start: files not used for 30 days go
        {
            auto thumbs = project->engine.getTemporaryFileManager().getThumbnailsFolder();
            Thread::launch ([thumbs]
            {
                const auto old = Time::getCurrentTime() - RelativeTime::days (30);
                for (auto& f : thumbs.findChildFiles (File::findFiles, true))
                    if (f.getLastAccessTime() < old && f.getLastModificationTime() < old) f.deleteFile();
            });
        }
        // a file's peaks are ready: draw the waveforms again (once per file)
        Peaks::Cache::get().onReady = []
        {
            for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
                if (auto* c = Desktop::getInstance().getComponent (i)) c->repaint();
        };
        MessageManager::callAsync ([] { stage ("message loop running (window on screen)"); });
        if (askOnStart) MessageManager::callAsync ([this] { showStartupWindow(); });
        if (opened || askOnStart) {}
        else if (project->crashedLastTime())
        {
            // a plugin may have taken the app down: offer the session with third-party plugins taken out
            auto f = project->bestRecoverySource (recent);      // (2026-11-14: never an older state than the saved project)
            if (f.existsAsFile())
                AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Recover session?",
                    "Max Studio did not close normally last time.\n\nRestore the session as it was, or open it in safe mode: "
                    "third-party plugins are taken out and kept, so a crashing plugin can't stop you. "
                    "Put them back later with Track > Restore plugins.",
                    "Restore", "Safe mode", "Start fresh", nullptr,
                    ModalCallbackFunction::create ([this, f] (int r)
                    {
                        // (the recovery copy is opened against its own project, and saves go back to that project)
                        const bool isRecovery = f == project->recoveryFile();
                        const auto since = f.getLastModificationTime();
                        if (r == 1) { if (isRecovery) project->openRecovery(); else project->openProject (f); }
                        if (r == 2) project->openProjectSafe (f, isRecovery ? project->recoveryProject() : f);
                        if ((r == 1 || r == 2) && window != nullptr) window->main->offerOrphanedRecordings (since);
                    }));
        }

        if (project->engine.getPluginManager().knownPluginList.getNumTypes() == 0
             && SystemStats::getEnvironmentVariable ("MAXSTUDIO_SHOT", {}).isEmpty())
            Timer::callAfterDelay (800, [this]
            {
                AlertWindow::showOkCancelBox (MessageBoxIconType::InfoIcon, "Scan plugins?",
                    "Max Studio has not scanned your AU / VST3 plugins yet. Scan now?", "Scan", "Later", nullptr,
                    ModalCallbackFunction::create ([this] (int r) { if (r == 1 && window && window->main) window->main->commands.invokeDirectly (Cmd::settings, true); }));
            });
    }

    void shutdown() override
    {
        if (isScanner) return;
        ReferencePlayer::get().detach();     // must leave the audio device before the engine goes
        StreamNet::Server::get().stop();       // the network stream threads
        StreamWindow::instance().reset();
        // floating dialogs (inspectors, render, plugin windows...) can hold clip/track refs: close them first
        for (int i = Desktop::getInstance().getNumComponents(); --i >= 0;)
            if (auto* c = Desktop::getInstance().getComponent (i))
                if (c != window.get())
                    if (auto* dw = dynamic_cast<DialogWindow*> (c)) delete dw;
                    else if (auto* tw = dynamic_cast<DocumentWindow*> (c); tw != nullptr && tw->getProperties().contains ("maxTool")) delete tw;   // tool windows (0.1.6)
        if (project)
            for (auto* pl : te::getAllPlugins (project->getEdit(), true))
                if (pl->windowState != nullptr) pl->windowState->closeWindowExplicitly();
        splash = nullptr;
        startupWin = nullptr;
        window = nullptr;
        project = nullptr;
        LookAndFeel::setDefaultLookAndFeel (nullptr);
        laf = nullptr;
        Settings::get().saveIfNeeded();
       #if ! JUCE_DEBUG
        // (288, Crash reports/crash-2026-11-10_23-03-44: a third-party plug-in - soothe2 - threw from its own static
        // destructors while the process exited, after everything of ours was saved and closed.) Our state is on disk
        // here; the process ends without running other libraries' static destructors.
        std::fflush (nullptr);
        std::_Exit (getApplicationReturnValue());   // (independent test 2026-11-12: a failed self-test must not exit 0)
       #endif
    }

    // Cmd+Q / the Dock's Quit: ask about unsaved changes first (closing the window does the same)
    void systemRequestedQuit() override
    {
        if (RenderView::busy())             // (2026-11-14: quitting would destroy the project under the render)
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rendering", "A render is running. Quit when it has finished (or cancel it).");
            return;
        }
        if (window == nullptr || window->main == nullptr) { quit(); return; }
        if (ModalComponentManager::getInstance()->getNumModalComponents() > 0) return;   // (already asking)
        window->main->confirmDiscard ([] { JUCEApplication::getInstance()->quit(); });
    }

    void anotherInstanceStarted (const String& commandLine) override
    {
        auto arg = commandLine.unquoted().trim();
        if (arg.endsWithIgnoreCase (".maxs") && File (arg).existsAsFile() && project)
        {
            // (2026-11-14, review W2 / D9) a project double-clicked in Finder: unsaved work is asked about first (it was
            // dropped), and never while a render runs
            if (RenderView::busy()) { AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rendering", "A render is running. Open the project when it has finished."); return; }
            const File f (arg);
            if (window != nullptr && window->main != nullptr)
                window->main->confirmDiscard ([this, f] { if (project) project->openProject (f); });
            else
                project->openProject (f);
        }
    }

private:
    std::unique_ptr<MaxLookAndFeel> laf;
    std::unique_ptr<Project> project;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<SplashWindow> splash;
    bool isScanner = false;
    std::unique_ptr<te::Engine> labEngine;        // only in the Plugin Lab helper
};

START_JUCE_APPLICATION (MaxStudioApp)
