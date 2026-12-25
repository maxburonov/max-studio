#pragma once
// included from Main.cpp

//==============================================================================
// Copy / paste between projects (⌘C / ⌘V), also into a fresh project.
//  tracks selected -> whole tracks: folders with their sub-tracks (drums), clips, plugins
//                     with their settings, sends, Step Rack patterns, colours, icons.
//  clips selected  -> the clips, pasted at the playhead on the selected track(s).
// On paste of tracks Max Studio asks: everything / without third-party plugins (VST/AU) /
// audio & MIDI only. Audio files are referenced by their full path, so they work in any project.
namespace MaxClipboard
{
    inline const String header = "MAXSTUDIO-CLIPBOARD-1\n";
    inline const Identifier rootID ("MAXCLIP"), kindID ("kind"), tempoID ("tempo"), keyID ("key"),
                            sigID ("sig"), offsetID ("maxClipOffset"), trackIndexID ("maxClipTrack");

    // audio clips keep pointing at their files from anywhere
    inline void absolutiseSources (ValueTree copy, te::Edit& edit)
    {
        std::function<void (ValueTree)> walk = [&] (ValueTree v)
        {
            if (v.hasType (te::IDs::AUDIOCLIP))
            {
                auto id = te::EditItemID::fromVar (v[te::IDs::id]);
                if (auto c = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, id)))
                    v.setProperty (te::IDs::source, c->getOriginalFile().getFullPathName(), nullptr);
            }
            else if (v.hasType (te::IDs::TAKE) && v.hasProperty (te::IDs::source))       // (2026-12-24) the takes too: they were looked up beside the other project
            {
                if (auto f = te::SourceFileReference::findFileFromString (edit, v[te::IDs::source].toString()); f != File())
                    v.setProperty (te::IDs::source, f.getFullPathName(), nullptr);
            }
            for (auto child : v) walk (child);
        };
        walk (copy);
    }

    inline bool hasRole (const ValueTree& v, StringRef role)
    {
        if (v[IDs::maxRole].toString() == role) return true;
        for (auto c : v) if (hasRole (c, role)) return true;
        return false;
    }

    inline void put (const ValueTree& root)
    {
        if (auto xml = root.createXml())
            SystemClipboard::copyTextToClipboard (header + xml->toString());
    }

    inline ValueTree get()
    {
        auto text = SystemClipboard::getTextFromClipboard();
        if (! text.startsWith (header)) return {};
        if (auto xml = parseXML (text.substring (header.length())))
            return ValueTree::fromXml (*xml);
        return {};
    }

    inline bool hasTracks() { auto v = get(); return v.isValid() && v[kindID].toString() == "tracks"; }

    // (2026-12-26, arrange-18) for a menu: only the first line is looked at (a Melodyne clip's text is long)
    inline bool hasClips()
    {
        auto text = SystemClipboard::getTextFromClipboard();
        return text.startsWith (header) && text.substring (0, 600).contains ("kind=\"clips\"");
    }

    //==============================================================================
    inline int copyTracks (Project& project, const Array<te::Track*>& selected)
    {
        auto& edit = project.getEdit();
        ValueTree root (rootID);
        root.setProperty (kindID, "tracks", nullptr);
        root.setProperty (tempoID, edit.tempoSequence.getTempo (0)->getBpm(), nullptr);
        root.setProperty (keyID, edit.state.getProperty ("maxKey"), nullptr);
        root.setProperty (sigID, edit.tempoSequence.getTimeSig (0)->getStringTimeSig(), nullptr);
        // a sub-track whose folder is also selected comes along with the folder
        Array<te::Track*> tops;
        for (auto* t : selected)
        {
            bool parentSelected = false;
            for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
                if (selected.contains (p)) parentSelected = true;
            if (! parentSelected && ! t->isTempoTrack() && ! t->isMarkerTrack() && ! t->isChordTrack())
                tops.addIfNotAlreadyThere (t);
        }
        for (auto p : te::getAllPlugins (edit, false)) edit.flushPluginStateIfNeeded (*p);   // plugin settings up to date
        for (auto* t : tops)
        {
            // (2026-12-26, arrange-1) the clips' Melodyne edits go along (they live in the plug-in until they are asked for)
            auto clips = TrackHelpers::clipsInside (*t);
            for (auto& c : clips) TrackHelpers::captureARAForCopy (*c);
            auto copy = t->state.createCopy();
            for (auto& c : clips) TrackHelpers::clearARACapture (*c);
            absolutiseSources (copy, edit);
            root.appendChild (copy, nullptr);
        }
        if (hasRole (root, "rackChannel") || hasRole (root, "drumFolder"))
            root.appendChild (project.getPatterns().getPatternsTree().createCopy(), nullptr);
        put (root);
        return tops.size();
    }

    // (2026-12-24) MIDI and clips that follow the tempo are kept in beats: another project's tempo gave them a wrong length and place
    inline const Identifier beatAtID ("maxClipBeat"), beatLenID ("maxClipBeats"), beatOffID ("maxClipBeatOffset");
    inline void keepBeats (te::Edit& edit, te::Clip& c, ValueTree copy, double groupStart, double start, double length, double offset)
    {
        if (! TempoEdit::isMusical (c)) return;
        auto& ts = edit.tempoSequence;
        auto beat = [&ts] (double s) { return ts.toBeats (te::TimePosition::fromSeconds (s)).inBeats(); };
        copy.setProperty (beatAtID, beat (start) - beat (groupStart), nullptr);
        copy.setProperty (beatLenID, beat (start + length) - beat (start), nullptr);
        copy.setProperty (beatOffID, offset * ts.getBeatsPerSecondAt (te::TimePosition::fromSeconds (start)), nullptr);
    }

    inline int copyClips (te::Edit& edit, const Array<te::Clip*>& clips)
    {
        if (clips.isEmpty()) return 0;
        ValueTree root (rootID);
        root.setProperty (kindID, "clips", nullptr);
        auto tracks = te::getAudioTracks (edit);     // the same list paste counts in
        double first = 1.0e12; int firstTrack = 1 << 30;
        for (auto* c : clips)
        {
            first = jmin (first, c->getPosition().getStart().inSeconds());
            firstTrack = jmin (firstTrack, tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())));
        }
        for (auto* c : clips)
        {
            auto copy = TrackHelpers::copyClipState (*c);
            absolutiseSources (copy, edit);
            copy.setProperty (offsetID, c->getPosition().getStart().inSeconds() - first, nullptr);
            copy.setProperty (trackIndexID, tracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) - firstTrack, nullptr);
            keepBeats (edit, *c, copy, first, c->getPosition().getStart().inSeconds(), c->getPosition().getLength().inSeconds(), c->getPosition().getOffset().inSeconds());
            root.appendChild (copy, nullptr);
        }
        put (root);
        return clips.size();
    }

    // Razor copy: only the part of each clip inside the time range, on the given tracks
    inline int copyRange (te::Edit& edit, const std::set<te::EditItemID>& trackIDs, double rs, double re)
    {
        ValueTree root (rootID);
        root.setProperty (kindID, "clips", nullptr);
        auto tracks = te::getAudioTracks (edit);
        int firstTrack = 1 << 30;
        for (auto t : tracks) if (trackIDs.count (t->itemID)) firstTrack = jmin (firstTrack, tracks.indexOf (t));
        int n = 0;
        for (auto t : tracks)
        {
            if (! trackIDs.count (t->itemID)) continue;
            for (auto c : t->getClips())
            {
                auto cs = c->getPosition().getStart().inSeconds(), ce = c->getPosition().getEnd().inSeconds();
                if (ce <= rs || cs >= re) continue;
                auto ns = jmax (cs, rs), ne = jmin (ce, re);
                auto copy = TrackHelpers::copyClipState (*c);
                absolutiseSources (copy, edit);
                copy.setProperty (te::IDs::start, ns, nullptr);
                copy.setProperty (te::IDs::length, ne - ns, nullptr);
                copy.setProperty (te::IDs::offset, (double) copy[te::IDs::offset] + (ns - cs), nullptr);
                copy.setProperty (offsetID, ns - rs, nullptr);
                keepBeats (edit, *c, copy, rs, ns, ne - ns, (double) copy[te::IDs::offset]);
                copy.setProperty (trackIndexID, tracks.indexOf (t) - firstTrack, nullptr);
                // the clip's fades belong to its own ends: a piece cut from inside keeps none at the cut sides
                // (a 2 s fade-in on a piece from the middle would fade in sound that was at full level)
                const double len = ne - ns;
                if (ns > cs + 1.0e-6) copy.setProperty (te::IDs::fadeIn, 0.0, nullptr);
                else if (copy.hasProperty (te::IDs::fadeIn)) copy.setProperty (te::IDs::fadeIn, jmin ((double) copy[te::IDs::fadeIn], len), nullptr);
                if (ne < ce - 1.0e-6) copy.setProperty (te::IDs::fadeOut, 0.0, nullptr);
                else if (copy.hasProperty (te::IDs::fadeOut)) copy.setProperty (te::IDs::fadeOut, jmin ((double) copy[te::IDs::fadeOut], len), nullptr);
                root.appendChild (copy, nullptr);
                ++n;
            }
        }
        if (n > 0) put (root);
        return n;
    }

    //==============================================================================
    enum class PluginMode { all, builtInOnly, none };

    inline void stripPlugins (ValueTree v, PluginMode mode)
    {
        if (mode == PluginMode::all) return;
        for (int i = v.getNumChildren(); --i >= 0;)
        {
            auto c = v.getChild (i);
            if (c.hasType (te::IDs::PLUGIN))
            {
                auto type = c[te::IDs::type].toString();
                bool essential = type == te::VolumeAndPanPlugin::xmlTypeName || type == te::LevelMeterPlugin::xmlTypeName
                              || type == te::AuxSendPlugin::xmlTypeName || type == te::AuxReturnPlugin::xmlTypeName;
                bool external = type == te::ExternalPlugin::xmlTypeName;
                if (! essential && (mode == PluginMode::none || external)) { v.removeChild (i, nullptr); continue; }
            }
            stripPlugins (c, mode);
        }
    }

    inline void stripRoles (ValueTree v)
    {
        // pasted next to an existing drum folder: become plain tracks with their notes
        if (v.hasProperty (IDs::maxRole)) v.removeProperty (IDs::maxRole, nullptr);
        if (v.hasProperty (IDs::patternId)) v.removeProperty (IDs::patternId, nullptr);
        for (auto c : v) stripRoles (c);
    }

    // takeSettings: -1 = only when the project is still empty, 0 = never, 1 = always
    inline int pasteTracks (Project& project, ValueTree root, PluginMode mode, int takeSettings = -1)
    {
        auto& edit = project.getEdit();
        auto& um = edit.getUndoManager();
        um.beginNewTransaction ("Paste tracks");

        // a fresh project takes over tempo, signature and key of the source
        bool empty = true;
        for (auto t : te::getAudioTracks (edit)) if (! t->getClips().isEmpty()) empty = false;
        if (takeSettings == 1 || (takeSettings < 0 && empty))
        {
            TempoEdit::change (edit, [&]      // (review Q1: the one rule)
            {
                TempoEdit::rawBpm (*edit.tempoSequence.getTempo (0), (double) root[tempoID]);
                if (root[sigID].toString().isNotEmpty()) edit.tempoSequence.getTimeSig (0)->setStringTimeSig (root[sigID].toString());
            });
            if (root[keyID].toString().isNotEmpty()) edit.state.setProperty ("maxKey", root[keyID], nullptr);
        }

        bool targetHasDrums = project.getPatterns().getDrumFolder() != nullptr;
        te::EditItemID::IDMap ids;
        ValueTree patterns;
        Array<ValueTree> trackTrees;
        for (auto c : root)
        {
            if (c.hasType (IDs::PATTERNS)) { patterns = c.createCopy(); continue; }
            auto t = c.createCopy();
            stripPlugins (t, mode);
            if (targetHasDrums) stripRoles (t);
            te::EditItemID::remapIDs (t, nullptr, edit, &ids);
            trackTrees.add (t);
        }
        auto after = project.selectedTrack != nullptr && project.selectedTrack->getParentFolderTrack() == nullptr
                   ? te::TrackInsertPoint (*project.selectedTrack, false) : te::TrackInsertPoint::getEndOfTracks (edit);
        int n = 0;
        te::Track::Ptr last;
        for (auto& t : trackTrees)
            if (auto nt = edit.insertTrack (last != nullptr ? te::TrackInsertPoint (*last, false) : after, t, nullptr))
            {
                last = nt; ++n;
            }
        // Step Rack patterns follow their channels (new track ids)
        if (patterns.isValid() && ! targetHasDrums)
        {
            auto target = project.getPatterns().getPatternsTree();
            for (auto p : patterns)
            {
                auto pc = p.createCopy();
                for (auto ch : pc)
                {
                    auto oldId = te::EditItemID::fromVar (ch[IDs::trackId]);
                    if (auto it = ids.find (oldId); it != ids.end()) ch.setProperty (IDs::trackId, it->second.toString(), nullptr);
                }
                if (! target.getChildWithProperty (IDs::patternId, pc[IDs::patternId]).isValid())
                    target.appendChild (pc, nullptr);
            }
            if (patterns.hasProperty (IDs::selectedPattern)) target.setProperty (IDs::selectedPattern, patterns[IDs::selectedPattern], nullptr);
        }
        return n;
    }

    inline int pasteClips (Project& project, ValueTree root)
    {
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Paste clips");
        auto base = project.selectedAudioTrack();
        if (base == nullptr)
        {
            // (2026-12-26, arrange-18) a folder: its first audio track; nothing selected, or a folder without one: a new track (they landed on the
            // project's first track, over what is there)
            auto* folder = dynamic_cast<te::FolderTrack*> (project.selectedTrack.get());
            if (folder != nullptr)
                for (auto* s : folder->getAllSubTracks (true)) if (auto* at = dynamic_cast<te::AudioTrack*> (s)) { base = at; break; }
            if (base == nullptr)
            {
                auto nt = edit.insertNewAudioTrack (folder != nullptr ? te::TrackInsertPoint (*folder, false) : te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
                if (nt == nullptr) return 0;
                const bool midi = root.getNumChildren() > 0 && root.getChild (0).hasType (te::IDs::MIDICLIP);
                nt->setName ((midi ? "Instrument " : "Audio ") + String (te::getAudioTracks (edit).size()));
                nt->state.setProperty ("maxKind", midi ? "instrument" : "audio", nullptr);
                base = nt.get();
            }
            project.selectTrack (base);       // (the next paste goes there too)
        }
        auto tracks = te::getAudioTracks (edit);
        auto baseIndex = tracks.indexOf (base);
        auto at = edit.getTransport().getPosition().inSeconds();
        auto& sel = project.getSelection();
        sel.deselectAll();
        int n = 0;
        for (auto c : root)
        {
            auto v = c.createCopy();
            auto offset = (double) v[offsetID];
            auto ti = (int) v[trackIndexID];
            v.removeProperty (offsetID, nullptr); v.removeProperty (trackIndexID, nullptr);
            te::EditItemID::remapIDs (v, nullptr, edit);
            // (2026-12-24) no track for this row: a new one (they all landed on the last track, over each other)
            while (baseIndex + ti >= tracks.size() && ti >= 0 && ti < 1000)
                if (auto nt = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr)) tracks.add (nt.get()); else break;
            auto* track = tracks[jlimit (0, tracks.size() - 1, baseIndex + ti)];
            if (track == nullptr) continue;
            auto len = (double) v[te::IDs::length];
            v.setProperty (te::IDs::start, at + offset, nullptr);
            if (v.hasProperty (beatAtID))
            {
                auto& ts = edit.tempoSequence;
                const double b = ts.toBeats (te::TimePosition::fromSeconds (at)).inBeats() + (double) v[beatAtID];
                const auto s = ts.toTime (te::BeatPosition::fromBeats (b)), e = ts.toTime (te::BeatPosition::fromBeats (b + (double) v[beatLenID]));
                v.setProperty (te::IDs::start, s.inSeconds(), nullptr);
                v.setProperty (te::IDs::length, (e - s).inSeconds(), nullptr);
                v.setProperty (te::IDs::offset, (double) v[beatOffID] / jmax (0.001, ts.getBeatsPerSecondAt (s)), nullptr);
                for (auto& id : { beatAtID, beatLenID, beatOffID }) v.removeProperty (id, nullptr);
            }
            juce::ignoreUnused (len);
            if (auto nc = track->insertClipWithState (v))
            {
                sel.addToSelection (nc);
                ++n;
            }
        }
        return n;
    }
}
