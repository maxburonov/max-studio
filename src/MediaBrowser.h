#pragma once
// included from Panels.h

//==============================================================================
// Media Browser (F5 / Y). Docked on the right of the arrange (or along the bottom).
//  Library  : one search for everything: sounds (loops, one-shots), MIDI and chord files, instruments, effects and
//             plug-in presets; by relevance (name, then the folders' words; lofi = lo-fi), a coloured icon per kind;
//             All / Loops / One-shots / Instruments / Effects / Plug-in presets / MIDI & chords / Favorites.
//  Actions  : right-click: a new track with the sound, at the playhead, a Sampler or Drum Kit track, Find similar,
//             favourites, rename, Show in Finder, info, Move to Trash; instruments / effects / presets go on tracks.
//  Places   : your shortcuts (sample folders, renders...) + built-in places + Recent.
//             "+ Add shortcut", right-click to rename / remove / reveal.
//  Files    : folders first, then audio and MIDI with length and BPM. Search looks
//             through all sub-folders. Filters: All / Loops / One-shots / MIDI.
//  Preview  : waveform (click = jump), Play / Stop, Loop, Auto-play, volume, info
//             (format, length, detected BPM and key). ↑↓ moves and plays, ↵ inserts.
//  Use      : drag to a track, or double-click / ↵ = on the selected track at the playhead.
class MediaBrowser : public Component,
                     public DragAndDropContainer,
                     private ListBoxModel,
                     private ChangeListener,
                     private AsyncUpdater,
                     private Timer
{
public:
    // the open project's file changed: "This project" and the search follow it (2026-12-24)
    void followProject()
    {
        const auto dir = project.hasFile() ? project.getFile().getParentDirectory() : File();
        if (dir == placesFor) return;
        placesFor = dir;
        buildPlaces();
    }
    // Settings changed auto-preview / loop
    void syncOptions()
    {
        autoB.setToggleState (Prefs::flag ("browserAuto"), dontSendNotification);
        loopB.setToggleState (Prefs::flag ("browserLoop"), dontSendNotification);
        if (readerSource) readerSource->setLooping (loopB.getToggleState());
    }

    MediaBrowser (Project& p) : project (p)
    {
        formatManager.registerBasicFormats();
        thumb.addChangeListener (this);
        project.engine.getDeviceManager().deviceManager.addAudioCallback (&player);
        player.setSource (&transport);

        for (auto* b : { &dockB, &closeB, &backB, &upB, &addPlaceB, &playB, &loopB, &autoB })
            addAndMakeVisible (b);
        dockB.setTooltip ("Dock on the right / at the bottom");
        dockB.onClick = [this] { Settings::get().setValue ("browserDock", isBottom() ? "right" : "bottom"); if (onDockChanged) onDockChanged(); };
        closeB.onClick = [this] { stopPreview(); if (onClose) onClose(); };
        backB.onClick = [this]
        {
            // (2026-12-26, tools-47) from the Library, Recent or Similar the last folder is the one to go back to
            const bool inFolder = category.isEmpty() && ! showingRecent && similarTo == File();
            if (inFolder && history.size() > 1) history.removeLast();
            else if (inFolder) return;
            if (! history.isEmpty()) open (history.getLast(), false);
        };
        upB.onClick = [this] { if (! searching() && folder.getParentDirectory() != folder) open (folder.getParentDirectory()); };
        addPlaceB.onClick = [this] { addShortcutDialog(); };
        playB.onClick = [this] { if (transport.isPlaying()) stopPreview(); else playPreview(); };
        loopB.setClickingTogglesState (true);
        loopB.setToggleState (Settings::get().getBoolValue ("browserLoop", false), dontSendNotification);
        loopB.onClick = [this] { Prefs::S().set ("browserLoop", loopB.getToggleState()); if (readerSource) readerSource->setLooping (loopB.getToggleState()); };
        autoB.setClickingTogglesState (true);
        autoB.setToggleState (Settings::get().getBoolValue ("browserAuto", true), dontSendNotification);
        autoB.onClick = [this] { Prefs::S().set ("browserAuto", autoB.getToggleState()); };
        addAndMakeVisible (songB);
        songB.setClickingTogglesState (true);
        songB.setToggleState (Settings::get().getBoolValue ("browserInSong", true), dontSendNotification);
        songB.setTooltip ("Loops and MIDI files play at the project's tempo (loops in its key too), in time with the song when it runs");
        songB.onClick = [this] { Settings::get().setValue ("browserInSong", songB.getToggleState()); if (current.existsAsFile()) { const bool was = transport.isPlaying(); select (File (current), was); } };
        backB.setTooltip ("Back"); upB.setTooltip ("Enclosing folder");

        addAndMakeVisible (volume);
        volume.setSliderStyle (Slider::LinearHorizontal);
        volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        volume.setRange (0.0, 1.0);
        volume.setValue (Settings::get().getDoubleValue ("browserVolume", 0.8), dontSendNotification);
        volume.onValueChange = [this] { transport.setGain ((float) volume.getValue()); Settings::get().setValue ("browserVolume", volume.getValue()); };
        volume.setTooltip ("Preview volume");
        transport.setGain ((float) volume.getValue());

        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty (String (CharPointer_UTF8 ("Search sounds, plug-ins, presets\xe2\x80\xa6")), P().text3);
        UI::styleField (search);
        search.onTextChange = [this] { startTimer (250); };   // search after typing pauses
        search.onEscapeKey = [this] { search.clear(); refresh(); };
        search.onReturnKey = [this] { refresh(); };

        StringArray filterNames { "All", "Loops", "One-shots", "MIDI" };
        for (auto& f : filterNames)
        {
            auto* b = filters.add (new UI::FlatButton (f));
            b->onClick = [this, f] { filterMode = f; for (auto* x : filters) x->setToggleState (x->getButtonText() == f, dontSendNotification); refresh(); };
            b->setToggleState (f == "All", dontSendNotification);
            addAndMakeVisible (b);
        }

        addAndMakeVisible (places);
        placesModel.owner = this;
        places.setModel (&placesModel);
        places.setRowHeight (22);
        places.setColour (ListBox::backgroundColourId, Colours::transparentBlack);
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (22);
        list.setMultipleSelectionEnabled (true);
        list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);

        infoThread.owner = this;
        anim.owner = this;
        infoThread.startThread (Thread::Priority::low);
        readAhead.startThread();
        watch.owner = this;
        buildPlaces();
        auto last = File (Settings::get().getValue ("browserFolder"));
        const auto saved = category;                 // (2026-12-26, c10-8: open() clears it; the Library's page was never opened again)
        open (last.isDirectory() ? last : (placeList.isEmpty() ? File::getSpecialLocation (File::userMusicDirectory) : placeList[0].dir));
        if (categories().contains (saved)) setCategory (saved);
    }

    ~MediaBrowser() override
    {
        ++similarGeneration();          // a Find similar still running stops
        infoThread.stopThread (2000);
        stopTimer();
        watch.stopTimer();
        anim.stopTimer();
        transport.setSource (nullptr);
        readAhead.stopThread (2000);
        player.setSource (nullptr);
        project.engine.getDeviceManager().deviceManager.removeAudioCallback (&player);
        thumb.removeChangeListener (this);
    }

    std::function<void()> onClose, onDockChanged;

    bool isBottom() const { return Settings::get().getValue ("browserDock", "right") == "bottom"; }

    void visibilityChanged() override
    {
        if (! isVisible()) { stopPreview(); watch.stopTimer(); return; }
        // (2026-12-26, tools-22) new sounds are found without a restart: an index older than 2 minutes is made again when the browser opens
        auto& ix = BrowserIndex::Index::get();
        if (ix.ready() && Time::getMillisecondCounter() - ix.builtAt.load() > 120000) ix.rebuild();
        watch.look(); watch.startTimer (5000);
    }
    // while the browser is open: the drives there are, and whether a render or a bounce has put a file into its folder (looked at off the
    // window's thread, every 5 s)
    struct Watch : public Timer
    {
        MediaBrowser* owner = nullptr;
        std::shared_ptr<std::atomic<bool>> busy = std::make_shared<std::atomic<bool>> (false);
        String drives, folders;
        void timerCallback() override { look(); }
        void look()
        {
            if (busy->exchange (true)) return;
            Array<File> dirs { Settings::userDir().getChildFile ("Renders") };
            if (owner->project.hasFile()) for (auto* n : { "Bounced", "Audio", "Audio Files" }) dirs.add (owner->project.getFile().getParentDirectory().getChildFile (n));
            Thread::launch ([dirs, b = busy, sp = Component::SafePointer<MediaBrowser> (owner)]
            {
                String d, f;
                for (auto& v : File ("/Volumes").findChildFiles (File::findDirectories, false)) d << v.getFileName() << "\n";
                for (auto& x : dirs) f << x.getFullPathName() << (x.isDirectory() ? x.getLastModificationTime().toMilliseconds() : (int64) 0) << "\n";
                MessageManager::callAsync ([d, f, b, sp]
                {
                    *b = false;
                    if (sp == nullptr) return;
                    auto& w = sp->watch;
                    const bool newDrive = w.drives.isNotEmpty() && w.drives != d, newFile = w.folders.isNotEmpty() && w.folders != f;
                    w.drives = d; w.folders = f;
                    if (newDrive) sp->buildPlaces(); else if (newFile) BrowserIndex::Index::get().rebuild();
                });
            });
        }
    } watch;

    //==============================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (isBottom() ? Rectangle<int> (0, 0, getWidth(), 1) : Rectangle<int> (0, 0, 1, getHeight()));
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText ("Browser", headerArea.withTrimmedLeft (10), Justification::centredLeft);

        // section labels
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        g.drawText ("Library", placesLabel, Justification::centredLeft);
        // breadcrumb
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        auto crumb = similarTo != File() ? String (CharPointer_UTF8 ("Similar to \xe2\x80\x9c")) + similarTo.getFileNameWithoutExtension() + String (CharPointer_UTF8 ("\xe2\x80\x9d")) + (similarBusy ? String (CharPointer_UTF8 ("  \xc2\xb7 listening\xe2\x80\xa6")) : String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (items.size()))
                   : category.isNotEmpty() ? category + String (CharPointer_UTF8 (" \xc2\xb7 ")) + (found > items.size() ? String (items.size()) + " of " + String (found) + " - type to narrow" : String (items.size())) + (searching() ? String (CharPointer_UTF8 (" \xc2\xb7 by relevance")) : String())
                                                 + (BrowserIndex::Index::get().ready() ? String() : String (CharPointer_UTF8 (" \xc2\xb7 indexing\xe2\x80\xa6")))
                   : searching() ? String (CharPointer_UTF8 ("Results in \xe2\x80\x9c")) + folder.getFileName() + String (CharPointer_UTF8 ("\xe2\x80\x9d \xc2\xb7 ")) + String (items.size())
                                 : (showingRecent ? String ("Recent") : folder.getFileName().isEmpty() ? folder.getFullPathName() : folder.getFileName());
        g.drawText (crumb, crumbArea, Justification::centredLeft, true);

        // preview card
        auto pr = previewArea.toFloat();
        g.setColour (c.bg0); g.fillRoundedRectangle (pr, 6.0f);
        auto wave = waveArea();
        if (current.existsAsFile())
        {
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (current.getFileName(), previewArea.reduced (8, 4).removeFromTop (16).withTrimmedRight (66), Justification::centredLeft, true);
            if (thumb.getTotalLength() > 0)
            {
                g.setColour (c.accent.withAlpha (0.85f));
                thumb.drawChannels (g, wave, 0.0, thumb.getTotalLength(), 0.95f);
                auto len = jmax (0.001, transport.getLengthInSeconds());
                auto x = (float) wave.getX() + (float) (transport.getCurrentPosition() / len) * (float) wave.getWidth();
                g.setColour (transport.isPlaying() ? Colours::white : c.text3);
                g.fillRect (x, (float) wave.getY(), 1.0f, (float) wave.getHeight());
            }
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (info, previewArea.reduced (8, 4).removeFromBottom (14), Justification::centredLeft, true);
        }
        else
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText (info.isNotEmpty() ? info : String (CharPointer_UTF8 ("Select a sound to hear it \xc2\xb7 drag it onto a track")),
                              previewArea.reduced (12, 0).withTrimmedBottom (50), Justification::centred, 3);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (isBottom() ? 0 : 1, 0);
        headerArea = r.removeFromTop (30);
        {
            auto h = headerArea.reduced (6, 4);
            closeB.setBounds (h.removeFromRight (24)); h.removeFromRight (4);
            dockB.setBounds (h.removeFromRight (24));
        }
        r.reduce (8, 4);
        if (isBottom())
        {
            // places | files | preview
            auto left = r.removeFromLeft (jlimit (150, 220, r.getWidth() / 5));
            layoutPlaces (left, left.getHeight());
            r.removeFromLeft (8);
            auto right = r.removeFromRight (jlimit (240, 380, r.getWidth() / 3));
            layoutPreview (right);
            r.removeFromRight (8);
            layoutFiles (r);
        }
        else
        {
            layoutPlaces (r.removeFromTop (jmin (placesHeight(), r.getHeight() * 2 / 5)), 0);
            r.removeFromTop (6);
            layoutPreview (r.removeFromBottom (128));
            r.removeFromBottom (6);
            layoutFiles (r);
        }
    }

    Component& keyTarget() { return list; }         // (2026-12-26, control-1) after a click on one of the browser's buttons the list has the keyboard
    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::returnKey) { insertSelected(); return true; }
        if (k == KeyPress::backspaceKey) { upB.triggerClick(); return true; }
        if (k == KeyPress::escapeKey) { stopPreview(); return true; }
        return false;
    }

