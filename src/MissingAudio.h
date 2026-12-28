#pragma once
// included from Main.cpp

//==============================================================================
// File > Find Missing Audio... (2026-12-26, session-32): the audio files the project uses that are not where it expects them,
// found again in a folder (by name, and long enough for what is used of them) or pointed at one by one. One Undo step.
namespace MissingAudio
{
    // everything in the project that names an audio file: clips, takes, sampler and Step Rack sounds
    struct Ref { ValueTree node; Identifier prop; File file; double needed = 0; bool second = false; };      // needed: seconds used of it (0 = not known); second: only a note of what the sampler plays

    // (2026-12-26, c5-3) the track of a Step Rack channel names the sample again: what plays is the sampler's own

    inline void collect (te::Edit& e, const ValueTree& v, std::vector<Ref>& out)
    {
        auto add = [&] (const Identifier& prop, double needed)
        {
            const auto s = v[prop].toString();
            if (s.isEmpty() || te::ProjectItemID (s).isValid()) return;
            if (const auto f = te::SourceFileReference::findFileFromString (e, s); f != File()) out.push_back ({ v, prop, f, needed });
        };
        if (v.hasType (te::IDs::AUDIOCLIP))
        {
            const bool plain = ! (bool) v.getProperty (te::IDs::autoTempo, false) && (double) v.getProperty (te::IDs::loopLength, 0.0) <= 0.0
                                && (double) v.getProperty (te::IDs::loopLengthBeats, 0.0) <= 0.0;
            add (te::IDs::source, plain ? ((double) v.getProperty (te::IDs::offset, 0.0) + (double) v.getProperty (te::IDs::length, 0.0)) * (double) v.getProperty (te::IDs::speed, 1.0) : 0.0);
        }
        else if (v.getParent().hasType (te::IDs::TAKES) || v.hasType (te::IDs::SOUND)) add (te::IDs::source, 0.0);
        else if (v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == MaxSamplerPlugin::xmlTypeName)
        {
            for (int i = 0; i < v.getNumProperties(); ++i)
                if (const auto n = v.getPropertyName (i); n.toString().endsWithIgnoreCase ("file")) add (n, 0.0);
        }
        else if (te::TrackList::isTrack (v) && v.hasProperty (IDs::sample)) 
        {
            add (IDs::sample, 0.0);
            for (const auto& p : v)
                if (p.hasType (te::IDs::PLUGIN) && p[te::IDs::type].toString() == te::SamplerPlugin::xmlTypeName && p.getChildWithName (te::IDs::SOUND)[te::IDs::source].toString().isNotEmpty())
                    if (! out.empty() && out.back().node == v) out.back().second = true;
        }
        for (auto c : v) collect (e, c, out);
    }

    struct Item { File file; int uses = 0; double needed = 0; };
    inline std::vector<Item> list (te::Edit& e)
    {
        std::vector<Ref> refs;
        collect (e, e.state, refs);
        std::map<String, Item> by;
        std::set<String> there;
        for (auto& r : refs)
        {
            if (r.second) continue;
            const auto p = r.file.getFullPathName();
            if (there.count (p) > 0) continue;
            if (by.count (p) == 0 && r.file.existsAsFile() && r.file.getSize() > 0)      // (app7-9: 0 bytes is missing)
                { there.insert (p); continue; }
            auto& i = by[p];
            i.file = r.file; ++i.uses; i.needed = jmax (i.needed, r.needed);
        }
        std::vector<Item> out;
        for (auto& [p, i] : by) out.push_back (i);
        return out;
    }

}
inline StringArray missingAudioFiles (te::Edit& e)
{
    StringArray out;
    for (auto& i : MissingAudio::list (e)) out.add (i.file.getFullPathName());
    return out;
}
namespace MissingAudio
{
    // (a background thread) old path -> the file found for it. Several files of that name: the one whose folders are named most like the old ones
    struct Found { std::map<String, File> to; int several = 0; };
    inline Found search (const File& folder, const std::vector<Item>& wanted, std::function<bool()> cancelled = {})
    {
        auto nameOf = [] (const String& n) { return UnusedAudio::composed (n).toLowerCase(); };
        std::map<String, std::vector<File>> candidates;
        for (auto& w : wanted) candidates[nameOf (w.file.getFileName())];
        for (const auto& entry : RangedDirectoryIterator (folder, true, "*", File::findFiles))
        {
            if (cancelled && cancelled()) return {};
            const auto f = entry.getFile();
            if (auto it = candidates.find (nameOf (f.getFileName())); it != candidates.end()) it->second.push_back (f);
        }
        AudioFormatManager fm; fm.registerBasicFormats();
        auto lengthOf = [&fm] (const File& f)
        {
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
            return r != nullptr && r->sampleRate > 0 ? (double) r->lengthInSamples / r->sampleRate : 0.0;
        };
        auto alike = [&] (File a, File b)
        {
            int n = 0;
            for (a = a.getParentDirectory(), b = b.getParentDirectory(); n < 20 && a.getFileName().isNotEmpty() && nameOf (a.getFileName()) == nameOf (b.getFileName());
                 a = a.getParentDirectory(), b = b.getParentDirectory()) ++n;
            return n;
        };
        Found out;
        for (auto& w : wanted)
        {
            File best; int bestAlike = -1, fits = 0;
            for (auto& f : candidates[nameOf (w.file.getFileName())])
            {
                const auto len = lengthOf (f);
                if (len <= 0.0 || len < w.needed * 0.99 - 0.05) continue;       // (not audio, or too short for what is used of it)
                ++fits;
                if (const int a = alike (w.file, f); a > bestAlike) { best = f; bestAlike = a; }
            }
            if (best != File()) { out.to[w.file.getFullPathName()] = best; if (fits > 1) ++out.several; }
        }
        return out;
    }

