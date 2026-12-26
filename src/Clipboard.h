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
    // (2026-12-26, render-settings-2 / 22) tracks that go into ANOTHER project: buses, "track 5" outputs and side-chain keys are numbers of
    // the project they come from. What they stand for travels along (sourceID = that project; names, ids and tempo of it)
    inline const Identifier sourceID ("maxSource"), outToID ("maxOutTo"), keyFromID ("maxKeyFrom");
    inline String projectToken (Project& p)
    {
        static const String session = String::toHexString (Random::getSystemRandom().nextInt64());
        return p.hasFile() ? p.getFile().getFullPathName() : session + ":" + String (p.editSerial);
    }
    inline void walk (ValueTree v, const std::function<void (ValueTree)>& f)
    {
        f (v);
        for (int i = v.getNumChildren(); --i >= 0;) walk (v.getChild (i), f);
    }
    inline bool isPluginOf (const ValueTree& v, const char* type) { return v.hasType (te::IDs::PLUGIN) && v[te::IDs::type].toString() == type; }
    inline Identifier numbered (const char* what, int n) { return Identifier (String (what) + String (n)); }
    inline void describeSource (ValueTree root, const ValueTree& editState, const String& token)
    {
        root.setProperty (sourceID, token, nullptr);
        int num = 0;
        std::function<void (const ValueTree&)> tracks = [&] (const ValueTree& parent)
        {
            for (auto c : parent)
            {
                if (! te::TrackList::isTrack (c)) continue;
                if (c.hasType (te::IDs::TRACK)) root.setProperty (numbered ("maxTrack", ++num), c[te::IDs::id].toString(), nullptr);
                for (auto x : c) if (isPluginOf (x, te::AuxReturnPlugin::xmlTypeName)) root.setProperty (numbered ("maxBus", (int) x[te::IDs::busNum]), c[te::IDs::name].toString().substring (0, 20), nullptr);
                tracks (c);
            }
        };
        tracks (editState);
        for (auto b : editState.getChildWithName ("AUXBUSNAMES"))
            if (b[te::IDs::name].toString().isNotEmpty() && ! root.hasProperty (numbered ("maxBus", (int) b[te::IDs::bus]))) root.setProperty (numbered ("maxBus", (int) b[te::IDs::bus]), b[te::IDs::name].toString(), nullptr);
        if (auto t = editState.getChildWithName (te::IDs::TEMPOSEQUENCE); t.isValid()) root.appendChild (t.createCopy(), nullptr);
        if (editState.hasProperty (TempoEdit::offsetsID)) root.setProperty (TempoEdit::offsetsID, 1, nullptr);
    }

    // buses: one that comes with its return gets a free number here (and its name); a send to one that stayed behind goes to the
    // bus of the same name here, or is taken out. Returns how many sends were taken out
    // sameProject (a track template used in the song it was made in): its sends keep their numbers, a return only takes a new one
    // when its bus has a return already
    inline int mapBuses (te::Edit& edit, const ValueTree& root, Array<ValueTree>& trees, bool sameProject = false)
    {
        std::set<int> taken, returned, returnsHere;
        for (int b = 0; b < 32; ++b) if (edit.getAuxBusName (b).isNotEmpty()) taken.insert (b);
        for (auto* pl : te::getAllPlugins (edit, false))
        {
            if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (pl)) { taken.insert (r->busNumber.get()); returnsHere.insert (r->busNumber.get()); }
            if (auto* s = dynamic_cast<te::AuxSendPlugin*> (pl)) taken.insert (s->getBusNumber());
        }
        for (auto& t : trees) walk (t, [&] (ValueTree v) { if (isPluginOf (v, te::AuxReturnPlugin::xmlTypeName)) returned.insert ((int) v[te::IDs::busNum]); });
        std::map<int, int> to;
        for (int b : returned)
        {
            if (sameProject && returnsHere.count (b) == 0) { to[b] = b; continue; }
            int n = 0; while (n < 32 && taken.count (n)) ++n;
            if (n >= 32) continue;
            to[b] = n; taken.insert (n);
            edit.setAuxBusName (n, root[numbered ("maxBus", b)].toString().isNotEmpty() ? root[numbered ("maxBus", b)].toString() : "Bus " + String (n + 1));
        }
        int gone = 0;
        for (auto& t : trees)
            walk (t, [&] (ValueTree v)
            {
                const bool send = isPluginOf (v, te::AuxSendPlugin::xmlTypeName);
                if (! send && ! isPluginOf (v, te::AuxReturnPlugin::xmlTypeName)) return;
                const int b = v[te::IDs::busNum];
                if (sameProject && send && ! returned.count (b)) return;
                int n = to.count (b) ? to[b] : -1;
                if (n < 0 && send && ! returned.count (b)) n = ChainClipboard::busNamed (edit, root[numbered ("maxBus", b)].toString());
                if (n >= 0) v.setProperty (te::IDs::busNum, n, nullptr);
                else if (auto parent = v.getParent(); parent.isValid()) { parent.removeChild (v, nullptr); if (send) ++gone; }
            });
        return gone;
    }

    // (code-6: out of pasteTracks) before the new IDs: the side-chain keys are put aside, the "track 5" outputs told by the track's ID
    inline void detachLinks (const ValueTree& root, Array<ValueTree>& trees, bool outputsToo)
    {
        for (auto& t : trees)
            walk (t, [&] (ValueTree v)
            {
                if (v.hasProperty (te::IDs::sidechainSourceID)) { v.setProperty (keyFromID, v[te::IDs::sidechainSourceID].toString(), nullptr); v.removeProperty (te::IDs::sidechainSourceID, nullptr); }
                if (outputsToo && v.hasType (te::IDs::DEVICE) && v[te::IDs::name].toString().startsWith ("track "))
                {
                    const int n = v[te::IDs::name].toString().upToFirstOccurrenceOf ("(", false, false).trim().getTrailingIntValue();
                    v.setProperty (outToID, root[numbered ("maxTrack", n)].toString(), nullptr);
                    v.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr);
                }
            });
    }
    // ... and after them: keys and outputs to the tracks that came along; in the project they come from also to those that are there
    struct Links { std::vector<std::pair<te::EditItemID, te::EditItemID>> outputs; int keysGone = 0, outputsGone = 0; };       // (a track, the track it plays into)
    inline Links attachLinks (te::Edit& edit, Array<ValueTree>& trees, const te::EditItemID::IDMap& ids, bool foreign)
    {
        Links out;
        for (auto& t : trees)
            walk (t, [&] (ValueTree v)
            {
                if (v.hasProperty (keyFromID))
                {
                    const auto old = v[keyFromID].toString();
                    if (auto it = ids.find (te::EditItemID::fromString (old)); it != ids.end()) v.setProperty (te::IDs::sidechainSourceID, it->second, nullptr);
                    else if (! foreign) v.setProperty (te::IDs::sidechainSourceID, old, nullptr);
                    else if (te::EditItemID::fromString (old).isValid()) ++out.keysGone;
                    v.removeProperty (keyFromID, nullptr);
                }
                if (v.hasProperty (outToID))
                {
                    const auto old = te::EditItemID::fromString (v[outToID].toString());
                    const auto me = te::EditItemID::fromVar (v.getParent().getParent()[te::IDs::id]);
                    if (auto it = ids.find (old); it != ids.end()) out.outputs.push_back ({ me, it->second });
                    else if (! foreign && te::findAudioTrackForID (edit, old) != nullptr) out.outputs.push_back ({ me, old });
                    else ++out.outputsGone;
                    v.removeProperty (outToID, nullptr);
                }
            });
        return out;
    }
    inline void applyOutputs (te::Edit& edit, const Links& links)
    {
        for (auto& o : links.outputs)
            if (auto* t = te::findAudioTrackForID (edit, o.first))
                if (auto* dst = te::findAudioTrackForID (edit, o.second); dst != nullptr && dst != t && ! dst->getOutput().feedsInto (t)) t->getOutput().setOutputToTrack (dst);
    }

    // MIDI and clips that follow the tempo keep their beats at this project's tempo; the automation of a track goes with them when
    // nothing on that track stays in seconds
    inline void mapTempo (te::Edit& edit, const ValueTree& tempoState, Array<ValueTree>& trees)
    {
        std::vector<te::tempo::TempoChange> tempos; std::vector<te::tempo::TimeSigChange> sigs;
        for (auto c : tempoState)
        {
            const auto at = te::BeatPosition::fromBeats ((double) c[te::IDs::startBeat]);
            if (c.hasType (te::IDs::TEMPO)) tempos.push_back ({ at, jmax (1.0, (double) c.getProperty (te::IDs::bpm, 120.0)), (float) c[te::IDs::curve], (double) c.getProperty ("maxRampSteps", 0.0) });
            if (c.hasType (te::IDs::TIMESIG)) sigs.push_back ({ at, jmax (1, (int) c.getProperty (te::IDs::numerator, 4)), jmax (1, (int) c.getProperty (te::IDs::denominator, 4)), (bool) c[te::IDs::triplets] });
        }
        if (tempos.empty() || sigs.empty()) return;
        // (2026-12-26, c2-1) another signature there: the same place and speed in quarter notes (from 4/4 into 6/8 the notes ran twice as fast)
        const auto map = TempoEdit::BeatMap::between (TempoEdit::BeatMap::sigsOf (tempoState), TempoEdit::sigsNow (edit));
        const te::tempo::Sequence from (tempos, sigs, edit.engine.getEngineBehaviour().lengthOfOneBeatDependsOnTimeSignature()
                                                       ? te::tempo::LengthOfOneBeat::dependsOnTimeSignature : te::tempo::LengthOfOneBeat::isAlwaysACrotchet);
        auto& ts = edit.tempoSequence;
        auto beat = [&from] (double s) { return from.toBeats (te::TimePosition::fromSeconds (s)).inBeats(); };
        auto time = [&ts, &map] (double b) { return ts.toTime (te::BeatPosition::fromBeats (map (b))).inSeconds(); };
        for (auto& t : trees)
            walk (t, [&] (ValueTree track)
            {
                if (! te::TrackList::isTrack (track)) return;
                bool musical = false, seconds = false;
                for (auto c : track)
                {
                    if (! te::Clip::isClipState (c)) continue;
                    if (c.hasType (te::IDs::AUDIOCLIP) && ! (bool) c[te::IDs::autoTempo]) { seconds = true; continue; }
                    musical = true;
                    const double s = c[te::IDs::start], len = c[te::IDs::length], off = c[te::IDs::offset];
                    const double b = beat (s), at = time (b), ownOff = off * (beat (s + 0.01) - b) / 0.01, k = map.factorAt (b);
                    c.setProperty (te::IDs::start, at, nullptr);
                    c.setProperty (te::IDs::length, time (beat (s + len)) - at, nullptr);
                    c.setProperty (te::IDs::offset, ownOff * k * 0.01 / jmax (1.0e-6, ts.toBeats (te::TimePosition::fromSeconds (at + 0.01)).inBeats() - map (b)), nullptr);
                    if (map.same) continue;
                    const bool one = map.cuts (b, beat (s + len)).empty() || (double) c[te::IDs::loopLengthBeats] > 0.0;
                    const auto content = [&, k, one] (double x) { return one || x <= ownOff ? x * k : ownOff * k + map (b - ownOff + x) - map (b); };
                    TempoEdit::mapContent (c, k, content, content, nullptr);
                    TempoEdit::mapQuantize (c, k);
                }
                if (! musical || seconds) return;
                for (auto p : track)
                    if (p.hasType (te::IDs::PLUGIN))
                        for (auto curve : p)
                            if (curve.hasType (te::IDs::AUTOMATIONCURVE))
                                for (auto pt : curve) if (pt.hasProperty (te::IDs::t)) pt.setProperty (te::IDs::t, time (beat ((double) pt[te::IDs::t])), nullptr);
            });
    }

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
        { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);   // (2026-12-26, code-8: a copy emptied Redo)
          for (auto p : te::getAllPlugins (edit, false)) edit.flushPluginStateIfNeeded (*p); }   // plugin settings up to date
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
        describeSource (root, edit.state, projectToken (project));
        put (root);
        return tops.size();
    }

    // (2026-12-24) MIDI and clips that follow the tempo are kept in beats: another project's tempo gave them a wrong length and place
    inline const Identifier beatAtID ("maxClipBeat"), beatLenID ("maxClipBeats"), beatOffID ("maxClipBeatOffset"), beatNoteID ("maxClipBeatNote");
    inline void keepBeats (te::Edit& edit, te::Clip& c, ValueTree copy, double groupStart, double start, double length, double offset)
    {
        if (! TempoEdit::isMusical (c)) return;
        auto& ts = edit.tempoSequence;
        auto beat = [&ts] (double s) { return ts.toBeats (te::TimePosition::fromSeconds (s)).inBeats(); };
        copy.setProperty (beatAtID, beat (start) - beat (groupStart), nullptr);
        copy.setProperty (beatLenID, beat (start + length) - beat (start), nullptr);
        copy.setProperty (beatNoteID, ts.getTimeSigAt (te::TimePosition::fromSeconds (start + 1.0e-6)).denominator.get(), nullptr);      // (2026-12-26, c2-1)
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
    // sendsGone: how many sends had no bus to go to in this project and were left out
    inline int pasteTracks (Project& project, ValueTree root, PluginMode mode, int takeSettings = -1, int* sendsGone = nullptr)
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
                // (2026-12-26, render-settings-22) an empty project takes every tempo and signature change of the song, not only the first
                auto& ts = edit.tempoSequence;
                if (! empty || ts.getNumTempos() != 1 || ts.getNumTimeSigs() != 1) return;
                const auto map = root.getChildWithName (te::IDs::TEMPOSEQUENCE);
                if (const auto c = map.getChildWithName (te::IDs::TEMPO); c.hasProperty ("maxRampSteps")) ts.getTempo (0)->state.setProperty ("maxRampSteps", c["maxRampSteps"], &edit.getUndoManager());
                for (auto c : map)
                    if (const double b = c[te::IDs::startBeat]; b > 0.0 && c.hasType (te::IDs::TEMPO))
                        if (auto t = ts.insertTempo (te::BeatPosition::fromBeats (b), (double) c.getProperty (te::IDs::bpm, 120.0), (float) c[te::IDs::curve]); t != nullptr && c.hasProperty ("maxRampSteps"))
                            t->state.setProperty ("maxRampSteps", c["maxRampSteps"], &edit.getUndoManager());          // (app10-4: a ramp keeps its steps)
                for (auto c : map)
                    if (const double b = c[te::IDs::startBeat]; b > 0.0 && c.hasType (te::IDs::TIMESIG))
                        if (auto sig = ts.insertTimeSig (te::BeatPosition::fromBeats (b)))
                        { sig->numerator = (int) c.getProperty (te::IDs::numerator, 4); sig->denominator = (int) c.getProperty (te::IDs::denominator, 4); }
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
            if (! te::TrackList::isTrack (c)) continue;                 // (the source's tempo)
            auto t = c.createCopy();
            stripPlugins (t, mode);
            if (targetHasDrums) stripRoles (t);
            trackTrees.add (t);
        }
        // (2026-12-26, render-settings-2 / 22) from another project: its bus and track numbers are not ours
        const bool foreign = root.hasProperty (sourceID) && root[sourceID].toString() != projectToken (project);
        detachLinks (root, trackTrees, foreign);
        if (foreign)
        {
            const int gone = mapBuses (edit, root, trackTrees);
            if (sendsGone != nullptr) *sendsGone = gone;
            if (! root.hasProperty (TempoEdit::offsetsID)) for (auto& t : trackTrees) TempoEdit::keepOldOffsets (t, root.getChildWithName (te::IDs::TEMPOSEQUENCE));      // (c2-1: a template from before)
            mapTempo (edit, root.getChildWithName (te::IDs::TEMPOSEQUENCE), trackTrees);
        }
        for (auto& t : trackTrees) te::EditItemID::remapIDs (t, nullptr, edit, &ids);
        const auto links = attachLinks (edit, trackTrees, ids, foreign);
        auto after = project.selectedTrack != nullptr && project.selectedTrack->getParentFolderTrack() == nullptr
                   ? te::TrackInsertPoint (*project.selectedTrack, false) : te::TrackInsertPoint::getEndOfTracks (edit);
        int n = 0;
        te::Track::Ptr last;
        for (auto& t : trackTrees)
            if (auto nt = edit.insertTrack (last != nullptr ? te::TrackInsertPoint (*last, false) : after, t, nullptr))
            {
                last = nt; ++n;
            }
        applyOutputs (edit, links);
        // Step Rack patterns follow their channels (new track ids)
        if (patterns.isValid() && ! targetHasDrums)
        {
            auto target = project.getPatterns().getPatternsTree();
            std::set<String> mine;
            for (auto& [from, to] : ids) mine.insert (to.toString());
            for (auto p : patterns)
            {
                auto pc = p.createCopy();
                for (auto ch : pc)
                {
                    auto oldId = te::EditItemID::fromVar (ch[IDs::trackId]);
                    if (auto it = ids.find (oldId); it != ids.end()) ch.setProperty (IDs::trackId, it->second.toString(), nullptr);
                }
                auto here = target.getChildWithProperty (IDs::patternId, pc[IDs::patternId]);
                if (! here.isValid()) { target.appendChild (pc, nullptr); continue; }
                // (2026-12-26, code-1) the pattern is here still (its tracks were deleted): the pasted tracks' steps go into it
                for (int i = 0; i < pc.getNumChildren(); ++i)
                    if (const auto ch = pc.getChild (i); mine.count (ch[IDs::trackId].toString()) > 0 && ! here.getChildWithProperty (IDs::trackId, ch[IDs::trackId]).isValid())
                        here.appendChild (ch.createCopy(), &um);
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
        // (2026-12-26, ui-17) onto a frozen track: nothing is pasted, and it is said (-1)
        for (auto c : root)
            if (frozenSaid (tracks[baseIndex + (int) c[trackIndexID]])) return -1;
        auto at = edit.getTransport().getPosition().inSeconds();
        auto& sel = project.getSelection();
        sel.deselectAll();
        EdgeFades edges (edit);          // (2026-12-26, app-2-4) pasted back where it was cut: the short fades of the cut go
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
                // (c2-1) copied where the beat is another note (4/4 into 6/8): as long and as fast as it was
                const double here = ts.toBeats (te::TimePosition::fromSeconds (at)).inBeats(), was = v.getProperty (beatNoteID, 0);
                const double k = was > 0.0 ? ts.getTimeSigAt (te::TimePosition::fromSeconds (at + 1.0e-6)).denominator.get() / was : 1.0;
                if (k != 1.0) { const auto scaled = [k] (double x) { return x * k; }; TempoEdit::mapContent (v, k, scaled, scaled, nullptr); TempoEdit::mapQuantize (v, k); }
                const double b = here + (double) v[beatAtID] * k;
                const auto s = ts.toTime (te::BeatPosition::fromBeats (b)), e = ts.toTime (te::BeatPosition::fromBeats (b + (double) v[beatLenID] * k));
                v.setProperty (te::IDs::start, s.inSeconds(), nullptr);
                v.setProperty (te::IDs::length, (e - s).inSeconds(), nullptr);
                v.setProperty (te::IDs::offset, (double) v[beatOffID] * k / jmax (0.001, ts.getBeatsPerSecondAt (s)), nullptr);
                for (auto& id : { beatAtID, beatLenID, beatOffID, beatNoteID }) v.removeProperty (id, nullptr);
            }
            juce::ignoreUnused (len);
            if (auto nc = track->insertClipWithState (v))
            {
                sel.addToSelection (nc);
                ++n;
            }
        }
        edges.settle();
        return n;
    }
}