private:
    //==============================================================================
    struct Place { String name; File dir; bool user = false; bool recent = false; };
    enum class Kind { dir, audio, midi, instrument, effect, preset };
    struct Item
    {
        File file; bool isDir = false;
        Kind kind = Kind::audio;
        PluginChoice plugin;                 // instrument / effect / preset's plugin
        String title, presetPlugin;          // preset: its name and the plugin's name
        int builtinPreset = -1;              // a built-in plugin's own preset (index), or -1
        File presetFile;                     // a saved preset (.maxpreset)
        int score = 0;
    };
    static const StringArray& categories()
    {
        static const StringArray c { "All", "Loops", "One-shots", "Instruments", "Effects", "Plug-in presets", "MIDI & chords", "Favorites" };
        return c;
    }
    static Colour kindColour (Kind k)
    {
        switch (k)
        {
            case Kind::instrument: case Kind::midi: return Colour (0xff3fbf6a);
            case Kind::effect: return Colour (0xffff4fa0);
            case Kind::preset: return Colour (0xff9b7bff);
            case Kind::dir: return P().text2;          // (2026-12-26, design-38: orange is Solo and warnings)
            default: return Colour (0xff3b8eea);
        }
    }
    String category = Settings::get().getValue ("browserCategory", "All");     // "" = browsing a folder (Locations)
    File similarTo;                                                             // Find similar: the sound
    bool similarBusy = false;
    Array<Item> similarItems;
    int found = 0;                                                              // Library: how many there are in all (the list shows 20 000 at most)
    TimeSliceThread readAhead { "Browser preview read-ahead" };                 // (tools-49) a sleeping drive must not hold up the audio
    StringArray favourites() const { return StringArray::fromLines (Settings::get().getValue ("browserFavs")); }
    static String idOf (const Item& it)
    {
        switch (it.kind)
        {
            case Kind::instrument: case Kind::effect: return "plugin:" + it.plugin.id;
            case Kind::preset: return "preset:" + it.plugin.id + ":" + it.title;
            default: return it.file.getFullPathName();
        }
    }
    void toggleFavourite (const Item& it)
    {
        auto f = favourites(); auto id = idOf (it);
        if (f.contains (id)) f.removeString (id); else f.add (id);
        f.removeEmptyStrings();
        Settings::get().setValue ("browserFavs", f.joinIntoString ("\n"));
        refresh();
    }
public:
    // a new instrument track named after the instrument (set by the main window)
    static inline std::function<te::Track* (const String&)> makeInstrumentTrack;
