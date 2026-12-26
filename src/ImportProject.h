#pragma once
// included from Main.cpp (after Clipboard.h)

//==============================================================================
// File > Import from Project... : pick any .maxs project, see all of its tracks and
// choose what to bring over, per track:
//   ✓ import · Content (clips) · Plugins (All / No VST / none) · Sends
// Folders (Drums) can be taken whole or partly. Tabs filter by type. Optionally the
// project settings (tempo, signature, key) come along too.
class ImportProjectPanel : public Component, private ListBoxModel
{
public:
    ImportProjectPanel (Project& p, std::function<void (const String&)> statusFn) : project (p), status (std::move (statusFn))
    {
        addAndMakeVisible (chooseB);
        chooseB.onClick = [this] { choose(); };
        addAndMakeVisible (recentBox);
        recentBox.setTextWhenNothingSelected ("Recent projects");
        auto recent = project.getRecent();
        for (int i = 0; i < recent.size(); ++i)
            if (File (recent[i]) != project.getFile()) recentBox.addItem (File (recent[i]).getFileNameWithoutExtension(), i + 1);
        recentBox.onChange = [this, recent] { auto i = recentBox.getSelectedId() - 1; if (isPositiveAndBelow (i, recent.size())) load (File (recent[i])); };

        StringArray tabNames { "All", "Audio", "Inst", "Drums", "Bus", "Folder" };
        for (auto& t : tabNames)
        {
            auto* b = tabs.add (new UI::FlatButton (t));
            b->onClick = [this, t] { tab = t; for (auto* x : tabs) x->setToggleState (x->getButtonText() == tab, dontSendNotification); rebuildShown(); };
            b->setToggleState (t == "All", dontSendNotification);
            addAndMakeVisible (b);
        }
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (22);
        list.setColour (ListBox::backgroundColourId, Colours::transparentBlack);      // (2026-12-26, design-39: the hint under it was never seen)
        addAndMakeVisible (allB); addAndMakeVisible (noneB);
        allB.onClick = [this] { for (auto i : shown) rows.getReference (i).import = true; list.repaint(); updateAddButton(); };
        noneB.onClick = [this] { for (auto i : shown) rows.getReference (i).import = false; list.repaint(); updateAddButton(); };
        addAndMakeVisible (settingsT);
        settingsT.setButtonText ("Import project settings (first tempo, signature, key)");
        addAndMakeVisible (addB); addB.main = true;
        addAndMakeVisible (cancelB);
        addB.onClick = [this] { doImport(); };
        cancelB.onClick = [this] { close(); };
        updateAddButton();
        setSize (720, 600);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg2);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (source.existsAsFile() ? source.getFileNameWithoutExtension() : String ("Choose a project to import from"), titleRow, Justification::centredLeft, true);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (info, infoRow, Justification::centredLeft, true);
        // column header
        g.setColour (c.bg1); g.fillRect (headerRow);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        auto col = [&] (int i) { return columnRect (i, headerRow); };
        g.drawText ("NUM", col (1), Justification::centredLeft);
        g.drawText ("NAME", col (2), Justification::centredLeft);
        g.drawText ("TYPE", col (3), Justification::centredLeft);
        g.drawText ("CONTENT", col (4), Justification::centred);
        g.drawText ("PLUG-INS", col (5), Justification::centred);
        g.drawText ("SENDS", col (6), Justification::centred);
        g.setColour (c.bg1); g.fillRect (list.getBounds());
        if (rows.isEmpty())
        {
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText (String (CharPointer_UTF8 ("Pick a project with Choose\xe2\x80\xa6 or from Recent projects")), list.getBounds(), Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto top = r.removeFromTop (28);
        chooseB.setBounds (top.removeFromRight (100)); top.removeFromRight (6);
        recentBox.setBounds (top.removeFromRight (200));
        titleRow = top;
        infoRow = r.removeFromTop (18);
        r.removeFromTop (6);
        auto tabRow = r.removeFromTop (26);
        for (auto* b : tabs) { b->setBounds (tabRow.removeFromLeft (70)); tabRow.removeFromLeft (4); }
        noneB.setBounds (tabRow.removeFromRight (60)); tabRow.removeFromRight (4);
        allB.setBounds (tabRow.removeFromRight (60));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (30);
        addB.setBounds (bottom.removeFromRight (150)); bottom.removeFromRight (8);      // (design-26: the main button at the right edge)
        cancelB.setBounds (bottom.removeFromRight (96));
        settingsT.setBounds (bottom);
        r.removeFromBottom (8);
        headerRow = r.removeFromTop (20);
        list.setBounds (r);
    }

    void load (const File& f)
    {
        rows.clear(); shown.clear(); source = f; info = {};
        // (2026-12-26, c5-13) a missing file was read as an empty project ("0 BPM, 0 tracks")
        if (! f.existsAsFile() || f.getSize() == 0)
        {
            sourceState = {}; info = f.existsAsFile() ? "This project's file is empty" : "This project is not there (is its drive plugged in?)";
            rebuildShown(); repaint(); return;
        }
        sourceState = te::loadEditFromFile (project.engine, f, te::ProjectItemID {});
        if (! sourceState.isValid()) { info = "Could not read this project"; rebuildShown(); repaint();      // (c5-14: "Add" stayed on)
            return; }
        Project::dropLeftovers (sourceState);                 // (2026-12-26, main-3)
        TempoEdit::keepOldOffsets (sourceState);              // (c2-1)
        int num = 0;
        std::function<void (ValueTree, int, int)> walk = [&] (ValueTree parent, int depth, int parentRow)
        {
            for (auto c : parent)
            {
                if (! te::TrackList::isTrack (c) || te::TrackList::isFixedTrack (c) || c.hasType (te::IDs::MASTERTRACK)) continue;
                Row row;
                row.tree = c; row.depth = depth; row.parent = parentRow; row.num = ++num;
                row.name = c[te::IDs::name].toString();
                row.type = typeOf (c);
                for (auto x : c)
                {
                    if (te::Clip::isClipState (x)) ++row.clips;
                    if (x.hasType (te::IDs::PLUGIN))
                    {
                        auto t = x[te::IDs::type].toString();
                        if (t == te::ExternalPlugin::xmlTypeName) { ++row.external; row.pluginNames.add (x[te::IDs::name].toString()); }
                        else if (t == te::AuxSendPlugin::xmlTypeName) ++row.sends;
                    }
                }
                rows.add (row);
                walk (c, depth + 1, rows.size() - 1);
            }
        };
        walk (sourceState, 0, -1);
        auto tempo = sourceState.getChildWithName (te::IDs::TEMPOSEQUENCE);
        auto bpm = (double) tempo.getChildWithName (te::IDs::TEMPO)[te::IDs::bpm];
        auto sig = tempo.getChildWithName (te::IDs::TIMESIG);
        sigText = sig.isValid() ? String ((int) sig[te::IDs::numerator]) + "/" + String ((int) sig[te::IDs::denominator]) : String ("4/4");
        bpmValue = bpm;
        key = sourceState.getProperty ("maxKey").toString();
        const String dot (CharPointer_UTF8 ("  \xc2\xb7  "));
        info = String (bpm, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM" + dot + sigText
             + (key.isNotEmpty() ? dot + key : String()) + dot + String (rows.size()) + " tracks";
        // a fresh project takes the settings by default
        bool empty = true;
        for (auto t : te::getAudioTracks (project.getEdit())) if (! t->getClips().isEmpty()) empty = false;
        settingsT.setToggleState (empty, dontSendNotification);
        takesMap = empty && project.getEdit().tempoSequence.getNumTempos() == 1 && project.getEdit().tempoSequence.getNumTimeSigs() == 1;      // (2026-12-26, render-settings-22)
        settingsT.setButtonText (takesMap ? "Import project settings (tempo and signature changes, key)" : "Import project settings (first tempo, signature, key)");
        rebuildShown();
        repaint();
    }

private:
    struct Row
    {
        ValueTree tree;
        int depth = 0, parent = -1, num = 0, clips = 0, external = 0, sends = 0;
        String name, type;
        StringArray pluginNames;
        bool import = false, content = true, withSends = true;
        int plugins = 0;   // 0 = all, 1 = no VST/AU, 2 = none
    };

    Project& project;
    std::function<void (const String&)> status;
    File source;
    ValueTree sourceState;
    Array<Row> rows;
    Array<int> shown;
    String tab = "All", info, sigText, key;
    double bpmValue = 120;
    UI::FlatButton chooseB { String (CharPointer_UTF8 ("Choose\xe2\x80\xa6")) }, allB { "All" }, noneB { "None" },
                   addB { "Add" }, cancelB { "Cancel" };
    ComboBox recentBox;
    OwnedArray<UI::FlatButton> tabs;
    ListBox list;
    ToggleButton settingsT; bool takesMap = false;
    Rectangle<int> titleRow, infoRow, headerRow;
    std::unique_ptr<FileChooser> chooser;

    static String typeOf (const ValueTree& t)
    {
        auto role = t[IDs::maxRole].toString();
        if (role == "drumFolder" || role == "rackChannel") return "Drums";
        if (role == "bus") return "Bus";
        if (t.hasType (te::IDs::FOLDERTRACK)) return "Folder";
        for (auto x : t)
        {
            if (x.hasType (te::IDs::MIDICLIP)) return "Inst";
            if (x.hasType (te::IDs::PLUGIN))
            {
                auto type = x[te::IDs::type].toString();
                if (type == te::SamplerPlugin::xmlTypeName || type == te::FourOscPlugin::xmlTypeName) return "Inst";
                if (type == te::ExternalPlugin::xmlTypeName && (bool) x.getProperty ("isInstrument", false)) return "Inst";
            }
        }
        return "Audio";
    }

    Rectangle<int> columnRect (int i, Rectangle<int> r) const
    {
        // ✓, num, name, type, content, plugins, sends
        const int w[] = { 26, 40, 0, 70, 70, 80, 60 };
        int fixed = 0; for (int k = 0; k < 7; ++k) fixed += w[k];
        int x = r.getX();
        for (int k = 0; k < i; ++k) x += (k == 2 ? r.getWidth() - fixed : w[k]);
        return { x, r.getY(), i == 2 ? r.getWidth() - fixed : w[i], r.getHeight() };
    }

    void rebuildShown()
    {
        shown.clear();
        for (int i = 0; i < rows.size(); ++i)
            if (tab == "All" || rows[i].type == tab) shown.add (i);
        list.updateContent(); list.repaint(); updateAddButton();
    }

    void updateAddButton()
    {
        int n = 0; for (auto& r : rows) if (r.import) ++n;
        addB.setButtonText (n == 0 ? String ("Add") : "Add " + String (n) + " track" + (n == 1 ? "" : "s"));
        addB.setEnabled (n > 0); allB.setEnabled (! shown.isEmpty()); noneB.setEnabled (n > 0);
    }

    // checking a folder checks everything inside it
    void setImport (int i, bool v)
    {
        rows.getReference (i).import = v;
        for (int k = i + 1; k < rows.size() && rows[k].depth > rows[i].depth; ++k) rows.getReference (k).import = v;
    }

    int getNumRows() override { return shown.size(); }

    void paintListBoxItem (int rowIndex, Graphics& g, int w, int h, bool selected) override
    {
        if (! isPositiveAndBelow (rowIndex, shown.size())) return;
        auto& c = P();
        auto& r = rows.getReference (shown[rowIndex]);
        auto full = Rectangle<int> (0, 0, w, h);
        if (r.import) g.fillAll (c.accent.withAlpha (selected ? 0.32f : 0.20f));
        else if (rowIndex % 2) g.fillAll (c.bg2.withAlpha (0.5f));
        auto box = [&] (Rectangle<int> area, bool on, bool enabled)
        {
            auto b = area.withSizeKeepingCentre (13, 13).toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (b, 2.5f);
            g.setColour (enabled ? c.line2 : c.line); g.drawRoundedRectangle (UI::crisp (b, 1.0f), 2.5f, 1.0f);
            if (on && enabled) { g.setColour (c.accent2); g.fillRoundedRectangle (b.reduced (2.5f), 1.5f); }
        };
        box (columnRect (0, full), r.import, true);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (String (r.num), columnRect (1, full), Justification::centredLeft);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), r.depth == 0 ? Font::bold : Font::plain));
        auto nameArea = columnRect (2, full).withTrimmedLeft (r.depth * 16);
        g.drawText (r.name, nameArea, Justification::centredLeft, true);
        if (r.external > 0)
        {
            auto nw = GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f)), r.name) + 10;
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (r.pluginNames.joinIntoString (", "), nameArea.withTrimmedLeft (nw), Justification::centredLeft, true);
        }
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (r.type, columnRect (3, full), Justification::centredLeft);
        box (columnRect (4, full), r.content, r.clips > 0);
        const char* pl[] = { "All", "No VST", "None" };
        g.setColour (r.plugins == 0 ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawText (pl[r.plugins], columnRect (5, full), Justification::centred);
        box (columnRect (6, full), r.withSends, r.sends > 0);
    }

    void listBoxItemClicked (int rowIndex, const MouseEvent& e) override
    {
        if (! isPositiveAndBelow (rowIndex, shown.size())) return;
        auto i = shown[rowIndex];
        auto& r = rows.getReference (i);
        auto full = Rectangle<int> (0, 0, list.getVisibleRowWidth(), list.getRowHeight());
        auto x = e.x;
        if (columnRect (4, full).contains (x, 5)) r.content = ! r.content;
        else if (columnRect (5, full).contains (x, 5)) r.plugins = (r.plugins + 1) % 3;
        else if (columnRect (6, full).contains (x, 5)) r.withSends = ! r.withSends;
        else setImport (i, ! r.import);
        list.repaint(); updateAddButton();
    }

    void choose()
    {
        chooser = std::make_unique<FileChooser> ("Import from project", Settings::projectsDir(), "*.maxs;*.tracktionedit");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            if (fc.getResult().existsAsFile()) load (fc.getResult());
        });
    }

    void close() { if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0); }

    // only this track's own plugins (sub-tracks have their own rows)
    static void applyOptions (ValueTree t, const Row& r)
    {
        for (int i = t.getNumChildren(); --i >= 0;)
        {
            auto x = t.getChild (i);
            if (! r.content && te::Clip::isClipState (x)) { t.removeChild (i, nullptr); continue; }
            if (x.hasType (te::IDs::PLUGIN))
            {
                auto type = x[te::IDs::type].toString();
                bool essential = type == te::VolumeAndPanPlugin::xmlTypeName || type == te::LevelMeterPlugin::xmlTypeName
                              || type == te::AuxReturnPlugin::xmlTypeName;
                if (type == te::AuxSendPlugin::xmlTypeName) { if (! r.withSends) t.removeChild (i, nullptr); continue; }
                if (essential) continue;
                if (r.plugins == 2 || (r.plugins == 1 && type == te::ExternalPlugin::xmlTypeName)) t.removeChild (i, nullptr);
            }
        }
    }

    ValueTree buildTree (int i)
    {
        auto t = rows[i].tree.createCopy();
        applyOptions (t, rows[i]);
        // sub-tracks: replace with their own processed versions, drop the unchecked ones
        for (int c = t.getNumChildren(); --c >= 0;)
            if (te::TrackList::isTrack (t.getChild (c))) t.removeChild (c, nullptr);
        for (int k = i + 1; k < rows.size() && rows[k].depth > rows[i].depth; ++k)
            if (rows[k].parent == i && rows[k].import)
                t.appendChild (buildTree (k), nullptr);
        return t;
    }

    // (2026-12-24) the takes too; a backup's paths belong to the project it was made from
    void absolutise (ValueTree v)
    {
        const auto base = Project::isCopy (source) ? Project::baseOfCopy (source, sourceState) : File();
        Project::absoluteSources (v, base != File() ? base : source);
        collectedSamples (v, (base != File() ? base : source).getSiblingFile ("Audio"));
    }
    // (2026-12-26, c5-15) the samplers keep whole paths: a sound that is gone is taken from the project's own Audio folder, as when it is
    // opened itself (Project::relinkSamplerMedia) - its folder was moved, or it is from another Mac
    static void collectedSamples (ValueTree v, const File& audio)
    {
        auto look = [&] (const Identifier& prop)
        {
            const auto s = v[prop].toString();
            if (s.isEmpty() || ! File::isAbsolutePath (s) || File (s).existsAsFile()) return;
            if (const auto here = audio.getChildFile (File (s).getFileName()); here.existsAsFile()) v.setProperty (prop, here.getFullPathName(), nullptr);
        };
        if (v.hasType (te::IDs::SOUND)) look (te::IDs::source);
        else if (te::TrackList::isTrack (v)) look (IDs::sample);
        else if (v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == MaxSamplerPlugin::xmlTypeName)
            for (int i = 0; i < MaxSamp::numLayers; ++i) look (MaxSamplerPlugin::key (i, "file"));
        for (auto c : v) collectedSamples (c, audio);
    }

    void doImport()
    {
        ValueTree root (MaxClipboard::rootID);
        root.setProperty (MaxClipboard::kindID, "tracks", nullptr);
        root.setProperty (MaxClipboard::tempoID, bpmValue, nullptr);
        root.setProperty (MaxClipboard::sigID, sigText, nullptr);
        root.setProperty (MaxClipboard::keyID, key, nullptr);
        bool drums = false;
        int n = 0;
        for (int i = 0; i < rows.size(); ++i)
        {
            if (! rows[i].import) continue;
            n++;
            if (rows[i].type == "Drums") drums = true;
            // top-level in the import: its parent isn't imported
            if (rows[i].parent >= 0 && rows[rows[i].parent].import) continue;
            auto t = buildTree (i);
            absolutise (t);
            root.appendChild (t, nullptr);
        }
        if (drums)
            if (auto pats = sourceState.getChildWithName (IDs::MAXSTUDIO).getChildWithName (IDs::PATTERNS); pats.isValid())
                root.appendChild (pats.createCopy(), nullptr);
        // (2026-12-26, render-settings-2) always as from another project: its bus and track numbers are not ours
        MaxClipboard::describeSource (root, sourceState, "import:" + source.getFullPathName());
        int gone = 0;
        auto added = MaxClipboard::pasteTracks (project, root, MaxClipboard::PluginMode::all, settingsT.getToggleState() ? 1 : 0, &gone);
        if (status) status ("Imported " + String (n) + " track(s) from " + source.getFileNameWithoutExtension()
                            + (settingsT.getToggleState() ? String (takesMap ? " with its tempo changes, signatures and key" : " with its first tempo, signature and key") : String())
                            + (gone > 0 ? "; " + String (gone) + (gone == 1 ? " send" : " sends") + " left out: the bus is not in this project" : String()));
        juce::ignoreUnused (added);
        close();
    }
};