    // one Undo step; how many places in the project were changed
    inline int apply (te::Edit& e, const std::map<String, File>& to)
    {
        std::vector<Ref> refs;
        collect (e, e.state, refs);
        auto& um = e.getUndoManager();
        um.beginNewTransaction ("Find Missing Audio");
        int n = 0;
        const auto folder = e.editFileRetriever ? e.editFileRetriever().getParentDirectory() : File();
        for (auto& r : refs)
        {
            if (r.file.existsAsFile() && r.file.getSize() > 0) continue;
            const auto it = to.find (r.file.getFullPathName());
            if (it == to.end() || ! it->second.existsAsFile()) continue;
            const bool clipOrTake = r.node.hasType (te::IDs::AUDIOCLIP) || r.node.getParent().hasType (te::IDs::TAKES);
            r.node.setProperty (r.prop, clipOrTake ? te::SourceFileReference::findPathFromFile (e, it->second, it->second.isAChildOf (folder)) : it->second.getFullPathName(), &um);
            ++n;
        }
        return n;
    }

    // the window: what is missing, a folder to look in, or one file at a time
    class Panel : public Component, private ListBoxModel, private ChangeListener
    {
    public:
        // folder: look in it; or (item, file): this one is that file, its neighbours are looked for beside it
        std::function<void (const File& folder)> onSearch;
        std::function<void (const File& missing, const File& is)> onLocate;

        explicit Panel (Project& p) : project (p), um (p.getEdit().getUndoManager())
        {
            um.addChangeListener (this);
            list.setModel (this);
            list.setRowHeight (38);
            list.setColour (ListBox::backgroundColourId, P().bg1);
            for (auto* c : std::initializer_list<Component*> { &list, &folderB, &locateB }) addAndMakeVisible (c);
            folderB.setTooltip ("Looks for all of them in a folder and the folders in it, by name");
            locateB.setTooltip ("Shows where the chosen file is now, also when it has another name. The others are looked for beside it");
            folderB.onClick = [this] { chooseFolder(); };
            locateB.onClick = [this] { locate (list.getSelectedRow()); };
            refresh();
            setSize (620, 420);
        }
        ~Panel() override { um.removeChangeListener (this); }

        void refresh()
        {
            items = MissingAudio::list (project.getEdit());
            list.updateContent();
            if (list.getSelectedRow() < 0 && ! items.empty()) list.selectRow (0);
            folderB.setEnabled (! items.empty()); locateB.setEnabled (! items.empty());
            repaint(); list.repaint();
        }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (items.empty() ? String ("Every audio file of this project is there")
                                      : String ((int) items.size()) + (items.size() == 1 ? " audio file is" : " audio files are") + " missing",
                        getLocalBounds().reduced (12, 8).removeFromTop (24), Justification::centredLeft);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 8);
            r.removeFromTop (30);
            auto b = r.removeFromBottom (28); r.removeFromBottom (8);
            list.setBounds (r);
            folderB.setBounds (b.removeFromLeft (170)); b.removeFromLeft (8);
            locateB.setBounds (b.removeFromLeft (170));
        }

    private:
        Project& project;
        UndoManager& um;
        std::vector<Item> items;
        ListBox list;
        UI::FlatButton folderB { "Find in a Folder" }, locateB { "Locate This File" };
        std::shared_ptr<FileChooser> chooser;

        int getNumRows() override { return (int) items.size(); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (! isPositiveAndBelow (row, (int) items.size())) return;
            const auto& i = items[(size_t) row];
            if (selected) { g.setColour (P().accent.withAlpha (0.28f)); g.fillRect (0, 0, w, h); }
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText (i.file.getFileName(), 10, 3, w - 120, 17, Justification::centredLeft, true);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (i.file.getParentDirectory().getFullPathName(), 10, 20, w - 20, 15, Justification::centredLeft, true);
            g.drawText (i.uses == 1 ? String ("used once") : "used " + String (i.uses) + " times", w - 110, 3, 100, 17, Justification::centredRight, true);
        }
        void listBoxItemDoubleClicked (int row, const MouseEvent&) override { locate (row); }
        void changeListenerCallback (ChangeBroadcaster*) override { refresh(); }

        void chooseFolder()
        {
            chooser = std::make_shared<FileChooser> ("Find the missing audio in this folder", startFolder());
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                                  [sp = SafePointer<Panel> (this)] (const FileChooser& c)
                                  { if (sp != nullptr && c.getResult().isDirectory() && sp->onSearch) sp->onSearch (c.getResult()); });
        }
        void locate (int row)
        {
            if (! isPositiveAndBelow (row, (int) items.size())) return;
            const auto missing = items[(size_t) row].file;
            chooser = std::make_shared<FileChooser> ("Where is \"" + missing.getFileName() + "\"?", startFolder(), "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.m4a;*.ogg;*.caf;*.w64");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                  [sp = SafePointer<Panel> (this), missing] (const FileChooser& c)
                                  { if (sp != nullptr && c.getResult().existsAsFile() && sp->onLocate) sp->onLocate (missing, c.getResult()); });
        }
        File startFolder() const
        {
            for (auto& i : items)
                for (auto d = i.file.getParentDirectory(); d != d.getParentDirectory(); d = d.getParentDirectory())
                    if (d.isDirectory()) return d;
            return Settings::projectsDir();
        }
    };
}