private:
    struct FileInfo { double seconds = -1; double bpm = 0; int channels = 0; bool done = false; };

    Project& project;
    AudioFormatManager formatManager;
    AudioThumbnailCache thumbCache { 32 };
    AudioThumbnail thumb { 512, formatManager, thumbCache };
    AudioSourcePlayer player;
    AudioTransportSource transport;
    BrowserPreview::Result made; double madeQuarter = 0;           // (tools-64) the sound made for the song (tempo, key) or from a MIDI file; empty: the file itself plays
    std::shared_ptr<std::atomic<int>> previewNo = std::make_shared<std::atomic<int>> (0);
    bool playMade = false;                                          // it starts when it is made
    bool withSong = false; int songFixes = 0; std::vector<double> songOff;      // it plays along with the running song
    std::unique_ptr<PositionableAudioSource> readerSource;

    UI::FlatButton dockB { CharPointer_UTF8 ("\xe2\x87\x84") }, closeB { CharPointer_UTF8 ("\xc3\x97") },
                   backB { CharPointer_UTF8 ("\xe2\x97\x80") }, upB { CharPointer_UTF8 ("\xe2\x96\xb2") },
                   addPlaceB { CharPointer_UTF8 ("+ Add shortcut") },
                   playB { CharPointer_UTF8 ("\xe2\x96\xb6  Play") }, loopB { CharPointer_UTF8 ("\xe2\x9f\xb2 Loop") }, autoB { "Auto-play" }, songB { "In song" };
    Slider volume;
    TextEditor search;
    OwnedArray<UI::FlatButton> filters;
    String filterMode = "All";
    ListBox places, list;
    Rectangle<int> headerArea, placesLabel, crumbArea, previewArea;

    Array<Place> placeList;
    File folder, current;
    bool showingRecent = false;
    Array<File> history;
    Array<Item> items;
    String info;

    CriticalSection infoLock;
    std::map<String, FileInfo> infoCache;
    StringArray infoQueue;

    std::unique_ptr<FileChooser> chooser;

    static bool isAudio (const File& f) { return f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;caf"); }
    static bool isMidi (const File& f)  { return f.hasFileExtension ("mid;midi"); }
    // the most specific place that contains the open folder
    int activePlace() const
    {
        int best = -1, bestLen = -1;
        for (int i = 0; i < placeList.size(); ++i)
        {
            auto& pl = placeList.getReference (i);
            if (pl.recent || ! pl.dir.isDirectory()) continue;
            if ((folder == pl.dir || folder.isAChildOf (pl.dir)) && pl.dir.getFullPathName().length() > bestLen)
            { best = i; bestLen = pl.dir.getFullPathName().length(); }
        }
        return best;
    }

    bool searching() const { return search.getText().trim().isNotEmpty(); }

    int placesHeight() const { return 18 + (categories().size() + 1 + placeList.size()) * places.getRowHeight() + 28; }

    void layoutPlaces (Rectangle<int> r, int)
    {
        placesLabel = r.removeFromTop (18);
        addPlaceB.setBounds (r.removeFromBottom (24).removeFromLeft (130));
        r.removeFromBottom (4);
        // whole rows only (a row cut in half looked broken; it scrolls for the rest)
        const int rh = places.getRowHeight();
        places.setBounds (r.withHeight (jmax (rh, r.getHeight() / rh * rh)));
    }

    void layoutFiles (Rectangle<int> r)
    {
        auto nav = r.removeFromTop (24);
        backB.setBounds (nav.removeFromLeft (26)); nav.removeFromLeft (3);
        upB.setBounds (nav.removeFromLeft (26)); nav.removeFromLeft (8);
        crumbArea = nav;
        r.removeFromTop (5);
        search.setBounds (r.removeFromTop (26));
        r.removeFromTop (5);
        // the type filters belong to folder browsing; the Library has its own categories
        const bool lib = category.isNotEmpty() || similarTo != File();
        for (auto* b : filters) b->setVisible (! lib);
        if (! lib)
        {
            auto fr = r.removeFromTop (22);
            auto w = fr.getWidth() / jmax (1, filters.size());
            for (auto* b : filters) b->setBounds (fr.removeFromLeft (w).reduced (1, 0));
            r.removeFromTop (5);
        }
        upB.setEnabled (! lib); 
        list.setBounds (r);
    }

    void layoutPreview (Rectangle<int> r)
    {
        previewArea = r;
        songB.setBounds (r.reduced (6, 3).removeFromTop (18).removeFromRight (62));
        auto row = r.reduced (8, 0).removeFromBottom (22 + 18).removeFromTop (22);
        playB.setBounds (row.removeFromLeft (70)); row.removeFromLeft (4);
        loopB.setBounds (row.removeFromLeft (60)); row.removeFromLeft (4);
        autoB.setBounds (row.removeFromLeft (76)); row.removeFromLeft (6);
        volume.setBounds (row);
    }

    Rectangle<int> waveArea() const
    {
        return previewArea.reduced (8, 0).withTrimmedTop (22).withTrimmedBottom (22 + 18 + 4);
    }

    //==============================================================================
    // Places
    void buildPlaces()
    {
        placeList.clear();
        for (auto line : StringArray::fromLines (Settings::get().getValue ("browserShortcuts")))
        {
            auto name = line.upToFirstOccurrenceOf ("|", false, false), path = line.fromFirstOccurrenceOf ("|", false, false);
            if (File (path).isDirectory()) placeList.add ({ name, File (path), true });
        }
        // older versions kept extra roots here
        for (auto s : StringArray::fromLines (Settings::get().getValue ("browserRoots")))
            if (File (s).isDirectory())
            {
                bool have = false;
                for (auto& pl : placeList) if (pl.dir == File (s)) have = true;
                if (! have) placeList.add ({ File (s).getFileName(), File (s), true });
            }
        auto renders = Settings::userDir().getChildFile ("Renders");
        renders.createDirectory();
        placeList.add ({ "Max Studio Samples", Settings::samplesDir() });
        placeList.add ({ "Renders", renders });
        if (project.hasFile()) placeList.add ({ "This project", project.getFile().getParentDirectory() });
        placeList.add ({ "Music", File::getSpecialLocation (File::userMusicDirectory) });
        placeList.add ({ "Desktop", File::getSpecialLocation (File::userDesktopDirectory) });
        placeList.add ({ "Downloads", File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads") });
        for (auto v : File ("/Volumes").findChildFiles (File::findDirectories, false))
            if (v.getFileName() != "Macintosh HD") placeList.add ({ v.getFileName(), v });
        placeList.add ({ "Recent", {}, false, true });
        places.updateContent(); places.repaint();
        {
            Array<File> roots;
            for (auto& pl : placeList) if (pl.user && pl.dir.isDirectory()) roots.add (pl.dir);
            roots.add (Settings::samplesDir());
            roots.add (renders);
            // (2026-12-25) the user's sample folders on other drives ("/Volumes/T9/MAX SAMPLES") are searched too, without a shortcut to them
            for (auto v : File ("/Volumes").findChildFiles (File::findDirectories, false))
                if (v.getFileName() != "Macintosh HD") for (auto d : v.findChildFiles (File::findDirectories, false, "*sample*")) roots.addIfNotAlreadyThere (d);
            if (project.hasFile()) roots.add (project.getFile().getParentDirectory());
            BrowserIndex::Index::get().onChanged = [sp = Component::SafePointer<MediaBrowser> (this)] { if (sp != nullptr && sp->category.isNotEmpty()) sp->refreshKeeping(); };
            BrowserIndex::Index::get().setRoots (roots);
        }
        resized();
    }

    void saveShortcuts()
    {
        StringArray s;
        for (auto& pl : placeList) if (pl.user) s.add (pl.name + "|" + pl.dir.getFullPathName());
        // (2026-12-24) the ones on a drive that is not here now are kept as they were
        for (auto line : StringArray::fromLines (Settings::get().getValue ("browserShortcuts")))
            if (const auto path = line.fromFirstOccurrenceOf ("|", false, false); path.isNotEmpty() && ! File (path).isDirectory()) s.addIfNotAlreadyThere (line);
        Settings::get().setValue ("browserShortcuts", s.joinIntoString ("\n"));
        Settings::get().removeValue ("browserRoots");
    }

    void addShortcut (const File& d)
    {
        for (auto& pl : placeList) if (pl.user && pl.dir == d) return;
        int at = 0;
        while (at < placeList.size() && placeList[at].user) ++at;
        placeList.insert (at, { d.getFileName(), d, true });
        saveShortcuts();
        buildPlaces();
    }

    void addShortcutDialog()
    {
        chooser = std::make_unique<FileChooser> ("Add a folder to Places (samples, renders...)", folder.isDirectory() ? folder : File::getSpecialLocation (File::userHomeDirectory));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            if (fc.getResult().isDirectory()) { addShortcut (fc.getResult()); open (fc.getResult()); }
        });
    }

    struct PlacesModel : public ListBoxModel
    {
        MediaBrowser* owner = nullptr;
        static void sign (Graphics& g, const String& name, Rectangle<float> r, Colour ink)
        {
            g.setColour (ink);
            g.strokePath (UI::menuGlyph (name), PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::scale (r.getWidth() / 16.0f).translated (r.getX(), r.getY()));
        }
        int getNumRows() override { return categories().size() + 1 + owner->placeList.size(); }
        void paintListBoxItem (int rowIn, Graphics& g, int w, int h, bool) override
        {
            auto& c = P();
            const int nc = categories().size();
            if (rowIn < nc)
            {
                const bool on = owner->category == categories()[rowIn] && owner->similarTo == File();
                if (on) { g.setColour (c.headerSel); g.fillRoundedRectangle (2.0f, 1.0f, w - 4.0f, h - 2.0f, 4.0f); }
                // (2026-12-26, design-38: eight equal dots said nothing) a sign per kind, one ink
                const auto ink = on ? c.text : c.text2;
                const auto box = Rectangle<float> (6.0f, h * 0.5f - 7.0f, 14.0f, 14.0f);
                if (rowIn == 0 || rowIn == 1 || rowIn == 7) sign (g, rowIn == 0 ? "icons" : rowIn == 1 ? "refresh" : "star", box, ink);
                else drawKindIcon (g, rowIn == 2 ? Kind::audio : rowIn == 3 ? Kind::instrument : rowIn == 4 ? Kind::effect : rowIn == 5 ? Kind::preset : Kind::midi, box, ink);
                g.setColour (on ? c.text : c.text.withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (12.0f), on ? Font::bold : Font::plain));
                g.drawText (categories()[rowIn], 26, 0, w - 30, h, Justification::centredLeft, true);
                return;
            }
            if (rowIn == nc)
            {
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText ("Locations", 6, 0, w - 8, h, Justification::bottomLeft);
                return;
            }
            const int row = rowIn - nc - 1;
            if (! isPositiveAndBelow (row, owner->placeList.size())) return;
            auto& pl = owner->placeList.getReference (row);
            bool active = owner->category.isEmpty() && (pl.recent ? owner->showingRecent : (! owner->showingRecent && row == owner->activePlace()));
            if (active) { g.setColour (c.headerSel); g.fillRoundedRectangle (2.0f, 1.0f, w - 4.0f, h - 2.0f, 4.0f); }
            sign (g, pl.recent ? "clock" : pl.user ? "star" : "folder", { 6.0f, h * 0.5f - 7.0f, 14.0f, 14.0f }, active ? c.text : c.text2);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), pl.user ? Font::bold : Font::plain));
            g.drawText (pl.name, 26, 0, w - 30, h, Justification::centredLeft, true);
        }
        void listBoxItemClicked (int rowIn, const MouseEvent& e) override
        {
            const int nc = categories().size();
            if (rowIn < nc) { owner->setCategory (categories()[rowIn]); return; }
            const int row = rowIn - nc - 1;
            if (! isPositiveAndBelow (row, owner->placeList.size())) return;
            if (e.mods.isPopupMenu()) { owner->placeMenu (row); return; }          // (tools-46: the page stays as it is)
            owner->category = {}; owner->similarTo = File();
            Settings::get().setValue ("browserCategory", String());
            auto pl = owner->placeList[row];
            if (pl.recent) owner->openRecent(); else owner->open (pl.dir);
        }
    } placesModel;

    void placeMenu (int row)
    {
        auto pl = placeList[row];
        PopupMenu m;
        if (pl.user)
        {
            m.addItem ("Rename", [this, row]
            {
                auto* w = new AlertWindow ("Rename shortcut", {}, MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", placeList[row].name);
                w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
                w->enterModalState (true, ModalCallbackFunction::create ([this, w, row] (int r)
                {
                    if (r == 1 && isPositiveAndBelow (row, placeList.size()))
                    { placeList.getReference (row).name = w->getTextEditorContents ("name"); saveShortcuts(); places.repaint(); }
                }), true);
            });
            m.addItem ("Move Up", row > 0, false, [this, row] { placeList.swap (row, row - 1); saveShortcuts(); places.repaint(); });
            m.addItem ("Remove Shortcut", [this, row] { placeList.remove (row); saveShortcuts(); buildPlaces(); });
        }
        else if (! pl.recent) m.addItem ("Add to Shortcuts", [this, pl] { addShortcut (pl.dir); });
        if (pl.dir.isDirectory()) m.addItem ("Reveal in Finder", [pl] { pl.dir.revealToUser(); });
        m.addItem ("Refresh (look for new sounds)", [this] { buildPlaces(); BrowserIndex::Index::get().rebuild(); refresh(); });
        if (pl.recent) m.addItem ("Clear recent", [this] { Settings::get().removeValue ("browserRecent"); if (showingRecent) openRecent(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&places).withMousePosition());
    }

    void setCategory (const String& c)
    {
        category = c; similarTo = File();
        Settings::get().setValue ("browserCategory", c);
        refresh();
    }

    //==============================================================================
    // Files
    void open (const File& dir, bool remember = true)
    {
        if (! dir.isDirectory()) return;
        showingRecent = false;
        category = {}; similarTo = File();
        folder = dir;
        if (remember && (history.isEmpty() || history.getLast() != dir)) history.add (dir);
        Settings::get().setValue ("browserFolder", dir.getFullPathName());
        Settings::get().setValue ("browserCategory", String());          // (c10-8: the folder is the page now, whichever way it was opened)
        search.clear();
        refresh();
    }

    void openRecent()
    {
        showingRecent = true;
        category = {}; similarTo = File();
        search.clear();
        refresh();
    }

    static void pushRecent (const File& f)
    {
        auto list = StringArray::fromLines (Settings::get().getValue ("browserRecent"));
        list.removeString (f.getFullPathName());
        list.insert (0, f.getFullPathName());
        while (list.size() > 40) list.remove (list.size() - 1);
        Settings::get().setValue ("browserRecent", list.joinIntoString ("\n"));
    }

    bool passesFilter (const File& f)
    {
        if (filterMode == "MIDI") return isMidi (f);
        if (filterMode == "All") return isAudio (f) || isMidi (f);
        if (! isAudio (f)) return false;
        auto inf = infoFor (f);
        auto n = f.getFileName().toLowerCase();
        bool loopName = n.contains ("loop") || n.contains ("bpm");
        if (filterMode == "Loops")     return loopName || (inf.done && inf.seconds >= 1.5);
        if (filterMode == "One-shots") return ! loopName && (! inf.done || inf.seconds < 1.5);
        return true;
    }

    std::shared_ptr<std::atomic<int>> searchNo = std::make_shared<std::atomic<int>> (0);
    File placesFor;
    void refresh()
    {
        stopTimer();
        ++*searchNo;                      // (a search still running is not wanted any more)
        rowWhenFound = File();
        items.clear();
        resized();
        // (2026-12-26, tools-23) the search works in Find similar and in Recent too
        auto typed = StringArray::fromTokens (search.getText().toLowerCase(), " ", {}); typed.removeEmptyStrings();
        auto matches = [&typed] (const File& f) { const auto n = f.getFullPathName().toLowerCase(); for (auto& w : typed) if (! n.contains (w)) return false; return true; };
        if (similarTo != File())
        {
            for (auto& it : similarItems) if (matches (it.file)) items.add (it);
            list.updateContent(); list.deselectAllRows(); list.repaint(); places.repaint(); repaint();
            return;
        }
        if (category.isNotEmpty())
        {
            libraryRefresh();
            list.updateContent(); list.deselectAllRows(); list.repaint(); places.repaint(); repaint();
            return;
        }
        if (showingRecent)
        {
            for (auto s : StringArray::fromLines (Settings::get().getValue ("browserRecent")))
                if (File (s).existsAsFile() && matches (File (s)) && passesFilter (File (s))) items.add ({ File (s), false });
        }
        else if (searching())
        {
            auto words = StringArray::fromTokens (search.getText().toLowerCase(), " ", {});
            words.removeEmptyStrings();
            // (2026-12-24) the disk is read on its own thread: up to 40 000 files were gone through on the window's
            const int mine = ++*searchNo;
            Thread::launch ([no = searchNo, mine, words, dir = folder, sp = Component::SafePointer<MediaBrowser> (this)]
            {
                Array<File> found;
                int seen = 0;
                for (const auto& entry : RangedDirectoryIterator (dir, true, "*", File::findFiles))
                {
                    if (++seen > 40000 || found.size() >= 6000 || no->load() != mine) break;
                    auto f = entry.getFile();
                    auto name = f.getFileName().toLowerCase();
                    bool ok = true;
                    for (auto& w : words) if (! name.contains (w)) { ok = false; break; }
                    if (ok) found.add (f);
                }
                MessageManager::callAsync ([no, mine, found, sp]
                {
                    if (sp == nullptr || no->load() != mine) return;
                    for (auto& f : found) { if (sp->items.size() >= 3000) break; if (sp->passesFilter (f)) sp->items.add ({ f, false }); }
                    sp->list.updateContent(); sp->list.repaint(); sp->repaint();
                    if (const auto row = std::exchange (sp->rowWhenFound, File()); row != File() && sp->list.getNumSelectedRows() == 0) sp->chooseQuietly (row, true);
                });
            });
        }
        else
        {
            Array<File> dirs, files;
            for (const auto& entry : RangedDirectoryIterator (folder, false, "*", File::findFilesAndDirectories))
            {
                auto f = entry.getFile();
                if (f.getFileName().startsWithChar ('.')) continue;
                if (entry.isDirectory()) dirs.add (f);
                else if (passesFilter (f)) files.add (f);
            }
            auto byName = [] (const File& a, const File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; };
            std::sort (dirs.begin(), dirs.end(), byName);
            std::sort (files.begin(), files.end(), byName);
            for (auto& d : dirs) items.add ({ d, true });
            for (auto& f : files) items.add ({ f, false });
        }
        list.updateContent();
        list.deselectAllRows();
        list.repaint();
        places.repaint();
        repaint();
    }

    void timerCallback() override
    {
        stopTimer();
        if (std::exchange (keepRow, false)) refreshKeeping(); else refresh();
    }
    // the list made again without the user asking: the same sound stays chosen (and is not played again)
    void refreshKeeping()
    {
        const int r = list.getSelectedRow();
        const File keep = isPositiveAndBelow (r, items.size()) ? items.getReference (r).file : rowWhenFound;
        refresh();
        if (keep == File()) return;
        // (2026-12-26, c10-14) a search in a folder fills the list later: the row is chosen then
        if (category.isEmpty() && similarTo == File() && ! showingRecent && searching()) rowWhenFound = keep;
        else chooseQuietly (keep, true);
    }
    File rowWhenFound;
    void chooseQuietly (const File& f, bool stay = false)
    {
        for (int i = 0; i < items.size(); ++i)
            if (items.getReference (i).file == f) { const ScopedValueSetter<bool> q (quiet, true); list.selectRow (i, stay); break; }
    }
    bool keepRow = false, quiet = false;

    // Library: everything that matches, by relevance
    void libraryRefresh()
    {
        const auto words = BrowserIndex::queryWords (search.getText());
        const auto favs = favourites();
        const bool fav = category == "Favorites";
        auto add = [this] (Item it) { items.add (std::move (it)); };
        // sounds and MIDI
        if (category == "All" || category == "Loops" || category == "One-shots" || category == "MIDI & chords" || fav)
            for (auto& e : BrowserIndex::Index::get().snapshot())
            {
                if (fav && ! favs.contains (e.file.getFullPathName())) continue;
                if (category == "MIDI & chords" && ! e.midi) continue;
                const bool loop = (" " + e.hay).contains (" loop") || e.name.contains ("bpm");
                if (category == "Loops" && (e.midi || ! loop)) continue;
                if (category == "One-shots" && (e.midi || loop)) continue;
                const int sc = BrowserIndex::score (e, words);
                if (sc == 0) continue;
                Item it; it.file = e.file; it.kind = e.midi ? Kind::midi : Kind::audio; it.score = sc; it.title = e.file.getFileNameWithoutExtension();
                add (it);
            }
        // instruments and effects
        if (category == "All" || category == "Instruments" || category == "Effects" || category == "Plug-in presets" || fav)
        {
            const auto all = PluginChoice::all (project.engine, true);          // (tools-27: that list is kept there, and made again when a plug-in is scanned)
            for (auto& c : all)
            {
                BrowserIndex::Entry e; e.name = c.name.toLowerCase();
                StringArray nw; for (auto& w : BrowserIndex::wordsOf (c.name)) nw.add (BrowserIndex::canonical (w));
                StringArray fw; for (auto& w : BrowserIndex::wordsOf (c.maker + " " + c.category + (c.isInstrument ? " instrument synth" : " effect"))) fw.add (BrowserIndex::canonical (w));
                e.hay = nw.joinIntoString (" ") + "|" + fw.joinIntoString (" ");
                if (category != "Plug-in presets")
                {
                    const bool want = category == "All" || fav || (category == "Instruments") == c.isInstrument;
                    if (want && (! fav || favs.contains ("plugin:" + c.id)))
                        if (const int sc = BrowserIndex::score (e, words); sc > 0)
                        { Item it; it.kind = c.isInstrument ? Kind::instrument : Kind::effect; it.plugin = c; it.title = c.name; it.score = sc; add (it); }
                }
                // its presets: Max Studio's own plugins' built-in ones, and the ones you saved
                if (category == "Instruments" || category == "Effects") continue;
                StringArray names; Array<File> filesOf; Array<int> builtin;
                if (c.xmlType == MaxVerbPlugin::xmlTypeName) { int i = 0; for (auto& pr : MaxVerbPlugin::presets()) { names.add (pr.name); filesOf.add ({}); builtin.add (i++); } }
                if (c.xmlType == MaxCompPlugin::xmlTypeName) { int i = 0; for (auto& pr : MaxCompPlugin::presets()) { names.add (pr.name); filesOf.add ({}); builtin.add (i++); } }
                if (c.xmlType == MaxRemixPlugin::xmlTypeName) { int i = 0; for (auto& pr : MaxRemixPlugin::presets()) { names.add (pr.name); filesOf.add ({}); builtin.add (i++); } }
                if (c.xmlType == te::ExternalPlugin::xmlTypeName)
                    for (auto& pf : PluginPresets::list (c.desc)) { names.add (pf.getFileNameWithoutExtension()); filesOf.add (pf); builtin.add (-1); }
                for (int i = 0; i < names.size(); ++i)
                {
                    if (fav && ! favs.contains ("preset:" + c.id + ":" + names[i])) continue;
                    BrowserIndex::Entry pe; pe.name = names[i].toLowerCase();
                    StringArray pw; for (auto& w : BrowserIndex::wordsOf (names[i])) pw.add (BrowserIndex::canonical (w));
                    pe.hay = pw.joinIntoString (" ") + "|" + e.hay.replace ("|", " ") + " preset";
                    if (const int sc = BrowserIndex::score (pe, words); sc > 0)
                    {
                        Item it; it.kind = Kind::preset; it.plugin = c; it.title = names[i]; it.presetPlugin = c.name;
                        it.builtinPreset = builtin[i]; it.presetFile = filesOf[i]; it.score = sc; add (it);
                    }
                }
            }
        }
        // best first; with no words: instruments, effects, presets, then sounds, A-Z
        auto rank = [] (Kind k) { return k == Kind::instrument ? 0 : k == Kind::effect ? 1 : k == Kind::preset ? 2 : 3; };
        std::stable_sort (items.begin(), items.end(), [&] (const Item& a, const Item& b)
        {
            if (a.score != b.score) return a.score > b.score;
            if (words.isEmpty() && rank (a.kind) != rank (b.kind)) return rank (a.kind) < rank (b.kind);
            return a.title.compareNatural (b.title) < 0;
        });
        found = items.size();                  // (2026-12-26, tools-25: it was cut at 800 and that was called the number there are)
        if (items.size() > 20000) items.removeRange (20000, items.size() - 20000);
    }

    // Find similar: the nearest sounds of the same kind (loop / one-shot), worked out in the background
    // (shared by the search threads; made once, never destroyed, so a thread still running at quit is safe)
    static std::atomic<int>& similarGeneration() { static auto* g = new std::atomic<int> (0); return *g; }
    void findSimilar (const File& f)
    {
        similarTo = f; similarBusy = true; similarItems.clear();
        refresh();
        auto entries = BrowserIndex::Index::get().snapshot();
        // one search at a time: a newer one (or closing the browser) stops the older
        const int gen = ++similarGeneration();
        Thread::launch ([sp = Component::SafePointer<MediaBrowser> (this), f, gen, entries = std::move (entries)]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            auto& cache = BrowserIndex::FeatureCache::get();         // (309) kept on disk: the library is listened to once
            auto feat = [&] (const File& x)
            {
                BrowserIndex::Features ft;
                if (cache.find (x, ft)) return ft;
                ft = BrowserIndex::featuresOf (x, fm);
                cache.put (x, ft);
                return ft;
            };
            const auto me = feat (f);
            const bool loop = f.getFileName().toLowerCase().contains ("loop") || me.seconds > 2.5f;
            std::vector<std::pair<float, File>> near;
            // the best so far, shown while the rest is still being listened to (the first time a big library takes a while)
            auto post = [&] (bool done)
            {
                auto sorted = near;
                std::sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.first < b.first; });
                Array<Item> out;
                for (size_t i = 0; i < sorted.size() && i < 60; ++i) { Item it; it.file = sorted[i].second; it.kind = Kind::audio; it.title = it.file.getFileNameWithoutExtension(); out.add (it); }
                MessageManager::callAsync ([sp, f, out, done]
                {
                    if (sp == nullptr || sp->similarTo != f) return;
                    sp->similarItems = out; sp->similarBusy = ! done;
                    sp->refreshKeeping();          // (2026-12-26, c10-13)
                });
            };
            int looked = 0, fresh = 0;
            for (auto& e : entries)
            {
                if (e.midi || e.file == f) continue;
                if (++looked > 40000 || similarGeneration().load() != gen) break;
                BrowserIndex::Features ft;
                if (! cache.find (e.file, ft)) { ft = BrowserIndex::featuresOf (e.file, fm); cache.put (e.file, ft); if (++fresh % 400 == 0) post (false); }
                if (! ft.ok || (ft.seconds > 2.5f) != loop) continue;
                near.push_back ({ BrowserIndex::distance (me, ft), e.file });
            }
            cache.save();
            if (similarGeneration().load() != gen) return;
            post (true);
        });
    }

    // length / BPM, read in the background for the rows you see
    FileInfo infoFor (const File& f)
    {
        const ScopedLock sl (infoLock);
        auto key = f.getFullPathName();
        auto it = infoCache.find (key);
        if (it != infoCache.end()) return it->second;
        infoCache[key] = {};
        infoQueue.add (key);
        infoThread.notify();
        return {};
    }

    struct InfoThread : public Thread
    {
        InfoThread() : Thread ("browser info") {}
        MediaBrowser* owner = nullptr;
        void run() override
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            while (! threadShouldExit())
            {
                String next;
                {
                    const ScopedLock sl (owner->infoLock);
                    if (! owner->infoQueue.isEmpty()) { next = owner->infoQueue[0]; owner->infoQueue.remove (0); }
                }
                if (next.isEmpty()) { wait (500); continue; }
                FileInfo fi; fi.done = true;
                File f (next);
                if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (f) })
                {
                    fi.seconds = r->lengthInSamples / jmax (1.0, r->sampleRate);
                    fi.channels = (int) r->numChannels;
                }
                Warp::Info wi; wi.length = fi.seconds; Warp::fromName (f.getFileNameWithoutExtension(), wi);
                fi.bpm = wi.bpm;
                {
                    const ScopedLock sl (owner->infoLock);
                    owner->infoCache[next] = fi;
                }
                owner->triggerAsyncUpdate();
            }
        }
    } infoThread;

    void handleAsyncUpdate() override
    {
        list.repaint();
        // (2026-12-26, tools-24) Loops / One-shots in a folder go by the length, which is read meanwhile: the list is made again when all are read
        if (category.isNotEmpty() || similarTo != File() || (filterMode != "Loops" && filterMode != "One-shots") || isTimerRunning()) return;
        { const ScopedLock sl (infoLock); if (! infoQueue.isEmpty()) return; }
        keepRow = true;
        startTimer (300);
    }

    int getNumRows() override { return items.size(); }

    static Kind kindOf (const Item& it)
    {
        if (it.isDir) return Kind::dir;
        if (it.kind == Kind::instrument || it.kind == Kind::effect || it.kind == Kind::preset) return it.kind;
        return isMidi (it.file) ? Kind::midi : Kind::audio;
    }
    static bool isFileItem (const Item& it) { auto k = kindOf (it); return k == Kind::audio || k == Kind::midi; }

    // a small glyph per kind on a tinted tile
    static void drawKindIcon (Graphics& g, Kind k, Rectangle<float> r, Colour single = {})      // (single: one plain ink, no tile)
    {
        auto col = single.isTransparent() ? kindColour (k) : single;
        if (single.isTransparent()) { g.setColour (col.withAlpha (k == Kind::dir ? 0.0f : 0.18f)); g.fillRoundedRectangle (r, 3.5f); }
        g.setColour (col);
        auto c = r.getCentre();
        const float u = r.getWidth() / 14.0f;
        switch (k)
        {
            case Kind::dir:
            { Path p; p.addTriangle (c.x - 2.5f * u, c.y - 4 * u, c.x - 2.5f * u, c.y + 4 * u, c.x + 3.5f * u, c.y); g.fillPath (p); break; }
            case Kind::audio:
                for (int i = 0; i < 5; ++i)
                { const float hh[] = { 3, 7, 10, 6, 4 }; g.fillRoundedRectangle (c.x - 4.5f * u + i * 2.2f * u, c.y - hh[i] * 0.5f * u, 1.4f * u, hh[i] * u, 0.6f * u); }
                break;
            case Kind::midi:
                for (int i = 0; i < 3; ++i) g.fillRect (c.x - 4.5f * u + i * 3.3f * u, c.y - (2 - i) * 2.2f * u, 2.8f * u, 1.6f * u);
                break;
            case Kind::instrument:
                g.drawRoundedRectangle (r.reduced (3.0f * u), u, 1.1f);
                for (int i = 1; i < 4; ++i) g.fillRect (r.getX() + 3 * u + i * 2.0f * u, r.getY() + 3 * u, 1.0f * u, 4.0f * u);
                break;
            case Kind::effect:
                for (int i = 0; i < 3; ++i)
                {
                    const float x = c.x - 3.5f * u + i * 3.5f * u, y = c.y + (i == 1 ? 2.0f : -1.5f) * u;
                    g.fillRect (x - 0.5f * u, r.getY() + 2.5f * u, 1.0f * u, r.getHeight() - 5 * u);
                    g.fillEllipse (x - 1.4f * u, y - 1.4f * u, 2.8f * u, 2.8f * u);
                }
                break;
            case Kind::preset:
            {
                Path p; p.startNewSubPath (c.x - 3 * u, c.y - 4.5f * u); p.lineTo (c.x + 3 * u, c.y - 4.5f * u);
                p.lineTo (c.x + 3 * u, c.y + 4.5f * u); p.lineTo (c.x, c.y + 2.2f * u); p.lineTo (c.x - 3 * u, c.y + 4.5f * u); p.closeSubPath();
                g.fillPath (p); break;
            }
        }
    }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
    {
        if (! isPositiveAndBelow (row, items.size())) return;
        auto& c = P();
        auto& it = items.getReference (row);
        const auto k = kindOf (it);
        if (selected) { g.setColour (c.accent.withAlpha (0.3f)); g.fillRoundedRectangle (1.0f, 0.0f, w - 2.0f, (float) h, 3.0f); }
        else if (isFileItem (it) && it.file == current) { g.setColour (c.accent.withAlpha (0.12f)); g.fillRect (0, 0, w, h); }
        const float is = jmin (16.0f, h - 4.0f);
        drawKindIcon (g, k, { 4.0f, (h - is) * 0.5f, is, is });
        String right;
        if (k == Kind::audio)
        {
            auto inf = infoFor (it.file);
            if (inf.done && inf.seconds >= 0)
            {
                if (inf.bpm > 0) right << UI::whole (inf.bpm) << " bpm  ";
                right << (inf.seconds < 60 ? String (inf.seconds, inf.seconds < 10 ? 2 : 1) + " s"
                                           : String::formatted ("%d:%02d", (int) inf.seconds / 60, (int) inf.seconds % 60));
            }
        }
        else if (k == Kind::instrument) right = "Instrument";
        else if (k == Kind::effect) right = it.plugin.category.isNotEmpty() ? it.plugin.category : String ("Effect");
        else if (k == Kind::preset) right = it.presetPlugin;
        else if (k == Kind::midi) right = "MIDI";
        if (favourites().contains (idOf (it))) right = String (CharPointer_UTF8 ("\xe2\x98\x85 ")) + right;
        auto rw = right.isEmpty() ? 0 : jmin (w / 2, GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (10.5f)), right) + 8);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), k == Kind::dir ? Font::bold : Font::plain));
        String name;
        if (k == Kind::instrument || k == Kind::effect) name = it.plugin.name + (it.plugin.maker.isNotEmpty() ? "   " + it.plugin.maker : String());
        else if (k == Kind::preset) name = it.title;
        else name = (searching() || category.isNotEmpty() || similarTo != File()) && k != Kind::dir
                        ? it.file.getFileName() + "   " + it.file.getParentDirectory().getFileName() : it.file.getFileName();
        g.drawText (name, 26, 0, w - 30 - rw, h, Justification::centredLeft, true);
        if (rw > 0) { g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f))); g.drawText (right, w - rw - 4, 0, rw, h, Justification::centredRight, true); }
    }

    void selectedRowsChanged (int row) override
    {
        if (quiet || ! isPositiveAndBelow (row, items.size())) return;
        auto& it = items.getReference (row);
        const auto k = kindOf (it);
        if (k == Kind::dir) return;
        if (isFileItem (it)) { select (it.file); return; }
        // instruments / effects / presets: what a double-click does
        stopPreview(); transport.setSource (nullptr); readerSource = nullptr; thumb.clear(); current = File();
        const String dot (CharPointer_UTF8 (" \xc2\xb7 "));
        info = (k == Kind::preset ? "Preset" + dot + it.presetPlugin : (k == Kind::instrument ? String ("Instrument") : String ("Effect")) + dot + it.plugin.maker)
             + dot + (k == Kind::instrument || (k == Kind::preset && it.plugin.isInstrument) ? "double-click: a new track with it"
                                                                                               : "double-click: on the selected track");
        repaint();
    }

    void listBoxItemDoubleClicked (int row, const MouseEvent&) override
    {
        if (! isPositiveAndBelow (row, items.size())) return;
        auto it = items[row];
        if (it.isDir) open (it.file);
        else if (! isFileItem (it)) usePlugin (it, false);
        else insertSelected();
    }

    void returnKeyPressed (int row) override
    {
        if (isPositiveAndBelow (row, items.size()) && items[row].isDir) { open (File (items[row].file)); return; }          // (tools-20)
        if (isPositiveAndBelow (row, items.size()) && ! items[row].isDir && ! isFileItem (items[row])) { usePlugin (items[row], false); return; }
        insertSelected();
    }

    // an instrument, an effect or a preset onto a track
    void usePlugin (const Item& it, bool onSelected)
    {
        const bool inst = it.plugin.isInstrument;
        if (inst) { putPlugin (it, onSelected ? project.selectedAudioTrack() : nullptr, -1, false); return; }
        // (2026-12-26, tools-26) a selected folder (bus) is a target too: its effect went onto the Master without a word
        if (! project.masterSelected && project.selectedTrack == nullptr) { info = "Select a track (or the Master) first: the effect goes on it"; repaint(); return; }
        putPlugin (it, project.masterSelected ? nullptr : project.selectedTrack.get(), -1, project.masterSelected);
    }
    // t: the track (nullptr: a new one for an instrument, the master for an effect when onMaster)
    void putPlugin (const Item& it, te::Track* t, int slot, bool onMaster)
    {
        auto& edit = project.getEdit();
        const bool inst = it.plugin.isInstrument;
        if (t != nullptr && dynamic_cast<te::AudioTrack*> (t) == nullptr && (inst || ! t->isFolderTrack())) { if (! inst) return; t = nullptr; }
        edit.getUndoManager().beginNewTransaction ("Add " + (it.kind == Kind::preset ? it.title : it.plugin.name));
        if (inst && t == nullptr && makeInstrumentTrack) t = makeInstrumentTrack (it.kind == Kind::preset ? it.title : it.plugin.name);
        if (t == nullptr && (inst || ! onMaster)) return;
        auto p = TrackHelpers::addPluginToTrack (edit, t, it.plugin, inst ? 0 : slot, it.kind != Kind::preset);
        if (p == nullptr || it.kind != Kind::preset) return;
        if (it.builtinPreset >= 0)
        {
            if (auto* v = dynamic_cast<MaxVerbPlugin*> (p.get())) v->loadPreset (it.builtinPreset);
            if (auto* mc = dynamic_cast<MaxCompPlugin*> (p.get())) mc->loadPreset (it.builtinPreset);
            if (auto* rx = dynamic_cast<MaxRemixPlugin*> (p.get())) rx->loadPreset (it.builtinPreset);
            TrackHelpers::openWhenReady (p, 0);
            return;
        }
        // a saved preset: once the plugin has loaded
        auto file = it.presetFile;
        auto tries = std::make_shared<int> (0);
        auto step = std::make_shared<std::function<void()>>();
        *step = [p, file, tries, step]
        {
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p.get()))
                if (ext->getAudioPluginInstance() != nullptr || ++*tries > 100)
                {
                    PluginPresets::load (*ext, file);
                    TrackHelpers::openWhenReady (p, 0);
                    *step = nullptr;
                    return;
                }
            if (*step) Timer::callAfterDelay (50, [step] { if (*step) (*step)(); });
        };
        (*step)();
    }

    // (2026-12-26, tools-48) "3 clips of this project play it", empty when none does
    String usedHere (const File& f) const
    {
        int n = 0;
        if (project.getEditPtr() != nullptr)
            for (auto* t : te::getClipTracks (*project.getEditPtr()))
                for (auto* c : t->getClips()) if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) n += w->getOriginalFile() == f || w->getCurrentSourceFile() == f;
        return n == 0 ? String() : String (n) + (n == 1 ? " clip of this project plays this file" : " clips of this project play this file");
    }
    void moveToTrash (const File& f)
    {
        const auto used = usedHere (f);
        auto opts = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::WarningIcon, "Move to Trash",
                                                           "Move \"" + f.getFileName() + "\" to the Trash?" + (used.isNotEmpty() ? "\n\n" + used + " and would lose it." : String()), "Move to Trash", "Cancel", this);
        AlertWindow::showAsync (opts, [sp = Component::SafePointer<MediaBrowser> (this), f] (int r)
        {
            if (r != 1 || sp == nullptr) return;
            if (sp->current == f) { sp->stopPreview(); sp->transport.setSource (nullptr); sp->readerSource = nullptr; sp->thumb.clear(); sp->current = File(); }
            if (f.moveToTrash()) { BrowserIndex::Index::get().rebuild(); sp->refresh(); }
        });
    }

    void renameFile (const File& f)
    {
        const auto used = usedHere (f);
        auto* aw = new AlertWindow ("Rename", used.isNotEmpty() ? used + " and would lose it." : String(), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("name", f.getFileNameWithoutExtension());
        aw->addButton ("Rename", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([sp = Component::SafePointer<MediaBrowser> (this), aw, f] (int r)
        {
            auto name = File::createLegalFileName (aw->getTextEditorContents ("name").trim());
            if (r != 1 || sp == nullptr || name.isEmpty()) return;
            auto to = f.getSiblingFile (name + f.getFileExtension());
            if (to.getFullPathName() == f.getFullPathName()) return;
            // (tools-48) only capitals differ: on the Mac's disk that is the same file, renamed in two steps
            const bool capitals = to.getFullPathName().equalsIgnoreCase (f.getFullPathName());
            if (to.exists() && ! capitals) { sp->info = "\"" + to.getFileName() + "\" is there already - nothing was renamed"; sp->current = File(); sp->repaint(); return; }
            if (sp->current == f) { sp->stopPreview(); sp->transport.setSource (nullptr); sp->readerSource = nullptr; }
            bool ok = false;
            if (capitals)
            {
                const auto step = f.getNonexistentSibling();
                ok = f.moveFileTo (step) && step.moveFileTo (to);
                if (! ok && step.existsAsFile()) step.moveFileTo (f);
            }
            else ok = f.moveFileTo (to);
            if (! ok) { sp->info = "The file could not be renamed"; sp->current = File(); sp->repaint(); return; }
            for (auto* key : { "browserFavs", "browserRecent" })
            {
                auto l = StringArray::fromLines (Settings::get().getValue (key));
                if (const int at = l.indexOf (f.getFullPathName()); at >= 0) { l.set (at, to.getFullPathName()); Settings::get().setValue (key, l.joinIntoString ("\n")); }
            }
            BrowserIndex::Index::get().rebuild(); sp->refresh(); sp->select (to);
        }), true);
    }

    void showFileInfo (const File& f)
    {
        String t;
        t << f.getFullPathName() << "\n\n" << File::descriptionOfSizeInBytes (f.getSize())
          << "   modified " << f.getLastModificationTime().toString (true, true, false) << "\n";
        if (std::unique_ptr<AudioFormatReader> r { formatManager.createReaderFor (f) })
            t << String (r->sampleRate / 1000.0, 1) << " kHz, " << (int) r->bitsPerSample << " bit, " << (int) r->numChannels << " ch, "
              << String (r->lengthInSamples / jmax (1.0, r->sampleRate), 2) << " s\n";
        if (isMidi (f)) if (auto ch = BrowserIndex::midiChords (f, 16); ch.isNotEmpty()) t << "Chords: " << ch << "\n";
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, f.getFileName(), t, "OK", this);
    }

    void listBoxItemClicked (int row, const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) showItemMenu (row);
    }
    void showItemMenu (int row)
    {
        if (! isPositiveAndBelow (row, items.size())) return;
        if (! list.isRowSelected (row)) list.selectRow (row);
        auto it = items[row];
        const auto k = kindOf (it);
        const bool fav = favourites().contains (idOf (it));
        PopupMenu m;
        if (k == Kind::dir)
        {
            m.addItem ("Open", [this, it] { open (it.file); });
            m.addItem ("Add to Shortcuts", [this, it] { addShortcut (it.file); });
            m.addItem ("Reveal in Finder", [it] { it.file.revealToUser(); });
        }
        else if (! isFileItem (it))
        {
            if (it.plugin.isInstrument)
            {
                m.addItem ("New Track with It", [this, it] { usePlugin (it, false); });
                m.addItem ("Put on the Selected Track", project.selectedAudioTrack() != nullptr, false, [this, it] { usePlugin (it, true); });
            }
            else
            {
                if (project.selectedTrack != nullptr && ! project.masterSelected) m.addItem ("Add to the selected track", [this, it] { usePlugin (it, true); });
                m.addItem ("Add to Master", [this, it] { putPlugin (it, nullptr, -1, true); });
            }
            m.addSeparator();
            m.addItem (fav ? "Remove from Favorites" : "Add to Favorites", [this, it] { toggleFavourite (it); });
            if (it.presetFile.existsAsFile()) m.addItem ("Show in Finder", [it] { it.presetFile.revealToUser(); });
        }
        else
        {
            Array<File> sel;
            for (int i = 0; i < list.getNumSelectedRows(); ++i)
                if (auto r = list.getSelectedRow (i); isPositiveAndBelow (r, items.size()) && kindOf (items[r]) == Kind::audio) sel.add (items[r].file);
            if (k == Kind::audio)
            {
                m.addItem ("New Track with This Sound", [this, it] { insertFiles ({ it.file }, true); });
                m.addItem ("Place at the Playhead (selected track)", [this] { insertSelected(); });
                m.addSeparator();
                m.addItem ("New Sampler Track (played across the keys)", [this, it]
                {
                    auto& edit = project.getEdit();
                    if (auto t = SamplerTracks::makeChromatic (edit, it.file, project.selectedAudioTrack())) project.selectTrack (t);
                    pushRecent (it.file);
                });
                m.addItem ("New Drum Kit Track" + (sel.size() > 1 ? " (" + String (sel.size()) + " sounds)" : String()), [this, sel, it]
                {
                    auto files = sel.isEmpty() ? Array<File> { it.file } : sel;
                    if (auto t = SamplerTracks::makeKit (project.getEdit(), files, project.selectedAudioTrack())) project.selectTrack (t);
                    for (auto& f : files) pushRecent (f);
                });
                m.addItem (String (CharPointer_UTF8 ("Find Similar Sounds")), [this, it] { findSimilar (it.file); });
            }
            else
                m.addItem ("Show the Chords", [this, it] { showFileInfo (it.file); });
            m.addSeparator();
            m.addItem (fav ? "Remove from Favorites" : "Add to Favorites", [this, it] { toggleFavourite (it); });
            m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this, it] { renameFile (it.file); });
            m.addItem ("Show in Finder", [it] { it.file.revealToUser(); });
            m.addItem ("Show in its folder", [this, it] { open (it.file.getParentDirectory()); chooseQuietly (it.file); });
            m.addItem ("Info", [this, it] { showFileInfo (it.file); });
            m.addItem ("Add Enclosing Folder to Shortcuts", [this, it] { addShortcut (it.file.getParentDirectory()); });
            m.addSeparator();
            m.addItem (String (CharPointer_UTF8 ("Move to Trash\xe2\x80\xa6")), [this, it] { moveToTrash (it.file); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&list).withMousePosition());
    }

    var getDragSourceDescription (const SparseSet<int>& rows) override
    {
        // (2026-12-26, tools-65) an instrument, an effect or a preset: onto a track, a strip or one of its slots
        if (rows.size() > 0 && isPositiveAndBelow (rows[0], items.size()) && ! items[rows[0]].isDir && ! isFileItem (items[rows[0]]))
        {
            TrackHelpers::browserDrop() = [sp = Component::SafePointer<MediaBrowser> (this), it = items[rows[0]]] (te::Track* t, int slot, bool onMaster)
            {
                if (sp == nullptr) return;
                // an instrument let go on a track that plays audio gets a track of its own
                if (it.plugin.isInstrument && (t == nullptr || ! TrackHelpers::isInstrumentTrack (*t))) t = nullptr;
                sp->putPlugin (it, t, slot, onMaster);
            };
            return "maxchoice:" + items[rows[0]].plugin.id;
        }
        StringArray paths;
        for (int i = 0; i < rows.size(); ++i)
            if (isPositiveAndBelow (rows[i], items.size()) && isFileItem (items[rows[i]]))
                paths.add (items[rows[i]].file.getFullPathName());
        if (paths.isEmpty()) return {};
        stopPreview();
        for (auto& p : paths) pushRecent (File (p));
        return "mediafile:" + paths.joinIntoString ("\n");
    }

    //==============================================================================
    // Preview
    // (tools-64) the sound as it is in the song, made in the background; the file itself plays when there is nothing to change
    void makePreview (const File& f, bool play)
    {
        const int mine = ++*previewNo;
        playMade = play;
        const auto song = BrowserPreview::songNow (project.getEdit(), songB.getToggleState());
        std::array<File, 5> kit;
        if (isMidi (f)) kit = { Factory::writeSample ("Kick_wav", "Kick.wav"), Factory::writeSample ("Snare_wav", "Snare.wav"), Factory::writeSample ("Clap_wav", "Clap.wav"), Factory::writeSample ("HatClosed_wav", "HatClosed.wav"), Factory::writeSample ("HatOpen_wav", "HatOpen.wav") };
        Thread::launch ([no = previewNo, mine, f, song, kit, engine = &project.engine, sp = Component::SafePointer<MediaBrowser> (this)]
        {
            auto r = isMidi (f) ? BrowserPreview::midi (f, song, kit, *no, mine) : BrowserPreview::loop (f, Warp::analyse (*engine, f), song, *no, mine);
            MessageManager::callAsync ([no, mine, f, song, r, sp]
            {
                if (sp == nullptr || *no != mine || sp->current != f) return;
                const bool play = std::exchange (sp->playMade, false) || (r.audio != nullptr && sp->transport.isPlaying());       // (Stop pressed meanwhile: it stays silent)
                if (r.audio != nullptr)
                {
                    sp->transport.setSource (nullptr); sp->readerSource = nullptr;
                    sp->made = r; sp->madeQuarter = song.quarterSec;
                    sp->readerSource = std::make_unique<MemoryAudioSource> (*sp->made.audio, false, sp->loopB.getToggleState());
                    sp->transport.setSource (sp->readerSource.get(), 0, nullptr, r.rate);
                    if (! sp->info.contains (r.note)) sp->info << String (CharPointer_UTF8 (" \xc2\xb7 ")) << r.note;
                }
                if (play) sp->startPlaying();
                sp->repaint();
            });
        });
    }
    void startPlaying()
    {
        if (readerSource == nullptr) return;
        withSong = false; songFixes = 0; songOff.clear();
        const double chosen = std::exchange (startAt, -1.0);          // (2026-12-26, c10-15) the place clicked in the wave, not the song's
        const double q = chosen < 0 && made.audio != nullptr && made.beats > 0 && songB.getToggleState() ? BrowserPreview::songQuarter (project.getEdit()) : -1.0;
        if (q >= 0) { withSong = true; readerSource->setLooping (true); transport.setPosition (std::fmod (q, made.beats) * madeQuarter); }
        else
        {
            readerSource->setLooping (loopB.getToggleState());
            if (chosen >= 0) transport.setPosition (chosen * transport.getLengthInSeconds());
            else if (transport.getCurrentPosition() >= transport.getLengthInSeconds() - 0.01) transport.setPosition (0);
        }
        transport.start();
        playB.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xa0  Stop")));
        anim.startTimerHz (30);
        animating = true;
    }
    // it started with the song: put right when it is more than 4 ms off (the middle of 5 looks, a few times at the most)
    void keepWithSong()
    {
        const double q = BrowserPreview::songQuarter (project.getEdit());
        if (q < 0)      // (2026-12-26, main-28) the song stopped: it goes on as the Loop button says (to the end of this turn when that is off)
        {
            withSong = false;
            if (readerSource != nullptr && ! loopB.getToggleState()) { transport.setPosition (transport.getCurrentPosition()); readerSource->setLooping (false); }
            return;
        }
        if (songFixes >= 4) return;
        const double len = made.beats * madeQuarter;
        songOff.push_back (std::remainder (std::fmod (q, made.beats) * madeQuarter - transport.getCurrentPosition(), len));
        if (songOff.size() < 5) return;
        std::sort (songOff.begin(), songOff.end());
        const double off = songOff[2]; songOff.clear(); ++songFixes;
        if (std::abs (off) > 0.004) transport.setPosition (std::fmod (transport.getCurrentPosition() + off + len, len));
    }

    // play: 1 / 0: at once or not; -1: as Auto-play says
    void select (const File& f, int play = -1)
    {
        const bool playNow = play < 0 ? autoB.getToggleState() : play > 0;
        ++*previewNo; withSong = false;
        current = f;
        stopPreview();
        transport.setSource (nullptr);
        readerSource = nullptr;
        made = {};                          // (after the source that plays it)
        info = {};
        if (isMidi (f))
        {
            thumb.clear();
            auto ch = BrowserIndex::midiChords (f, 8);
            info = ch.isNotEmpty() ? "Chords: " + ch : String ("MIDI file - drag it onto the arrangement: a MIDI clip on an instrument track");
            makePreview (f, playNow);
            repaint(); return;
        }
        thumb.setSource (new FileInputSource (f));
        if (auto* reader = formatManager.createReaderFor (f))
        {
            auto sr = reader->sampleRate;
            const String dot (CharPointer_UTF8 (" \xc2\xb7 "));
            info = f.getFileExtension().substring (1).toUpperCase() + dot + String (sr / 1000.0, 1) + " kHz" + dot + String (reader->bitsPerSample) + " bit"
                 + dot + (reader->numChannels == 1 ? "mono" : "stereo") + dot + String (reader->lengthInSamples / sr, 2) + " s";
            auto len = reader->lengthInSamples / sr;
            readerSource = std::make_unique<AudioFormatReaderSource> (reader, true);
            readerSource->setLooping (loopB.getToggleState());
            transport.setSource (readerSource.get(), 32768, &readAhead, sr);
            if (len <= 45.0)
            {
                // (2026-12-24) on its own thread: the preview starts at once, the line is filled in when it is known
                Thread::launch ([f, len, dot, engine = &project.engine, sp = Component::SafePointer<MediaBrowser> (this)]
                {
                String more;
                auto wi = Warp::analyse (*engine, f);
                if (auto d = Warp::describe (wi); d.isNotEmpty()) more << dot << d;
                // (302) how loud it is - peak and loudness (one DAW's file browser has both as columns)
                AudioFormatManager fm; fm.registerBasicFormats();
                if (std::unique_ptr<AudioFormatReader> r2 (fm.createReaderFor (f)); r2 != nullptr)
                {
                    Range<float> lv[2];
                    r2->readMaxLevels (0, r2->lengthInSamples, lv, (int) jmin (2u, r2->numChannels));
                    float pk = 0.0f;
                    for (int c = 0; c < (int) jmin (2u, r2->numChannels); ++c) pk = jmax (pk, std::abs (lv[c].getStart()), std::abs (lv[c].getEnd()));
                    const float lufs = LoudnessMeter::measureFile (*r2);
                    more << dot << "peak " << (pk > 0.0f ? String (Decibels::gainToDecibels (pk), 1) + " dB" : String ("-inf"));
                    if (lufs > -99.0f) more << dot << String (lufs, 1) << " LUFS";
                }
                if (wi.bpm > 0) if (const double bars = len * wi.bpm / 240.0; bars >= 0.9) more << dot << String (bars, std::abs (bars - std::round (bars)) < 0.05 ? 0 : 1) << (std::round (bars) == 1 ? " bar" : " bars");
                MessageManager::callAsync ([sp, f, more] { if (sp != nullptr && sp->current == f) { sp->info << more; sp->repaint(); } });
                });
            }
            if (songB.getToggleState() && len > 1.2 && len <= 60.0) makePreview (f, playNow);          // (it starts when it is made, or the file itself when it is no loop)
            else if (playNow) startPlaying();
        }
        repaint();
    }

    void playPreview()
    {
        // the project's tempo was changed since: made again
        if (made.audio != nullptr && songB.getToggleState() && std::abs (BrowserPreview::songNow (project.getEdit(), true).quarterSec - madeQuarter) > 1.0e-4) { makePreview (current, true); return; }
        startPlaying();
    }

    void stopPreview()
    {
        playMade = withSong = false; startAt = -1.0;
        transport.stop();
        transport.setPosition (0);
        playB.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xb6  Play")));
        animating = false;
        anim.stopTimer();
        repaint (previewArea);
    }

    double startAt = -1.0;                    // where the next start begins (a part of the length), < 0: as usual
    bool animating = false;
    struct Anim : public Timer { MediaBrowser* owner = nullptr; void timerCallback() override { owner->tick(); } } anim;

    void mouseDown (const MouseEvent& e) override
    {
        auto wave = waveArea();
        if (wave.contains (e.getPosition()) && readerSource != nullptr)
        {
            const double part = (e.x - wave.getX()) / (double) jmax (1, wave.getWidth());
            withSong = false;                 // (he chose the place himself)
            transport.setPosition (part * transport.getLengthInSeconds());
            if (! transport.isPlaying()) { startAt = part; playPreview(); }
            repaint (previewArea);
        }
    }

    void changeListenerCallback (ChangeBroadcaster*) override { repaint (previewArea); }

    //==============================================================================
    void insertSelected()
    {
        Array<File> files;
        for (int i = 0; i < list.getNumSelectedRows(); ++i)
            if (auto r = list.getSelectedRow (i); isPositiveAndBelow (r, items.size()) && isFileItem (items[r])) files.add (items[r].file);
        if (files.isEmpty() && list.getNumSelectedRows() == 0 && current.existsAsFile()) files.add (current);
        if (files.isEmpty()) return;
        insertFiles (files, project.selectedAudioTrack() == nullptr);
    }

    void insertFiles (const Array<File>& files, bool newTrack)
    {
        auto& edit = project.getEdit();
        auto pos = edit.getTransport().getPosition();
        te::AudioTrack* t = newTrack ? nullptr : project.selectedAudioTrack();
        edit.getUndoManager().beginNewTransaction ("Insert media");
        // (2026-12-26, tools-21) MIDI files: on the selected instrument track, else on a new one - as when they are dropped
        auto* sel = project.selectedAudioTrack();
        te::AudioTrack* mt = sel != nullptr && TrackHelpers::isInstrumentTrack (*sel) && TrackHelpers::roleOf (*sel) != "rackChannel" ? sel : nullptr;
        for (auto& f : files)
        {
            if (isMidi (f))
            {
                if (mt == nullptr && makeInstrumentTrack) mt = dynamic_cast<te::AudioTrack*> (makeInstrumentTrack (f.getFileNameWithoutExtension()));
                if (mt == nullptr) continue;
                const auto r = MidiImport::intoTrack (*mt, f, edit.tempoSequence.toBeats (pos).inBeats());
                if (r.clip == nullptr) { info = r.error; repaint(); continue; }
                r.clip->setColour (TrackHelpers::colourOf (*mt));
                pos = r.clip->getPosition().getEnd();
                pushRecent (f);
                continue;
            }
            if (! isAudio (f)) continue;
            te::AudioFile af (edit.engine, f);
            if (! af.isValid()) continue;
            if (t == nullptr)
            {
                auto nt = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
                nt->setName (f.getFileNameWithoutExtension());
                nt->setColour (TrackPalette::forNewTrack (f.getFileNameWithoutExtension(), te::getAudioTracks (edit).size() - 1));
                TrackHelpers::addDefaultEq (edit, nt.get());
                t = nt.get();
                project.selectTrack (t);
            }
            if (auto clip = t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { pos, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false))
            {
                clip->setColour (TrackHelpers::colourOf (*t));
                Warp::autoFollowOnInsert (*clip);
                pos = clip->getPosition().getEnd();
            }
            pushRecent (f);
        }
    }

public:
    // UI tests: open a folder and select one of its rows
    void debugOpen (const File& dir, int row) { open (dir); list.selectRow (row); }
    void debugItemMenu() { showItemMenu (0); }
    void debugTrash() { if (! items.isEmpty()) moveToTrash (items[0].file); }
    void debugSearch (const String& q) { setCategory ("All"); search.setText (q, true); refresh(); list.selectRow (0); }

    // the preview playhead moves while playing
    void tick() { if (animating) { if (withSong && transport.isPlaying()) keepWithSong(); if (! transport.isPlaying() && ! loopB.getToggleState()) stopPreview(); repaint (previewArea); } }
};
