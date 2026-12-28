#pragma once
#include "maxdsp/QuantizeGrid.h"
#include "Project.h"
#include "ClipRate.h"
#include "Resample.h"
#include <mutex>

//==============================================================================
// Smaller editing / mixing tools: FX chain presets, mix snapshots,
// strip silence, clip gain normalise / gain staging.
namespace Tools
{
    //==============================================================================
    // FX chain presets (.maxchain): every insert of a track with its slot number
    inline File chainsDir() { auto d = Settings::userDir().getChildFile ("Chains"); d.createDirectory(); return d; }

    // (track nullptr: the master)
    inline bool saveChain (te::Edit& edit, te::Track* t, const File& f)
    {
        auto* list = TrackHelpers::pluginListFor (edit, t);
        if (list == nullptr || ! TrackHelpers::hasFx (*list)) return false;
        const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);      // (2026-12-26, session-26: saving emptied Redo)
        XmlElement root ("MAXCHAIN");
        root.setAttribute ("name", f.getFileNameWithoutExtension());
        StringArray names;
        for (auto& [slot, plugin] : TrackHelpers::fxSlots (*list))
        {
            // (2026-12-27) of two that are compared (Quick FX, A / B) the one that is heard
            const auto pair = plugin->state["maxAB"].toString().upToLastOccurrenceOf (":", false, false);
            if (pair.isNotEmpty())
            {
                te::Plugin* other = nullptr;
                for (auto p : list->getPlugins()) if (p != plugin.get() && p->state["maxAB"].toString().upToLastOccurrenceOf (":", false, false) == pair) other = p;
                const bool isB = plugin->state["maxAB"].toString().endsWith (":B");
                const bool bLast = other == nullptr || (bool) (isB ? other->state : plugin->state).getProperty ("maxABheard", true);       // (both off: the one chosen last)
                if (other != nullptr && ! plugin->isEnabled() && (other->isEnabled() || isB != bLast)) continue;
            }
            plugin->flushPluginStateToValueTree();
            auto v = plugin->state.createCopy();
            v.removeProperty ("maxAB", nullptr); v.removeProperty ("maxABheard", nullptr);
            v.setProperty ("maxChainSlot", slot, nullptr);
            names.add (plugin->getName());
            if (auto x = v.createXml()) root.addChildElement (x.release());
        }
        root.setAttribute ("plugins", names.joinIntoString ("\n"));
        return root.writeTo (f);
    }
    inline bool saveChain (te::Track& t, const File& f) { return saveChain (t.edit, &t, f); }

    // the names of a chain's plug-ins (the first lines of the file say them; one saved before 2026-12-27 is read whole)
    inline String chainSummary (const File& f)
    {
        const auto dot = String (CharPointer_UTF8 (" \xc2\xb7 "));
        String head;
        if (FileInputStream in (f); in.openedOk()) { MemoryBlock b; in.readIntoMemoryBlock (b, 4096); head = String::fromUTF8 ((const char*) b.getData(), (int) b.getSize()); }
        StringArray n;
        if (const auto tag = head.fromFirstOccurrenceOf ("<MAXCHAIN", true, false).upToFirstOccurrenceOf (">", true, false); tag.contains (" plugins=\""))
        {
            if (auto x = parseXML (tag.trimCharactersAtEnd ("/>") + "/>")) n = StringArray::fromLines (x->getStringAttribute ("plugins"));
        }
        else if (auto x = parseXML (f))
            for (auto* c : x->getChildIterator()) { auto name = c->getStringAttribute ("name"); n.add (name.isNotEmpty() ? name : c->getStringAttribute ("type")); }
        n.removeEmptyStrings();
        return n.joinIntoString (dot);
    }

    inline int loadChain (te::Edit& edit, te::Track* t, const File& f, bool replace, const String& transaction = "Load FX chain")
    {
        auto xml = parseXML (f);
        if (xml == nullptr || ! xml->hasTagName ("MAXCHAIN")) return 0;
        auto* list = TrackHelpers::pluginListFor (edit, t);
        if (list == nullptr) return 0;
        if (transaction.isNotEmpty()) edit.getUndoManager().beginNewTransaction (transaction);
        if (replace)
            for (auto& [slot, plugin] : TrackHelpers::fxSlots (*list)) { juce::ignoreUnused (slot); plugin->deleteFromParent(); }
        // (2026-12-27) added: after what is there, in one piece (its slot numbers mixed it in between); on the master before the last one, as every plug-in
        const auto had = TrackHelpers::fxSlots (*list);
        const int base = had.isEmpty() ? 0 : had.getLast().first;
        int n = 0;
        for (auto* child : xml->getChildIterator())
        {
            auto v = ValueTree::fromXml (*child);
            if (! v.isValid()) continue;
            const auto slot = jmax (1, (int) v.getProperty ("maxChainSlot", n + 1));
            for (auto& id : { Identifier ("maxChainSlot"), Identifier ("maxAB"), Identifier ("maxABheard"), te::IDs::id, te::IDs::sidechainSourceID }) v.removeProperty (id, nullptr);
            // (2026-12-27) no automation of the song it was saved in, and new IDs inside it too, as a pasted plug-in
            std::function<void (ValueTree&)> strip = [&] (ValueTree& x) { for (int i = x.getNumChildren(); --i >= 0;) { auto c = x.getChild (i); if (c.hasType (te::IDs::AUTOMATIONCURVE)) x.removeChild (i, nullptr); else strip (c); } };
            strip (v);
            te::EditItemID::remapIDs (v, nullptr, edit);
            if (auto p = edit.getPluginCache().createNewPlugin (v))
            {
                TrackHelpers::insertAtSlot (edit, t, p, t == nullptr && base > 0 ? TrackHelpers::fxSlots (*list).getLast().first : base + slot);
                ++n;
            }
        }
        return n;
    }
    inline int loadChain (te::Track& t, const File& f, bool replace) { return loadChain (t.edit, &t, f, replace); }

    //==============================================================================
    // Mix snapshots: volume, pan, mute, solo, send levels and plugin bypass of every track and folder bus + master
    // (2026-12-26, commands-11: folders and sends were left out; a snapshot stored before has none and leaves them alone)
    inline const Identifier snapsID ("MAXSNAPSHOTS");

    inline void storeSnapshot (te::Edit& edit, int index)
    {
        auto* um = &edit.getUndoManager();             // (2026-12-26: storing over a used slot can be undone)
        um->beginNewTransaction ("Store mix snapshot");
        auto snaps = edit.state.getOrCreateChildWithName (snapsID, um);
        for (int i = snaps.getNumChildren(); --i >= 0;)
            if ((int) snaps.getChild (i).getProperty ("index") == index) snaps.removeChild (i, um);
        ValueTree snap ("SNAP");
        snap.setProperty ("index", index, nullptr);
        snap.setProperty ("time", Time::getCurrentTime().toString (true, true), nullptr);
        for (auto t : te::getAllTracks (edit))
        {
            auto* folder = dynamic_cast<te::FolderTrack*> (t);
            auto* audio = dynamic_cast<te::AudioTrack*> (t);
            if (folder == nullptr && audio == nullptr) continue;
            ValueTree tr ("T");
            tr.setProperty ("id", t->itemID.toString(), nullptr);
            if (folder != nullptr && TrackHelpers::hasFolderLevel (*folder)) tr.setProperty ("vol", TrackHelpers::folderSliderPos (*folder), nullptr);
            if (auto vp = folder != nullptr ? folder->getVolumePlugin() : audio->getVolumePlugin())
            {
                tr.setProperty ("vol", vp->getSliderPos(), nullptr);
                tr.setProperty ("pan", vp->getPan(), nullptr);
            }
            tr.setProperty ("mute", t->isMuted (false), nullptr);
            tr.setProperty ("solo", t->isSolo (false), nullptr);
            for (auto p : t->pluginList)
            {
                ValueTree pl ("P");
                pl.setProperty ("id", p->itemID.toString(), nullptr);
                pl.setProperty ("on", p->isEnabled(), nullptr);
                if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p)) pl.setProperty ("send", send->getGainDb(), nullptr);
                tr.appendChild (pl, nullptr);
            }
            snap.appendChild (tr, nullptr);
        }
        if (auto mv = edit.getMasterVolumePlugin()) snap.setProperty ("masterVol", mv->getSliderPos(), nullptr);
        snaps.appendChild (snap, um);
    }

    inline bool hasSnapshot (te::Edit& edit, int index)
    {
        auto snaps = edit.state.getChildWithName (snapsID);
        for (auto s : snaps) if ((int) s.getProperty ("index") == index) return true;
        return false;
    }

    inline bool recallSnapshot (te::Edit& edit, int index)
    {
        auto snaps = edit.state.getChildWithName (snapsID);
        ValueTree snap;
        for (auto s : snaps) if ((int) s.getProperty ("index") == index) snap = s;
        if (! snap.isValid()) return false;
        edit.getUndoManager().beginNewTransaction ("Recall mix snapshot");
        const ScopedValueSetter<bool> manySolos (Project::addingSolo(), true);        // (2026-12-26, code-13: Exclusive solo left only the last one)
        for (auto tr : snap)
        {
            auto id = te::EditItemID::fromVar (tr.getProperty ("id"));
            for (auto t : te::getAllTracks (edit))
            {
                if (t->itemID != id) continue;
                auto* folder = dynamic_cast<te::FolderTrack*> (t);
                auto* audio = dynamic_cast<te::AudioTrack*> (t);
                if (folder == nullptr && audio == nullptr) continue;
                if (folder != nullptr && tr.hasProperty ("vol")) TrackHelpers::setFolderSliderPos (*folder, (float) tr.getProperty ("vol"));
                if (auto vp = folder != nullptr ? folder->getVolumePlugin() : audio->getVolumePlugin())
                {
                    vp->setSliderPos ((float) tr.getProperty ("vol", vp->getSliderPos()));
                    vp->setPan ((float) tr.getProperty ("pan", vp->getPan()));
                }
                TrackSwitch::set (*t, te::IDs::mute, (bool) tr.getProperty ("mute"));
                TrackSwitch::set (*t, te::IDs::solo, (bool) tr.getProperty ("solo"));
                for (auto pl : tr)
                    for (auto p : t->pluginList)
                        if (p->itemID.toString() == pl.getProperty ("id").toString())
                        {
                            p->setEnabled ((bool) pl.getProperty ("on", true));
                            if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p); send != nullptr && pl.hasProperty ("send")) send->setGainDb ((float) pl.getProperty ("send"));
                        }
            }
        }
        if (auto mv = edit.getMasterVolumePlugin())
            if (snap.hasProperty ("masterVol")) mv->setSliderPos ((float) snap.getProperty ("masterVol"));
        return true;
    }

    //==============================================================================
    // the bar at a time: its number (from 1), its first beat and the next bar's (any time signature)
    struct BarAt { int number; double start, end; };
    inline BarAt barAt (te::TempoSequence& ts, te::TimePosition t)
    {
        const auto bb = ts.toBarsAndBeats (t);
        const double a = ts.toBeats (ts.toTime (te::tempo::BarsAndBeats { bb.bars, te::BeatDuration() })).inBeats();
        const double b = ts.toBeats (ts.toTime (te::tempo::BarsAndBeats { bb.bars + 1, te::BeatDuration() })).inBeats();
        return { bb.bars + 1, std::round (a * 1.0e6) / 1.0e6, std::round (b * 1.0e6) / 1.0e6 };
    }
    inline BarAt barAtBeat (te::TempoSequence& ts, double beat) { return barAt (ts, ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, beat) + 1.0e-6))); }

    // (2026-12-26, midi-6) every bar that touches the beats a .. b, in any time signature
    inline std::vector<BarAt> barsBetween (te::TempoSequence& ts, double a, double b)
    {
        std::vector<BarAt> out;
        for (auto bar = barAtBeat (ts, a); out.size() < 20000; bar = barAtBeat (ts, bar.end))
        {
            if (! out.empty() && bar.start <= out.back().start) break;
            out.push_back (bar);
            if (bar.end >= b || bar.end <= bar.start) break;
        }
        return out;
    }

    // (2026-12-26, midi-7) the engine's beat is the time signature's note (an eighth in 6/8): how many of them are a quarter note
    inline double beatsPerQuarter (te::TempoSequence& ts, te::TimePosition t) { return jmax (1, (int) ts.getTimeSigAt (t).denominator.get()) / 4.0; }

    // a grid value as the arrange has it (in quarter notes, 4 = a bar) -> the engine's beats at a place
    inline double gridInBeats (te::TempoSequence& ts, te::TimePosition t, double grid)
    {
        if (grid < 4.0 - 1.0e-6) return grid * beatsPerQuarter (ts, t);
        const auto bar = barAt (ts, t);
        return jmax (0.25, bar.end - bar.start);
    }

    // (2026-12-26, c3-4) a quantize grid for the hit at `beat`: its lines counted from that hit's bar line, as they are drawn. startPer: the
    // beatsPerQuarter the grid was made with (at the clip's start; the signature may change inside the clip)
    inline maxdsp::QuantizeGrid inBar (maxdsp::QuantizeGrid q, te::TempoSequence& ts, double beat, double startPer)
    {
        const auto bar = barAtBeat (ts, beat);
        const double k = beatsPerQuarter (ts, ts.toTime (te::BeatPosition::fromBeats (bar.start + 1.0e-6))) / startPer;
        q.gridBeats *= k; q.rangeBeats *= k;
        q.origin = bar.start; q.barEnd = bar.end;
        return q;
    }
    // ... the grid from the arrange's value (4 and more = the bar lines, whatever the bar)
    inline double quantizeStep (te::TempoSequence& ts, te::TimePosition t, double grid) { return grid < 4.0 - 1.0e-6 ? gridInBeats (ts, t, grid) : 1.0e6; }

    // a beat onto the grid, counted from its own bar line; step <= 0: the bar lines themselves
    inline double snapInBar (te::TempoSequence& ts, double beat, double step, bool floorIt)
    {
        const auto bar = barAtBeat (ts, beat);
        const double d = jmax (0.0, beat - bar.start);
        double lo = bar.start, hi = bar.end;
        if (step > 0.0) { lo = bar.start + std::floor (d / step + 1.0e-6) * step; hi = jmin (bar.end, lo + step); }
        return floorIt || beat - lo <= hi - beat ? lo : hi;
    }

    // a clip's Quantize: note names -> the engine's fractions of its beat, by the time signature
    inline const StringArray& clipQuantNames() { static const StringArray s { "Off", "1/4", "1/8", "1/16", "1/32", "1/8 T", "1/16 T", "1/32 T" }; return s; }
    inline double clipQuantBeats (int i, double perQuarter) { const double q[] = { 0, 1, 0.5, 0.25, 0.125, 1.0 / 3, 1.0 / 6, 1.0 / 12 }; return q[jlimit (0, 7, i)] * perQuarter; }
    inline const std::vector<std::pair<const char*, double>>& clipQuantTypes()
    {
        static const std::vector<std::pair<const char*, double>> t {
            { "(none)", 0.0 }, { "4 beats", 4.0 }, { "2 beats", 2.0 }, { "4/3 beat", 4.0 / 3 }, { "1 beat", 1.0 }, { "2/3 beat", 2.0 / 3 }, { "1/2 beat", 0.5 }, { "1/3 beat", 1.0 / 3 },
            { "1/4 beat", 0.25 }, { "1/6 beat", 1.0 / 6 }, { "1/8 beat", 0.125 }, { "1/12 beat", 1.0 / 12 }, { "1/16 beat", 1.0 / 16 }, { "1/24 beat", 1.0 / 24 }, { "1/32 beat", 1.0 / 32 } };
        return t;
    }
    inline String clipQuantType (int i, double perQuarter)
    {
        const double want = clipQuantBeats (i, perQuarter);
        for (auto& [n, b] : clipQuantTypes()) if (std::abs (b - want) < 1.0e-6) return n;
        return "(none)";
    }
    // which name a clip's setting has here (0 = off, -1 = a value without a name in the list)
    inline int clipQuantIndex (te::MidiClip& c)
    {
        const auto type = c.getQuantisation().getType (false);
        if (type == "(none)") return 0;
        const double per = beatsPerQuarter (c.edit.tempoSequence, c.getPosition().getStart());
        for (int i = 1; i < 8; ++i) if (clipQuantType (i, per) == type) return i;
        return -1;
    }

    // (2026-12-26, midi-12) where a note really plays, in the song's beats: the clip's Quantize and swing counted, as the engine does.
    // offset = the song's beat of the content's beat 0; quant / groove: which of the two to count
    struct Played { double start, end; };
    inline Played playedAt (te::MidiClip& c, const te::MidiNote& n, double offset, bool quant = true, bool groove = true)
    {
        double s = n.getStartBeat().inBeats() + offset;
        if (quant) s = c.getQuantisation().roundBeatToNearest (te::BeatPosition::fromBeats (s)).inBeats();
        double e = s + n.getLengthBeats().inBeats();
        if (groove && c.getGrooveTemplate().isNotEmpty())
            if (auto* t = c.edit.engine.getGrooveTemplateManager().getTemplateByName (c.getGrooveTemplate()); t != nullptr && ! t->isEmpty())
            {
                s = t->beatsTimeToGroovyTime (te::BeatPosition::fromBeats (s), c.getGrooveStrength()).inBeats();
                e = t->beatsTimeToGroovyTime (te::BeatPosition::fromBeats (e), c.getGrooveStrength()).inBeats();
            }
        return { s, jmax (s + 0.01, e) };
    }
    // a controller of a MIDI clip as a message; false = nothing to send
    inline bool controllerMessage (const te::MidiControllerEvent& e, int channel, MidiMessage& m)
    {
        const int type = e.getType(), v = e.getControllerValue();
        if (isPositiveAndBelow (type, 128))                               m = MidiMessage::controllerEvent (channel, type, jlimit (0, 127, v >> 7));
        else if (type == te::MidiControllerEvent::pitchWheelType)         m = MidiMessage::pitchWheel (channel, jlimit (0, 16383, v));
        else if (type == te::MidiControllerEvent::channelPressureType)    m = MidiMessage::channelPressureChange (channel, jlimit (0, 127, v >> 7));
        else if (type == te::MidiControllerEvent::aftertouchType)         m = MidiMessage::aftertouchChange (channel, jlimit (0, 127, e.getMetadata()), jlimit (0, 127, v >> 7));
        else if (type == te::MidiControllerEvent::programChangeType)      m = MidiMessage::programChange (channel, jlimit (0, 127, v >> 7));
        else return false;
        return true;
    }

    // the tempo written in a file's name (2026-12-26, dsp-24). "92 bpm" / "92bpm" counts always; a bare number ("Loop 92", "Take 90") only
    // for a loop: named one, or cut to 1, 2, 4, 8 or 16 bars at that tempo - never for a voice or a recorded take, nor over 45 s. 0: none
    inline bool voiceName (const String& name)
    {
        const auto n = name.toLowerCase(); const auto w = StringArray::fromTokens (n, " _-.()[]0123456789", {});
        for (auto* k : { "vox", "vocal", "vokal", "voice", "bgv", "adlib", "ad lib", "ad-lib", "acapella", "acappella", "choir" }) if (n.contains (k)) return true;
        for (auto* k : { "voc", "vocs", "vc", "rap", "take", "takes", "rec", "comp" }) if (w.contains (k)) return true;
        return false;
    }
    inline double tempoInName (const String& name, double seconds, bool& saysBpm)
    {
        saysBpm = false;
        const auto t = StringArray::fromTokens (name.toLowerCase().replace ("bpm", " bpm "), " _-()[]", {});
        StringArray w; for (auto x : t) { x = x.trimCharactersAtStart (".").trimCharactersAtEnd ("."); if (x.isNotEmpty()) w.add (x); }
        auto fits = [] (const String& x) { return x.containsOnly ("0123456789.") && x.getDoubleValue() >= 60.0 && x.getDoubleValue() <= 200.0; };
        for (int i = 0; i < w.size(); ++i) if (fits (w[i]) && w[i + 1] == "bpm") { saysBpm = true; return w[i].getDoubleValue(); }
        for (int i = 0; i + 1 < w.size(); ++i) if (w[i] == "bpm" && fits (w[i + 1])) { saysBpm = true; return w[i + 1].getDoubleValue(); }
        if (seconds <= 1.2 || seconds > 45.0 || voiceName (name)) return 0;
        const bool loop = name.containsIgnoreCase ("loop");
        StringArray bare; for (auto& x : w) if (! x.containsOnly ("0123456789.")) bare.addTokens (x, ".", {}); else if (! x.containsChar ('.')) bare.add (x);
        for (auto& x : bare)
            if (fits (x))
            {
                if (loop) return x.getDoubleValue();
                for (double quarters : { 4.0, 3.0 }) for (int bars : { 1, 2, 4, 8, 16 })
                    if (const double len = bars * quarters * 60.0 / x.getDoubleValue(); std::abs (seconds - len) < jmax (0.06, 0.005 * len)) return x.getDoubleValue();
            }
        return 0;
    }

    // (2026-12-26, midi-29) what a clip plays of its file, taken on the window's thread, so that a background thread can read it
    struct ClipPart
    {
        File file; double offset = 0, length = 0, speed = 1; bool reversed = false;
        std::vector<std::pair<double, double>> warp;       // (2026-12-26, c3-1) the stretch markers (source, warp: seconds of the file); empty: none moved
        double loopFrom = 0, loopLength = 0;               // (2026-12-26, app-2-5) heardPart: the loop, in the seconds of offset; 0: none
        // a time through the markers (back = heard -> file); past the first and last one it runs on at its own speed, as the engine plays it
        double through (double x, bool back) const
        {
            if (warp.size() < 2) return x;
            auto in = [back] (const std::pair<double, double>& p) { return back ? p.second : p.first; };
            auto out = [back] (const std::pair<double, double>& p) { return back ? p.first : p.second; };
            if (x <= in (warp.front())) return out (warp.front()) + x - in (warp.front());
            if (x >= in (warp.back())) return out (warp.back()) + x - in (warp.back());
            size_t lo = 0, hi = warp.size() - 1;
            while (hi - lo > 1) { const size_t m = (lo + hi) / 2; if (in (warp[m]) <= x) lo = m; else hi = m; }
            const double span = in (warp[hi]) - in (warp[lo]);
            return span <= 0.0 ? out (warp[lo]) : out (warp[lo]) + (x - in (warp[lo])) / span * (out (warp[hi]) - out (warp[lo]));
        }
        // seconds from the clip's start on the timeline <-> seconds of the file (a reversed clip: counted in the order it plays)
        double fileAt (double t) const    { return through ((offset + t) * speed, true); }
        double clipAt (double f) const    { return through (f, false) / speed - offset; }
        double readFrom() const           { return jmax (0.0, fileAt (0.0)); }          // where readPlain starts in the file
        String key (float sensitivity) const
        {
            String w; if (loopLength > 0.0) w << "|loop" << String (loopFrom, 6) << ">" << String (loopLength, 6);
            for (auto& m : warp) w << "|" << String (m.first, 6) << ">" << String (m.second, 6);
            return w + "|" + file.getFullPathName() + "|" + String (file.getLastModificationTime().toMilliseconds()) + "|" + String (offset, 6) + "|" + String (length, 6)
                 + "|" + String (speed, 8) + (reversed ? "|r|" : "|") + String (sensitivity, 4);
        }
    };
    inline ClipPart partOf (te::WaveAudioClip& c)
    {
        const auto pos = c.getPosition();
        ClipPart p { c.getOriginalFile(), pos.getOffset().inSeconds(), pos.getLength().inSeconds(), fileRate (c), c.getIsReversed(), {} };
        if (c.getWarpTime())
        {
            bool moved = false;
            for (auto* m : c.getWarpTimeManager().getMarkers())
            {
                p.warp.push_back ({ m->sourceTime.inSeconds(), m->warpTime.inSeconds() });
                moved = moved || std::abs (p.warp.back().first - p.warp.back().second) > 1.0e-7;
            }
            if (! moved || p.warp.size() < 2) p.warp.clear();
        }
        return p;
    }

    // (app-2-5) the same with the clip's loop: readClipAudio gives every round of it, as it is heard. (partOf leaves it out: what goes back to
    // places in the file - Chop, Audio to MIDI, Warp - counts on)
    inline ClipPart heardPart (te::WaveAudioClip& c)
    {
        auto p = partOf (c);
        if (c.isLooping()) { p.loopFrom = c.getLoopRange().getStart().inSeconds(); p.loopLength = c.getLoopRange().getLength().inSeconds(); }
        // (the engine's stretching reader takes the loop's start in the file's seconds, not in the clip's as its length - WaveNodeRealTime, loop.rescaled:
        // at another speed the round is heard from there)
        if (! c.getAutoTempo() && p.speed > 0.0) p.loopFrom /= p.speed;
        if (p.loopLength < 0.02) p.loopLength = 0.0;
        return p;
    }

    // (c3-1) the part of the file a clip plays, in the order it plays it, but not stretched (its pitch as it is: Audio to MIDI). A time in it
    // is at clipAt (readFrom() + t) of the clip. Any thread
    inline bool readPlain (const ClipPart& c, AudioBuffer<float>& buf, double& rate)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (c.file));
        if (reader == nullptr) return false;
        rate = reader->sampleRate;
        auto start = (int64) (c.readFrom() * rate);
        const auto len = jmin ((int64) (c.fileAt (c.length) * rate) - start, reader->lengthInSamples - start, (int64) std::numeric_limits<int>::max());
        if (len <= 0) return false;
        if (c.reversed) start = reader->lengthInSamples - start - len;       // (it plays the file backwards from its end)
        buf.setSize ((int) jmax (1u, reader->numChannels), (int) len);
        reader->read (&buf, 0, (int) len, start, true, true);
        if (c.reversed) buf.reverse (0, (int) len);
        return true;
    }

    // Reads the part of the source file a clip plays (mono-summed peak envelope)
    inline bool readClipAudio (const ClipPart& c, std::vector<float>& out, double& rate);
    inline bool readClipAudio (te::WaveAudioClip& c, std::vector<float>& out, double& rate) { return readClipAudio (partOf (c), out, rate); }
    inline bool readClipAudio (const ClipPart& c, std::vector<float>& out, double& rate)       // (any thread)
    {
        if (c.loopLength > 0.0)          // (app-2-5) one round is read, then laid behind itself from where the clip starts in it
        {
            auto once = c; once.offset = c.loopFrom; once.length = c.loopLength; once.loopLength = 0.0;
            std::vector<float> round;
            if (! readClipAudio (once, round, rate)) return false;
            const double per = c.loopLength * c.speed * rate, from = std::fmod (jmax (0.0, c.offset), c.loopLength) * c.speed * rate;
            out.assign ((size_t) jmax (0.0, c.length * c.speed * rate), 0.0f);
            for (size_t i = 0; i < out.size(); ++i)
                if (const auto k = (size_t) std::fmod (from + (double) i, per); k < round.size()) out[i] = round[k];
            return ! out.empty();
        }
        AudioBuffer<float> buf;
        if (! readPlain (c, buf, rate)) return false;
        const int len = buf.getNumSamples();
        out.assign ((size_t) len, 0.0f);
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            auto* d = buf.getReadPointer (ch);
            for (int i = 0; i < len; ++i) out[(size_t) i] = jmax (out[(size_t) i], std::abs (d[i]));
        }
        if (c.warp.empty()) return true;
        // (2026-12-26, c3-1) as it is heard: every moment from where the stretch markers take it (where it runs faster, the loudest of what it passes)
        const auto plain = std::move (out);
        const double first = c.offset * c.speed, from = c.readFrom();
        const double played = jmin (c.length * c.speed, c.through (from + len / rate, false) - first);
        const auto n = (int64) (played * rate);
        out.clear();
        if (n <= 0) return false;
        out.assign ((size_t) n, 0.0f);
        auto at = [&] (int64 i) { return (int64) std::floor ((c.through (first + (double) i / rate, true) - from) * rate); };
        for (int64 i = 0, a = at (0); i < n; ++i)
        {
            const auto b = at (i + 1);
            for (auto k = jmax ((int64) 0, a); k < jmin ((int64) len, jmax (a + 1, b)); ++k) out[(size_t) i] = jmax (out[(size_t) i], plain[(size_t) k]);
            a = b;
        }
        return true;
    }

    // Normalise: peak → targetDb (e.g. -1), or gain staging: RMS → targetDb (e.g. -18)
    // missing: how many dB it stays under the target (a clip's gain ends at +24 dB, app-2-11)
    inline bool normaliseClip (te::WaveAudioClip& c, float targetDb, bool useRms, float* missing = nullptr)
    {
        std::vector<float> a; double rate = 0;
        if (! readClipAudio (heardPart (c), a, rate)) return false;
        double peak = 0, sum = 0;
        for (auto v : a) { peak = jmax (peak, (double) v); sum += (double) v * v; }
        auto level = useRms ? std::sqrt (sum / jmax ((size_t) 1, a.size())) : peak;
        if (level < 1.0e-6) return false;
        auto currentDb = (float) Decibels::gainToDecibels (level);
        c.setGainDB (jlimit (-40.0f, 30.0f, targetDb - currentDb));
        if (missing != nullptr) *missing = targetDb - currentDb - c.getGainDB();
        return true;
    }

    // Strip silence: splits the clip around quiet passages and removes them
    inline int stripSilence (te::WaveAudioClip& c, float thresholdDb = -45.0f, double minSilence = 0.25, double pad = 0.03, bool newUndoStep = true)
    {
        std::vector<float> a; double rate = 0;
        if (! readClipAudio (heardPart (c), a, rate)) return 0;
        auto thr = Decibels::decibelsToGain (thresholdDb);
        auto speed = fileRate (c);
        const int hop = (int) (rate * 0.01);
        // 10 ms windows: loud or quiet
        std::vector<bool> loud;
        for (size_t i = 0; i < a.size(); i += (size_t) hop)
        {
            float m = 0;
            for (size_t k = i; k < jmin (a.size(), i + (size_t) hop); ++k) m = jmax (m, a[k]);
            loud.push_back (m > thr);
        }
        // collect silent ranges (in seconds of the clip timeline)
        std::vector<std::pair<double, double>> silent;
        int runStart = -1;
        for (int i = 0; i <= (int) loud.size(); ++i)
        {
            bool q = i < (int) loud.size() && ! loud[(size_t) i];
            if (q && runStart < 0) runStart = i;
            if (! q && runStart >= 0)
            {
                auto s = runStart * hop / rate / speed, e = i * hop / rate / speed;
                if (e - s >= minSilence) silent.push_back ({ s + (runStart == 0 ? 0.0 : pad), e - (i >= (int) loud.size() ? 0.0 : pad) });
                runStart = -1;
            }
        }
        if (silent.empty()) return 0;
        auto* ct = dynamic_cast<te::ClipTrack*> (c.getTrack());
        if (ct == nullptr) return 0;
        auto clipStart = c.getPosition().getStart().inSeconds();
        if (newUndoStep) c.edit.getUndoManager().beginNewTransaction ("Strip silence");
        Array<te::Clip::Ptr> doomed;
        // work from the end so earlier times stay valid
        te::Clip::Ptr current = &c;
        for (auto it = silent.rbegin(); it != silent.rend(); ++it)
        {
            auto s = te::TimePosition::fromSeconds (clipStart + it->first);
            auto e = te::TimePosition::fromSeconds (clipStart + it->second);
            if (current == nullptr) break;
            auto range = current->getPosition().time;
            te::Clip::Ptr tail;
            if (e < range.getEnd()) tail = ct->splitClip (*current, e);   // keep the part after the silence
            te::Clip::Ptr silencePart = current;
            if (s > range.getStart())
                silencePart = ct->splitClip (*current, s);                // current keeps the part before
            else
                current = nullptr;
            if (silencePart != nullptr) doomed.add (silencePart);
            juce::ignoreUnused (tail);
        }
        EdgeFades edges (c.edit);                // (2026-12-26, app-2-1)
        for (auto& d : doomed) d->removeFromParent();
        edges.settle();
        return doomed.size();
    }

    //==============================================================================
    // Transients of a clip, in seconds from the clip's start on the timeline.
    // sensitivity 0..1 (higher finds softer hits)
    // (2026-12-26, midi-29) from a ClipPart on any thread; the last ones are kept, so what a window has found in the background is
    // there at once when it is applied
    inline std::vector<double> findPartTransients (const ClipPart& c, float sensitivity);
    struct KeptTransients { std::mutex lock; std::vector<std::pair<String, std::vector<double>>> kept; };
    inline KeptTransients& keptTransients() { static KeptTransients k; return k; }
    // (2026-12-26, left-4) are they known already, without reading the file?
    inline bool knowsTransients (const ClipPart& c, float sensitivity = 0.5f)
    {
        auto& [lock, kept] = keptTransients();
        const auto key = c.key (sensitivity);
        const std::lock_guard<std::mutex> g (lock);
        for (auto& k : kept) if (k.first == key) return true;
        return false;
    }
    inline std::vector<double> clipTransients (const ClipPart& c, float sensitivity = 0.5f)
    {
        auto& [lock, kept] = keptTransients();
        const auto key = c.key (sensitivity);
        {
            const std::lock_guard<std::mutex> g (lock);
            for (auto& k : kept) if (k.first == key) return k.second;
        }
        auto hits = findPartTransients (c, sensitivity);
        const std::lock_guard<std::mutex> g (lock);
        if (kept.size() >= 200) kept.erase (kept.begin(), kept.begin() + 50);
        kept.push_back ({ key, hits });
        return hits;
    }
    inline std::vector<double> clipTransients (te::WaveAudioClip& c, float sensitivity = 0.5f) { return clipTransients (partOf (c), sensitivity); }
    inline std::vector<double> findPartTransients (const ClipPart& c, float sensitivity)
    {
        std::vector<double> out;
        std::vector<float> a; double rate = 0;
        if (! readClipAudio (c, a, rate)) return out;
        const int hop = 128;
        std::vector<float> env;
        for (size_t s = 0; s + hop <= a.size(); s += hop)
        {
            float e = 0;
            for (int i = 0; i < hop; ++i) e += a[s + (size_t) i] * a[s + (size_t) i];
            env.push_back (std::log10 (1.0e-9f + e / (float) hop));
        }
        std::vector<float> flux (env.size(), 0.0f);
        for (size_t i = 1; i < env.size(); ++i) flux[i] = jmax (0.0f, env[i] - env[i - 1]);
        const int win = 24;
        const float mult = jmap (sensitivity, 2.4f, 1.2f), floorDb = jmap (sensitivity, -3.5f, -5.5f);
        double last = -1.0;
        const double speed = c.speed;
        for (size_t i = 1; i + 1 < flux.size(); ++i)
        {
            float mean = 0; int n = 0;
            for (int k = -win; k <= win; ++k)
                if (auto j = (int) i + k; j >= 0 && j < (int) flux.size()) { mean += flux[(size_t) j]; ++n; }
            mean /= (float) jmax (1, n);
            if (flux[i] > mean * mult + 0.12f && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1] && env[i] > floorDb)
            {
                // step back to where the rise starts
                auto j = i;
                while (j > 0 && env[j - 1] < env[j] && i - j < 8) --j;
                auto t = (double) j * hop / rate / speed;
                if (t - last > 0.05) { out.push_back (t); last = t; }
            }
        }
        return out;
    }

    // Transients of a clip's whole source file, in seconds of the FILE (not the timeline): what Flex markers stick to.
    // Read once per file (and again when the file changes), then cached.
    // (2026-12-24) work on a background thread, then `done` on the window's (set by the main window; without it: at once)
    using BackgroundJob = std::function<void (const String&, std::function<void()>, std::function<void()>)>;
    inline BackgroundJob& background() { static BackgroundJob b; return b; }

    struct HitEntry { Time mod; std::vector<double> hits; };
    inline std::map<String, HitEntry>& hitCache() { static std::map<String, HitEntry> c; return c; }
    inline std::vector<double> findTransients (const File& f);

    inline const std::vector<double>& sourceTransients (te::WaveAudioClip& c)
    {
        auto& cache = hitCache();
        static const std::vector<double> none;
        auto f = c.getOriginalFile();
        if (! f.existsAsFile()) return none;
        auto key = f.getFullPathName();
        auto it = cache.find (key);
        if (it != cache.end() && it->second.mod == f.getLastModificationTime()) return it->second.hits;
        auto& entry = cache[key];
        entry.mod = f.getLastModificationTime();
        entry.hits = findTransients (f);
        return entry.hits;
    }

    // the same for paint and mouse moves: nothing until a background thread has read the file, then `ready` (a repaint)
    inline const std::vector<double>& transientsWhenReady (te::WaveAudioClip& c, std::function<void()> ready)
    {
        static const std::vector<double> none;
        const auto f = c.getOriginalFile();
        const auto key = f.getFullPathName();
        auto& cache = hitCache();
        if (auto it = cache.find (key); it != cache.end())
        {
            // (2026-12-26, session-30) the file may have been changed in another editor: its date is looked at once a second
            static std::map<String, uint32> looked;
            const auto now = Time::getMillisecondCounter();
            auto& last = looked[key];
            if (last != 0 && now - last < 1000) return it->second.hits;
            last = jmax ((uint32) 1, now);
            if (! f.existsAsFile() || it->second.mod == f.getLastModificationTime()) return it->second.hits;
        }
        if (! background()) return sourceTransients (c);
        static std::map<String, std::shared_ptr<std::atomic<bool>>> running;
        if (auto it = running.find (key); it != running.end() && ! it->second->load()) return none;
        auto over = running[key] = std::make_shared<std::atomic<bool>> (false);
        auto out = std::make_shared<HitEntry>();
        background() ("Finding the hits of " + f.getFileName(), [f, out, over] { out->mod = f.getLastModificationTime(); out->hits = findTransients (f); *over = true; },
                      [key, out, ready] { hitCache()[key] = *out; if (ready) ready(); });
        return none;
    }

    inline std::vector<double> findTransients (const File& f)
    {
        HitEntry entry;
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->lengthInSamples <= 0) return entry.hits;
        const double rate = reader->sampleRate;
        const int hop = 128;
        const auto len = jmin (reader->lengthInSamples, (int64) (rate * 60 * 30));
        std::vector<float> env;
        env.reserve ((size_t) (len / hop + 1));
        AudioBuffer<float> buf ((int) jmax (1u, reader->numChannels), 65536);
        double acc = 0; int cnt = 0;
        for (int64 pos = 0; pos < len; pos += 65536)
        {
            auto n = (int) jmin ((int64) 65536, len - pos);
            reader->read (&buf, 0, n, pos, true, true);
            for (int i = 0; i < n; ++i)
            {
                float m = 0;
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) m = jmax (m, std::abs (buf.getSample (ch, i)));
                acc += m * m;
                if (++cnt == hop) { env.push_back (std::log10 (1.0e-9f + (float) (acc / hop))); acc = 0; cnt = 0; }
            }
        }
        std::vector<float> flux (env.size(), 0.0f);
        for (size_t i = 1; i < env.size(); ++i) flux[i] = jmax (0.0f, env[i] - env[i - 1]);
        // running mean over +-24 hops (prefix sums: fast on long files)
        std::vector<double> pre (flux.size() + 1, 0.0);
        for (size_t i = 0; i < flux.size(); ++i) pre[i + 1] = pre[i] + flux[i];
        const int win = 24;
        double last = -1.0;
        for (size_t i = 1; i + 1 < flux.size(); ++i)
        {
            auto a = (size_t) jmax (0, (int) i - win), b = jmin (flux.size(), i + (size_t) win + 1);
            auto mean = (float) ((pre[b] - pre[a]) / (double) (b - a));
            if (flux[i] > mean * 1.8f + 0.12f && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1] && env[i] > -4.5f)
            {
                auto j = i;
                while (j > 0 && env[j - 1] < env[j] && i - j < 8) --j;
                auto t = (double) j * hop / rate;
                if (t - last > 0.05) { entry.hits.push_back (t); last = t; }
            }
        }
        return entry.hits;
    }

    // (308) what to quantize: the grid (triplets, swing, strength, range: maxdsp::QuantizeGrid), how many hits are
    // found, and optionally only a time range of the song (fills left alone). Edit time in seconds; to <= from = all.
    struct QuantizeRange { double from = 0.0, to = 0.0; bool contains (double t) const { return to <= from || (t >= from && t < to); } };

    // transient-based audio quantize: cut at each transient, move each slice so its
    // hit lands on the grid (by strength), then close the gaps with short crossfades.
    inline int quantizeAudio (te::WaveAudioClip& c, const maxdsp::QuantizeGrid& q, float sensitivity = 0.5f, QuantizeRange range = {}, bool newUndoStep = true);
    inline int quantizeAudio (te::WaveAudioClip& c, double gridBeats, float strength, float sensitivity = 0.5f)
    {
        // (2026-12-26, midi-7: the value is a note value, 4 = a bar)
        maxdsp::QuantizeGrid q; q.gridBeats = quantizeStep (c.edit.tempoSequence, c.getPosition().getStart(), gridBeats); q.strength = strength;
        return quantizeAudio (c, q, sensitivity);
    }
    inline int quantizeAudio (te::WaveAudioClip& c, const maxdsp::QuantizeGrid& q, float sensitivity, QuantizeRange range, bool newUndoStep)
    {
        auto* ct = dynamic_cast<te::ClipTrack*> (c.getTrack());
        if (ct == nullptr) return 0;
        auto hits = clipTransients (heardPart (c), sensitivity);        // (app-2-5: every round of a loop)
        auto clipStart = c.getPosition().getStart().inSeconds();
        auto clipEnd = c.getPosition().getEnd().inSeconds();
        const double pre = 0.005, xf = 0.006;
        std::vector<double> cuts;
        for (auto h : hits)
            if (h > pre + 0.01 && clipStart + h < clipEnd - 0.02 && range.contains (clipStart + h)) cuts.push_back (clipStart + h - pre);
        if (cuts.empty()) return 0;

        auto& edit = c.edit;
        if (newUndoStep) edit.getUndoManager().beginNewTransaction ("Audio quantize");
        // cut from the end so earlier times stay valid; slices[0] is the part before the first hit
        std::vector<te::Clip::Ptr> slices;
        te::Clip::Ptr current = &c;
        for (auto it = cuts.rbegin(); it != cuts.rend(); ++it)
            if (auto tail = ct->splitClip (*current, te::TimePosition::fromSeconds (*it)))
                slices.insert (slices.begin(), tail);
        slices.insert (slices.begin(), current);

        auto& ts = edit.tempoSequence;
        const double per = beatsPerQuarter (ts, te::TimePosition::fromSeconds (clipStart));
        auto targetOf = [&] (double sec)
        {
            auto b = ts.toBeats (te::TimePosition::fromSeconds (sec)).inBeats();
            return ts.toTime (te::BeatPosition::fromBeats (inBar (q, ts, b, per).target (b))).inSeconds();      // (c3-4: from its bar line)
        };
        // the first slice holds the clip head; a hit right at the clip start counts as slice 0's hit
        double prevHit = -1.0;
        int moved = 0;
        for (size_t i = 1; i < slices.size(); ++i)
        {
            auto& sl = slices[i];
            auto hit = sl->getPosition().getStart().inSeconds() + pre;
            auto newHit = targetOf (hit);
            if (newHit <= prevHit + 0.02) newHit = hit;                  // two hits on one grid line: leave it
            sl->setStart (te::TimePosition::fromSeconds (jmax (0.0, newHit - pre)), false, true);
            prevHit = newHit;
            if (std::abs (newHit - hit) > 0.0005) ++moved;
        }
        // edit smoothing: each slice runs into the next one with a short crossfade
        for (size_t i = 0; i + 1 < slices.size(); ++i)
        {
            auto left = dynamic_cast<te::AudioClipBase*> (slices[i].get());
            auto right = dynamic_cast<te::AudioClipBase*> (slices[i + 1].get());
            if (left == nullptr || right == nullptr) continue;
            auto lp = left->getPosition();
            auto want = right->getPosition().getStart().inSeconds() + xf - lp.getStart().inSeconds();
            auto speed = fileRate (*left);
            auto room = left->getSourceLength().inSeconds() / speed - lp.getOffset().inSeconds();
            auto len = jlimit (0.01, jmax (0.01, room), want);
            left->setLength (te::TimeDuration::fromSeconds (len), true);
            left->setFadeOut (te::TimeDuration::fromSeconds (jmin (xf, len * 0.5)));
            right->setFadeIn (te::TimeDuration::fromSeconds (jmin (xf * 0.5, right->getPosition().getLength().inSeconds() * 0.5)));
        }
        return moved;
    }

    //==============================================================================
    // Two mono (or stereo) clips -> one stereo file: first clip = left, second = right.
    // The new clip goes where the first one was; the two originals are muted.
    inline te::Clip::Ptr mergeToStereo (te::WaveAudioClip& left, te::WaveAudioClip& right, const File& folder)
    {
        auto& engine = left.edit.engine;
        auto& fm = engine.getAudioFileFormatManager().readFormatManager;
        std::unique_ptr<AudioFormatReader> rl (fm.createReaderFor (left.getOriginalFile())), rr (fm.createReaderFor (right.getOriginalFile()));
        if (rl == nullptr || rr == nullptr) return {};
        const double sr = rl->sampleRate;
        auto lp = left.getPosition(), rp = right.getPosition();
        auto start = jmin (lp.getStart().inSeconds(), rp.getStart().inSeconds());
        auto end = jmax (lp.getEnd().inSeconds(), rp.getEnd().inSeconds());
        auto total = (int) ((end - start) * sr);
        if (total <= 0) return {};
        AudioBuffer<float> out (2, total);
        out.clear();
        // (2026-12-26, code-14) as the clips are heard: with their gain and fades
        auto readInto = [&] (AudioFormatReader& r, te::WaveAudioClip& clip, const te::ClipPosition& p, int ch)
        {
            auto len = (int) (p.getLength().inSeconds() * r.sampleRate);
            AudioBuffer<float> tmp ((int) jmax (1u, r.numChannels), len);
            r.read (&tmp, 0, len, (int64) (p.getOffset().inSeconds() * r.sampleRate), true, true);
            auto dst = (int) ((p.getStart().inSeconds() - start) * sr);
            auto g = clip.getGain() / (float) tmp.getNumChannels();
            const int in = jmin (len, (int) (clip.getFadeIn().inSeconds() * r.sampleRate)), outN = jmin (len, (int) (clip.getFadeOut().inSeconds() * r.sampleRate));
            for (int c = 0; c < tmp.getNumChannels(); ++c)
            {
                auto* d = tmp.getWritePointer (c);
                for (int i = 0; i < in; ++i) d[i] *= te::AudioFadeCurve::alphaToGainForType (clip.getFadeInType(), (float) i / (float) in);
                for (int i = 0; i < outN; ++i) d[len - 1 - i] *= te::AudioFadeCurve::alphaToGainForType (clip.getFadeOutType(), (float) i / (float) outN);
            }
            for (int c = 0; c < tmp.getNumChannels(); ++c)
            {
                if (std::abs (r.sampleRate - sr) < 0.5) { out.addFrom (ch, dst, tmp, c, 0, jmin (len, total - dst), g); continue; }
                const auto v = maxresample::convert (tmp.getReadPointer (c), len, r.sampleRate, sr);      // (2026-12-24: a file of another rate)
                out.addFrom (ch, dst, v.data(), jmin ((int) v.size(), total - dst), g);
            }
        };
        readInto (*rl, left, lp, 0);
        readInto (*rr, right, rp, 1);
        auto* track = dynamic_cast<te::ClipTrack*> (left.getTrack());
        if (track == nullptr) return {};
        folder.createDirectory();
        // (2026-12-26, c10-5) a "/" in a clip's name, or a full disk, gave a clip without a file and two muted originals
        auto f = folder.getNonexistentChildFile (File::createLegalFileName (left.getName() + " + " + right.getName() + " (stereo)"), ".wav");
        bool written = false;
        {
            WavAudioFormat wav;
            const int bits = out.getMagnitude (0, total) > 1.0f ? 32 : 24;           // (over 0 dB with the clip gain: float, nothing is cut off)
            std::unique_ptr<OutputStream> os (f.createOutputStream());
            std::unique_ptr<AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os.get(), sr, 2, bits, {}, 0) : nullptr);
            if (w != nullptr) { os.release(); written = w->writeFromAudioSampleBuffer (out, 0, total) && w->flush(); }
        }
        if (! written) { f.deleteFile(); return {}; }
        auto clip = track->insertWaveClip (f.getFileNameWithoutExtension(), f,
                                           { { te::TimePosition::fromSeconds (start), te::TimeDuration::fromSeconds (end - start) }, {} }, false);
        if (clip == nullptr) return {};
        left.setMuted (true);
        right.setMuted (true);
        return clip;
    }
}
