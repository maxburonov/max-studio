#pragma once
#include "Common.h"
#include "SettingsCore.h"
#include "PluginWindow.h"
#include "Plugins.h"
#include "Bridge.h"

//==============================================================================
// A plugin entry the user can pick (external or built-in)
//==============================================================================
// Time-stretch algorithms offered for audio clips (like Reaper's per-item pitch shift / time stretch mode)
namespace StretchModes
{
    struct Choice { te::TimeStretcher::Mode mode; const char* name; const char* hint; };
    inline const std::vector<Choice>& all()
    {
        static const std::vector<Choice> v {
            { te::TimeStretcher::maxSoloist,         "Soloist",                     "Vocals, rap, solo instruments, bass: no phasiness (best for a single voice)" },
            { te::TimeStretcher::signalsmithDefault, "Polyphonic",                "Full mixes, chords, pads, groups" },
            { te::TimeStretcher::signalsmithCheaper, "Polyphonic light",          "Like above with less CPU" },
            { te::TimeStretcher::soundtouchBetter,   "Beats",                     "Drums and percussive loops" },
        };
        return v;
    }
    inline String nameOf (te::TimeStretcher::Mode m)
    {
        for (auto& c : all()) if (c.mode == m) return c.name;
        return m == te::TimeStretcher::disabled ? String ("Off") : String ("Other");
    }
    // a voice: by the track's icon (set by AI or by hand) or its name
    inline bool isVoiceTrack (const te::Track* t)
    {
        if (t == nullptr) return false;
        auto icon = t->state.getProperty (IDs::trackIcon).toString();
        if (icon == "vocal" || icon == "choir" || icon == "sax" || icon == "trumpet") return true;
        auto n = t->getName().toLowerCase();
        for (auto w : { "vox", "vocal", "voc ", "voice", "adlib", "ad-lib", "ad lib", "acapella", "acappella", "lead v", "rap", "choir" })
            for (int at = n.indexOf (w); at >= 0; at = n.indexOf (at + 1, w))
                if (at == 0 || ! CharacterFunctions::isLetter (n[at - 1])) return true;     // (a word start: "rap" is not in "Trap")
        return false;
    }
    // the mode a clip gets the first time it is stretched / warped
    inline te::TimeStretcher::Mode preferredFor (const te::Clip& c)
    {
        if (isVoiceTrack (c.getTrack()) && Prefs::flag ("stretch.voiceSoloist")) return te::TimeStretcher::maxSoloist;
        const te::TimeStretcher::Mode modes[] = { te::TimeStretcher::signalsmithDefault, te::TimeStretcher::signalsmithCheaper, te::TimeStretcher::soundtouchBetter };
        return modes[jlimit (0, 2, Prefs::choice ("stretch.default"))];
    }
}

struct PluginChoice
{
    String id;            // unique identifier
    String name, maker, category;
    bool isInstrument = false;
    String xmlType;       // te xml type
    PluginDescription desc;

    // Groups for Quick FX. Decided from the plugin's own category and its name
    // (common product names of the big makers included); user overrides win.
    static StringArray groups()
    {
        return { "Mastering", "EQ", "Compressor", "Limiter", "Reverb", "Delay", "Saturation",
                 "Modulation", "Pitch", "De-esser", "Vocal", "Stereo", "Metering", "Utility", "Other" };
    }

    static String categoryFor (const PluginDescription& d)
    {
        auto over = Settings::get().getValue ("fxGroup:" + d.createIdentifierString());
        if (over.isNotEmpty()) return over;
        if (d.isInstrument) return "Instrument";
        auto c = d.category.toLowerCase();
        auto n = d.name.toLowerCase();
        auto words = StringArray::fromTokens (n.replaceCharacters ("-_.()", "     "), " ", {});
        auto has  = [&] (StringRef s) { return n.contains (s); };
        auto word = [&] (StringRef s) { return words.contains (String (s)); };
        auto cat  = [&] (StringRef s) { return c.contains (s); };
        auto any  = [&] (std::initializer_list<const char*> l) { for (auto x : l) if (has (x)) return true; return false; };
        auto anyW = [&] (std::initializer_list<const char*> l) { for (auto x : l) if (word (x)) return true; return false; };

        if (any ({ "ozone", "master", "maxim", "multiband", "linear phase mb", "wlm", "dither", "abbey road tg", "elevate", "invisible limiter" })
            || anyW ({ "l1", "l2", "l3", "lm", "mb" }))
            return "Mastering";
        if (any ({ "de-ess", "deess", "sibilance", "pro-ds" })) return "De-esser";
        if (any ({ "verb", "room", "plate", "hall", "spring", "chamber", "space", "ir-", "convol" })) return "Reverb";
        if (any ({ "delay", "echo", "supertap", "doppler" })) return "Delay";
        if (any ({ "limit" })) return "Limiter";
        if (any ({ "comp", "dynamic", "la-2", "la2a", "1176", "cla-2", "cla-3", "cla-76", "fairchild", "dbx", "vca", "opto", "rvox", "rbass", "c1 ", "c4 ", "c6 ", "vocal rider", "bass rider", "gate", "expander", "transient", "trans-x", "smack" })
            || anyW ({ "c1", "c4", "c6", "rcomp", "hcomp", "ssl" }) || cat ("dynamics"))
            return has ("rider") ? "Vocal" : "Compressor";
        if (any ({ "eq", "q10", "q-clone", "puigtec", "pultec", "filter", "api 5", "neve", "scheps 73", "f6", "f-6", "rbass", "renaissance equal", "pro-q" }) || cat ("eq") || cat ("filter"))
            return "EQ";
        if (any ({ "tune", "pitch", "harmon", "octav", "melodyne", "vocalign", "doubler", "formant" })) return "Pitch";
        if (any ({ "vocal", "vox" })) return "Vocal";
        if (word ("amp") || any ({ "satur", "distort", "decap", "tape", "j37", "kramer", "tube", "drive", "crush", "lofi", "lo-fi", "amplifier", "exciter", "aphex", "vitamin" }) || cat ("distortion"))
            return "Saturation";
        if (any ({ "chorus", "flang", "phas", "modul", "trem", "vibrato", "rotary", "ensemble", "metaflanger", "mondomod" }) || cat ("modulation"))
            return "Modulation";
        if (word ("s1") || any ({ "imager", "width", "stereo", "mid/side", "center" })) return "Stereo";
        if (any ({ "meter", "analy", "loud", "scope", "spectr", "pax", "wlm", "insight" }) || cat ("analyzer")) return "Metering";
        if (any ({ "gain", "trim", "utility", "phase", "inpher" }) || cat ("tools")) return "Utility";
        return "Other";
    }

    // (302) the list is built once and reused: building it (a category guessed from every plugin's name, ~1500
    // plugins) stopped the menus for 353 ms each time. Rebuilt when the plugin list grows / shrinks, the AU / VST3
    // choice changes, or a group is set by hand (invalidate()).
    static inline std::atomic<int> generation { 0 };
    static void invalidate() { ++generation; }

    static Array<PluginChoice> all (te::Engine& engine, bool includeInstruments = true)
    {
        struct Cached { int types = -1, prefer = -1, gen = -1; Array<PluginChoice> list; };
        static CriticalSection lock;
        static Cached cache[2];
        const int types = engine.getPluginManager().knownPluginList.getNumTypes(), prefer = Prefs::choice ("plugins.prefer"), gen = generation.load();
        {
            const ScopedLock sl (lock);
            auto& c = cache[includeInstruments ? 1 : 0];
            if (c.types == types && c.prefer == prefer && c.gen == gen) return c.list;
        }
        auto list = build (engine, includeInstruments);
        const ScopedLock sl (lock);
        cache[includeInstruments ? 1 : 0] = { types, prefer, gen, list };
        return list;
    }

    static Array<PluginChoice> build (te::Engine& engine, bool includeInstruments)
    {
        Array<PluginChoice> list;

        auto addBuiltIn = [&] (const String& xml, const String& name, const String& cat, bool inst)
        {
            PluginChoice pc;
            pc.id = "builtin:" + xml;
            pc.name = name; pc.maker = "Max Studio"; pc.category = cat;
            pc.isInstrument = inst; pc.xmlType = xml;
            if (inst && ! includeInstruments) return;
            list.add (pc);
        };

        addBuiltIn (ChannelEQPlugin::xmlTypeName,      "Max EQ",         "EQ", false);
        addBuiltIn (te::EqualiserPlugin::xmlTypeName,  "MS EQ",          "EQ", false);
        addBuiltIn (MaxCompPlugin::xmlTypeName,        "Max Compressor", "Compressor", false);
        addBuiltIn (MaxGBusPlugin::xmlTypeName,        "Max G-Bus",      "Compressor", false);
        addBuiltIn (MaxATypePlugin::xmlTypeName,       "Max A-Type",     "Vocal", false);
        addBuiltIn (MaxBreathPlugin::xmlTypeName,      "Max Breath",     "Vocal", false);
        addBuiltIn (MaxGlowPlugin::xmlTypeName,        "Max Glow",       "Vocal", false);
        addBuiltIn (MaxTapePlugin::xmlTypeName,        "Max Tape",       "Saturation", false);
        addBuiltIn (MaxRackPlugin::xmlTypeName,        "Max Virtual Mix Rack", "Vocal", false);
        addBuiltIn (MaxVoicePlugin::xmlTypeName,       "Max Voice",      "Vocal", false);
        addBuiltIn (MaxGuidePlugin::xmlTypeName,       "Max Guide",      "Vocal", false);
        addBuiltIn (MaxRemixPlugin::xmlTypeName,       "Max Remix FX", "Modulation", false);
        addBuiltIn (MaxSamplerPlugin::xmlTypeName,     "Max Sampler", "Instrument", true);
        addBuiltIn (te::CompressorPlugin::xmlTypeName, "MS Compressor",  "Compressor", false);
        addBuiltIn (MaxVerbPlugin::xmlTypeName,        "Max Verb",       "Reverb", false);
        addBuiltIn (te::ReverbPlugin::xmlTypeName,     "MS Reverb",      "Reverb", false);
        addBuiltIn (te::DelayPlugin::xmlTypeName,      "MS Delay",       "Delay", false);
        addBuiltIn (te::ChorusPlugin::xmlTypeName,     "MS Chorus",      "Modulation", false);
        addBuiltIn (te::PhaserPlugin::xmlTypeName,     "MS Phaser",      "Modulation", false);
        addBuiltIn (te::LowPassPlugin::xmlTypeName,    "MS Filter",      "EQ", false);
        addBuiltIn (te::PitchShiftPlugin::xmlTypeName, "MS Pitch Shift", "Pitch", false);
        addBuiltIn (te::SamplerPlugin::xmlTypeName,    "MS Sampler",     "Instrument", true);
        addBuiltIn (te::FourOscPlugin::xmlTypeName,    "MS 4OSC Synth",  "Instrument", true);

        for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        {
            if (d.isInstrument && ! includeInstruments) continue;
            PluginChoice pc;
            pc.id = d.createIdentifierString();
            pc.name = d.name; pc.maker = d.manufacturerName;
            pc.category = categoryFor (d);
            pc.isInstrument = d.isInstrument;
            pc.xmlType = te::ExternalPlugin::xmlTypeName;
            pc.desc = d;
            list.add (pc);
        }
        // Settings > Plugins: a plugin installed as both AU and VST3 shows once
        if (const int pref = Prefs::choice ("plugins.prefer"); pref > 0)
        {
            const String keep = pref == 1 ? "VST3" : "AudioUnit", drop = pref == 1 ? "AudioUnit" : "VST3";
            auto same = [] (const PluginChoice& a, const PluginChoice& b)
            { return a.name.equalsIgnoreCase (b.name) && a.maker.equalsIgnoreCase (b.maker) && a.isInstrument == b.isInstrument; };
            for (int i = list.size(); --i >= 0;)
            {
                if (list[i].desc.pluginFormatName != drop) continue;
                for (auto& o : list) if (o.desc.pluginFormatName == keep && same (o, list[i])) { list.remove (i); break; }
            }
        }
        return list;
    }

    static std::optional<PluginChoice> find (te::Engine& e, const String& id)
    {
        for (auto& c : all (e))
            if (c.id == id)
                return c;
        return {};
    }

    // a universal plugin (arm64 + x86-64) that would not open natively: remember it and open its Intel code
    // through Max Bridge from now on (only plugins that fail are bridged, never the ones that work)
    te::Plugin::Ptr bridgeIfFailed (te::Edit& edit, te::Plugin::Ptr made) const
    {
        auto* ext = dynamic_cast<te::ExternalPlugin*> (made.get());
        if (ext == nullptr || ext->getAudioPluginInstance() != nullptr || desc.pluginFormatName.contains ("(Intel)")) return made;
        File bundle (desc.fileOrIdentifier);
        if (! bundle.exists() || ! MaxBridge::archsOf (bundle).x86_64) return made;
       #if JUCE_MAC && JUCE_ARM
        BridgeSupport::log ("NATIVE LOAD FAILED " + desc.name + " (" + desc.pluginFormatName + "): " + ext->getLoadError() + " - trying Max Bridge");
        BridgeSupport::force (bundle.getFullPathName());
        auto d = desc;
        d.pluginFormatName = desc.pluginFormatName == "AudioUnit" ? MaxBridge::formatName (MaxBridge::au)
                           : desc.pluginFormatName == "VST" ? MaxBridge::formatName (MaxBridge::vst2) : MaxBridge::formatName (MaxBridge::vst3);
        edit.engine.getPluginManager().knownPluginList.addType (d);
        PluginChoice again (*this);
        again.desc = d;
        auto bridged = again.create (edit);
        if (auto* b = dynamic_cast<te::ExternalPlugin*> (bridged.get()); b != nullptr && b->getAudioPluginInstance() != nullptr)
        {
            made->deleteFromParent();
            return bridged;
        }
       #else
        ignoreUnused (edit);
       #endif
        return made;
    }

    te::Plugin::Ptr create (te::Edit& edit) const
    {
        if (xmlType == te::ExternalPlugin::xmlTypeName)
        {
            // a plugin with a saved default opens with it ("Set as default" in its window)
            auto def = PluginPresets::defaultFile (desc);
            if (def.existsAsFile())
            {
                auto v = te::ExternalPlugin::create (edit.engine, desc);
                auto st = PluginPresets::stateFromFile (def);
                if (st.isNotEmpty()) v.setProperty (te::IDs::state, st, nullptr);
                auto made = edit.getPluginCache().createNewPlugin (v);
                return made != nullptr ? bridgeIfFailed (edit, made) : made;
            }
            auto made = edit.getPluginCache().createNewPlugin (xmlType, desc);
            return made != nullptr ? bridgeIfFailed (edit, made) : made;
        }

        PluginDescription d;
        d.name = name;
        return edit.getPluginCache().createNewPlugin (xmlType, d);
    }
};

//==============================================================================
// Helpers working on Tracktion objects
namespace TrackHelpers
{
    // (2026-12-24) For a render of tracks on their own: a track that plays into another track (or into nothing) is not
    // built by the engine's render, so its file came out silent. While this lives such tracks play straight to the output;
    // put back after, no undo step.
    struct DirectOut
    {
        DirectOut (te::Edit& e, const juce::BigInteger& tracks)
        {
            auto all = te::getAllTracks (e);
            for (int i = 0; i < all.size(); ++i)
            {
                auto* at = tracks[i] ? dynamic_cast<te::AudioTrack*> (all[i]) : nullptr;
                if (at == nullptr) continue;
                auto* dst = at->getOutput().getDestinationTrack();
                if (dst != nullptr ? tracks[all.indexOf (dst)] : ! at->getOutput().outputsToNone()) continue;    // (its destination is in the render too, or it is heard already)
                auto dev = at->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
                if (! dev.isValid()) continue;
                saved.push_back ({ dev, dev[te::IDs::name] });
                dev.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr);
            }
        }
        ~DirectOut() { for (auto& [v, name] : saved) v.setProperty (te::IDs::name, name, nullptr); }
        std::vector<std::pair<ValueTree, var>> saved;
        JUCE_DECLARE_NON_COPYABLE (DirectOut)
    };

    // one track rendered as if it were alone: its mute (and its folders'), other tracks' solo and its routing do not count
    struct HeardAlone
    {
        HeardAlone (te::Edit& e, te::Track& t) : tracks (withFolders (t)), iso (e, tracks), direct (e, bitOf (e, t)) { e.updateMuteSoloStatuses(); }      // (at once: the engine does it a message later, and the file began with silence)
        static te::Track::Array withFolders (te::Track& t)
        {
            te::Track::Array a; a.add (&t);
            for (auto* f = t.getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack()) a.add (f);
            return a;
        }
        static juce::BigInteger bitOf (te::Edit& e, te::Track& t) { juce::BigInteger b; if (auto i = te::getAllTracks (e).indexOf (&t); i >= 0) b.setBit (i); return b; }
        te::Track::Array tracks;
        te::FreezePointPlugin::ScopedTrackSoloIsolator iso;
        DirectOut direct;
        JUCE_DECLARE_NON_COPYABLE (HeardAlone)
    };

    // Track > Re-colour Tracks by Type: every track gets its category's colour (Undo puts the old ones back);
    // clips that had the track's colour follow it
    inline int recolourByType (te::Edit& e)
    {
        e.getUndoManager().beginNewTransaction ("Re-colour tracks by type");
        int n = 0;
        for (auto t : te::getAllTracks (e))
        {
            if (t->isMasterTrack() || t->isTempoTrack() || t->isMarkerTrack() || t->isChordTrack() || t->isArrangerTrack()) continue;
            auto cat = TrackPalette::categoryOf (t->getName(), t->state.getProperty (IDs::trackIcon).toString());
            auto isFolder = dynamic_cast<te::FolderTrack*> (t) != nullptr;
            // a track that plays an instrument (not a drum rack's channel): the one instrument green
            bool inst = false;
            if (auto at = dynamic_cast<te::AudioTrack*> (t); at != nullptr && cat != "drums" && cat != "perc")
                for (auto* p : at->pluginList) if (p->isSynth()) inst = true;
            if (cat.isEmpty() && ! isFolder && ! inst && TrackPalette::mode() != 4) continue;          // not recognised: it keeps its colour
            auto nc = isFolder ? TrackPalette::forFolder (cat.isEmpty() ? TrackPalette::named ("Slate") : TrackPalette::forCategory (cat))
                               : inst ? TrackPalette::instrument() : TrackPalette::forCategory (cat);
            auto old = t->getColour();
            if (old == nc) continue;
            t->setColour (nc);
            if (auto ct = dynamic_cast<te::ClipTrack*> (t))
                for (auto c : ct->getClips())
                    if (c->getColour() == old) c->setColour (nc);
            ++n;
        }
        return n;
    }

    // Picks a take. Tracktion's own setCurrentTake only knows takes stored as project
    // items and silently DELETES file takes (what recording without a project makes),
    // so file takes are switched by pointing the clip at the take's file.
    // which take plays (matched by file, so it also works for file takes)
    inline int currentTake (te::WaveAudioClip& w)
    {
        auto takes = w.state.getChildWithName (te::IDs::TAKES);
        auto cur = w.state[te::IDs::source].toString();
        auto curFile = te::SourceFileReference::findFileFromString (w.edit, cur);
        for (int i = 0; i < takes.getNumChildren(); ++i)
        {
            auto s = takes.getChild (i)[te::IDs::source].toString();
            if (s == cur || (curFile != File() && te::SourceFileReference::findFileFromString (w.edit, s) == curFile)) return i;
        }
        return w.getCurrentTake();
    }

    // a clip's state to copy somewhere else, WITH its ARA edits (Melodyne notes etc.):
    // the plugin's edits are archived into the copy, and the copy restores them when it starts.
    // (Without this a copied / moved Melodyne clip came back untouched.)
    inline void dropARAArchive (ValueTree& v)
    {
        for (auto id : { te::IDs::araArchive, te::IDs::araArchiveSourceID, te::IDs::araArchiveModID, te::IDs::araDocumentArchiveID })
            v.removeProperty (id, nullptr);
    }

    // (user 2026-11-13) a copy of a Melodyne clip is LINKED to it: both play one shared set of Melodyne edits, an edit
    // in either is heard in both. The link is the original's ID (the engine names the shared modification after it).
    // Settings > Editing > "Melodyne copies stay linked" turns it off; Item > "Unlink Melodyne Copy" separates one clip.
    static const Identifier araLink ("maxAraLink");
    inline bool araLinkCopies() { return Settings::get().getBoolValue ("edit.araLinkCopies", true); }
    inline void linkARACopy (te::Clip& c)
    {
        auto acb = dynamic_cast<te::AudioClipBase*> (&c);
        if (acb == nullptr || ! acb->isUsingARA() || ! araLinkCopies()) return;
        if (! c.state.hasProperty (araLink)) c.state.setProperty (araLink, (int64) c.itemID.getRawID(), nullptr);
    }
    // linked = another clip of the project shares its link id (after Unlink it has an id of its own)
    inline bool isLinkedARACopy (te::Clip& c)
    {
        if (! c.state.hasProperty (araLink)) return false;
        const auto id = c.state[araLink];
        for (auto t : te::getClipTracks (c.edit))
            for (auto o : t->getClips())
                if (o != &c && o->state[araLink] == id) return true;
        return false;
    }
    // its own modification again (a clone of the shared one: the edits so far are kept)
    // (2026-11-14, review H7) undoable, and the clip takes its own modification at once (it kept sharing the edits until
    // the project was opened again)
    inline void unlinkARACopy (te::Clip& c)
    {
        c.state.setProperty (araLink, (int64) (Random::getSystemRandom().nextInt64() & 0x7fffffffffffffffLL), &c.edit.getUndoManager());
        if (auto acb = dynamic_cast<te::AudioClipBase*> (&c))
            if (auto proxy = acb->getARAProxy()) proxy->contentHasChanged();
    }


    inline ValueTree copyClipState (te::Clip& c)
    {
        auto acb = dynamic_cast<te::AudioClipBase*> (&c);
        bool ara = acb != nullptr && acb->isUsingARA() && acb->getARAProxy() != nullptr;
        if (ara) linkARACopy (c);
        if (ara) acb->captureARAStateToValueTree();
        auto v = c.state.createCopy();
        if (ara)
        {
            T_ARA_DBG ("Max Studio copy of clip '" << c.getName() << "': archive " << v[te::IDs::araArchive].toString().length() << " chars, mod "
                       << v[te::IDs::araArchiveModID].toString() << ", source " << v[te::IDs::araArchiveSourceID].toString().substring (0, 12));
            dropARAArchive (c.state);        // the original keeps playing from its live plugin state
        }
        return v;
    }

    // makes the ARA archive ready for a te:: call that copies the clip state itself (duplicateClip);
    // call clearARACapture afterwards
    inline void captureARAForCopy (te::Clip& c)
    {
        if (auto acb = dynamic_cast<te::AudioClipBase*> (&c); acb != nullptr && acb->isUsingARA() && acb->getARAProxy() != nullptr)
        {
            linkARACopy (c);                 // the duplicate made next carries the link
            acb->captureARAStateToValueTree();
        }
    }
    inline void clearARACapture (te::Clip& c) { auto v = c.state; dropARAArchive (v); }
    // (2026-12-26, arrange-1) the clips of a track and of everything inside it: a copied track lost their Melodyne edits
    inline Array<te::Clip::Ptr> clipsInside (te::Track& t)
    {
        Array<te::Clip::Ptr> out;
        for (auto ct : te::getClipTracks (t.edit))
            if (ct == &t || ct->isAChildOf (t))
                for (auto c : ct->getClips()) out.add (c);
        return out;
    }
    // after a MOVE (not a copy) the archive taken for it is dropped once the clip plays from its new place, so a stale one
    // can never be restored over newer edits later
    inline void clearARACaptureLater (te::Clip& c)
    {
        Timer::callAfterDelay (3000, [e = &c.edit, id = c.itemID]
        {
            if (LiveEdit::current != e) return;
            if (auto* cl = te::findClipForID (*e, id))
                if (auto acb = dynamic_cast<te::AudioClipBase*> (cl); acb != nullptr && acb->getARAProxy() != nullptr)
                    clearARACapture (*cl);
        });
    }

    // Low Latency mode (control bar): plugins that delay the sound more than a few ms are bypassed while
    // recording / playing live, and come back exactly as they were when it is switched off
    static const Identifier llBypassed ("maxLLBypassed");
    inline bool lowLatencyOn (te::Edit& e) { return (bool) e.state.getProperty ("maxLowLatency", false); }
    inline int setLowLatency (te::Edit& e, bool on, double limitMs = 3.0)
    {
        int n = 0;
        // (2026-12-26, session-13) a mode, not an edit: past Undo like its marks (Undo switched the plug-ins off again, unseen)
        auto enable = [] (te::Plugin& p, bool b) { p.state.setProperty (te::IDs::enabled, b, nullptr); if (b) p.reset(); };
        auto visit = [&] (te::PluginList& list)
        {
            for (auto p : list.getPlugins())
            {
                if (on)
                {
                    if (p->isEnabled() && p->canBeDisabled() && ! p->isSynth() && p->getLatencySeconds() * 1000.0 > limitMs)
                    { p->state.setProperty (llBypassed, true, nullptr); enable (*p, false); ++n; }
                }
                else if (p->state.getProperty (llBypassed, false))
                { p->state.removeProperty (llBypassed, nullptr); enable (*p, true); ++n; }
            }
        };
        for (auto t : te::getAllTracks (e)) if (t->isAudioTrack() || t->isFolderTrack()) visit (t->pluginList);      // (2026-12-24: folder buses too)
        visit (e.getMasterPluginList());
        if (on) e.state.setProperty ("maxLowLatency", true, nullptr); else e.state.removeProperty ("maxLowLatency", nullptr);
        if (n > 0) e.restartPlayback();       // (2026-12-26, sound-8) they leave the graph and come back into it: only so the delay goes
        return n;
    }

    inline void selectTake (te::WaveAudioClip& w, int i)
    {
        auto takes = w.state.getChildWithName (te::IDs::TAKES);
        if (! isPositiveAndBelow (i, takes.getNumChildren())) return;
        auto src = takes.getChild (i)[te::IDs::source].toString();
        if (w.edit.engine.getProjectManager().getProjectItem (te::ProjectItemRef (src)) != nullptr) { w.setCurrentTake (i); return; }
        w.state.setProperty (te::IDs::source, src, &w.edit.getUndoManager());
    }

    static const Identifier maxSlot ("maxSlot");

    inline bool isFxPlugin (te::Plugin& p)
    {
        return dynamic_cast<te::VolumeAndPanPlugin*> (&p) == nullptr
            && dynamic_cast<te::LevelMeterPlugin*> (&p) == nullptr
            && dynamic_cast<te::AuxSendPlugin*> (&p) == nullptr
            && dynamic_cast<te::AuxReturnPlugin*> (&p) == nullptr
            && dynamic_cast<MonitorPlugin*> (&p) == nullptr
            && dynamic_cast<TransientPlugin*> (&p) == nullptr
            && dynamic_cast<te::VCAPlugin*> (&p) == nullptr          // (2026-12-26, c4-8: a folder's level, not an insert - "Bypass all" switched it off)
            && ! p.isSynth();
    }

    inline te::PluginList* pluginListFor (te::Edit& edit, te::Track* t)
    {
        if (t == nullptr) return &edit.getMasterPluginList();
        return &t->pluginList;
    }

    inline int slotOf (te::Plugin& p, int fallback)
    {
        return (int) p.state.getProperty (maxSlot, fallback);
    }

    // FX plugins of a track with their slot numbers (1-based)
    inline Array<std::pair<int, te::Plugin::Ptr>> fxSlots (te::PluginList& list)
    {
        Array<std::pair<int, te::Plugin::Ptr>> out;
        int next = 1;
        for (auto p : list.getPlugins())
        {
            if (! isFxPlugin (*p)) continue;
            int s = slotOf (*p, next);
            s = jmax (s, next);
            out.add ({ s, p });
            next = s + 1;
        }
        return out;
    }

    // one switch for every effect of a track / the master (hear it with and without them). It switches off only
    // the effects that are on, marks them, and switching back on turns on just those (an effect you had
    // switched off stays off). Instruments are never bypassed. One undo step.
    inline bool allFxBypassed (te::PluginList& list)
    {
        for (auto& s : fxSlots (list)) if ((bool) s.second->state.getProperty ("maxBypassAll", false)) return true;
        return false;
    }
    inline bool hasFx (te::PluginList& list) { return ! fxSlots (list).isEmpty(); }
    inline void toggleAllFx (te::PluginList& list, te::Edit& edit)
    {
        auto& um = edit.getUndoManager();
        const bool back = allFxBypassed (list);
        um.beginNewTransaction (back ? "Plug-ins Back On" : "Bypass All Plug-ins");
        if (back)            // (c4-8) a folder's VCA that an older version switched off with them
            for (auto p : list.getPlugins())
                if (dynamic_cast<te::VCAPlugin*> (p) != nullptr && (bool) p->state.getProperty ("maxBypassAll", false)) { p->setEnabled (true); p->state.removeProperty ("maxBypassAll", &um); }
        for (auto& s : fxSlots (list))
        {
            auto& p = *s.second;
            if (back)
            {
                if ((bool) p.state.getProperty ("maxBypassAll", false)) { p.setEnabled (true); p.state.removeProperty ("maxBypassAll", &um); }
            }
            else if (p.isEnabled())
            {
                p.setEnabled (false); p.state.setProperty ("maxBypassAll", true, &um);
            }
        }
    }

    inline te::Plugin* findInstrument (te::Track* t)
    {
        if (t == nullptr) return nullptr;
        for (auto p : t->pluginList.getPlugins())
            if (p->isSynth())
                return p;
        return nullptr;
    }

    // Insert plugin at a given slot (classic style, gaps allowed)
    // A bus's return must come before its effects (else the reverb gets silence and the dry
    // send is added after it). Earlier versions could put it after them: move it back.
    inline void fixReturnOrder (te::Edit& edit)
    {
        for (auto t : te::getAudioTracks (edit))
        {
            auto& list = t->pluginList;
            for (auto p : list.getPlugins())
                if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                {
                    int want = 0;
                    for (auto q : list.getPlugins())
                        if (q->isSynth() && list.indexOf (q) < list.indexOf (ret)) want = list.indexOf (q) + 1;
                    if (list.indexOf (ret) != want)
                    {
                        te::Plugin::Ptr keep (ret);
                        keep->removeFromParent();
                        list.insertPlugin (keep, want, nullptr);
                    }
                    break;
                }
        }
    }

    // ---- where a send taps its channel: 0 after the fader, 1 before it (after the inserts), 2 before the inserts (dry).
    // (2026-12-26, mixer-19 / 37) one rule for the strip, Routing and Copy routing. The place in the chain decides; what was
    // chosen is kept on the send (maxTap), so on a track without inserts a pre-fader and a dry send are told apart. An
    // insert that is switched off counts too.
    static const Identifier maxTap ("maxTap");
    inline te::VolumeAndPanPlugin* faderOf (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t)) return at->getVolumePlugin();
        if (auto ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getVolumePlugin();
        return nullptr;
    }
    inline int sendTapOf (te::Track& t, te::Plugin& send)
    {
        auto& list = t.pluginList;
        auto* vp = faderOf (t);
        const int me = list.indexOf (&send);
        if (vp == nullptr || me > list.indexOf (vp)) return 0;
        for (int i = 0; i < me; ++i)
            if (auto* p = list[i]; ! p->isSynth() && dynamic_cast<te::AuxReturnPlugin*> (p) == nullptr && dynamic_cast<te::AuxSendPlugin*> (p) == nullptr)
                return 1;
        return (int) send.state.getProperty (maxTap, 2) == 1 ? 1 : 2;
    }
    inline int indexForTap (te::Track& t, int tap)
    {
        auto& list = t.pluginList;
        auto* vp = faderOf (t);
        const int vol = vp != nullptr ? list.indexOf (vp) : -1;
        if (tap == 1) return vol;
        if (tap == 0) return vol < 0 ? -1 : vol + 1;
        int i = 0;                                         // dry: after the instrument and the returns at the top
        while (i < list.size() && (list[i]->isSynth() || dynamic_cast<te::AuxReturnPlugin*> (list[i]) != nullptr)) ++i;
        return i;
    }

    // (2026-12-26, c4-9) the level the master had before M is no longer wanted once its fader was moved up by hand
    static const Identifier preMuteDb ("maxPreMuteDb");
    inline void forgetMuteLevel (te::VolumeAndPanPlugin& vp)
    {
        if (vp.getVolumeDb() > -90.0f && vp.state.hasProperty (preMuteDb)) vp.state.removeProperty (preMuteDb, &vp.edit.getUndoManager());
    }

    // (2026-12-26, c4-8) the first insert makes a plain folder a bus: it gets the fader and the meter of one in the same undo step, and
    // the level its VCA had, with the automation (app4-11: the points stayed on the VCA, the new fader did not follow them). The VCA goes to
    // 0 dB. A folder that has inserts already (an older project) is left alone
    inline void makeFolderBus (te::FolderTrack& f)
    {
        if (f.isSubmixFolder() || f.getVolumePlugin() != nullptr) return;
        auto& cache = f.edit.getPluginCache();
        auto v = te::VolumeAndPanPlugin::create();
        auto* vca = f.getVCAPlugin();
        if (vca != nullptr && ! vca->isEnabled()) vca = nullptr;
        if (auto& arm = f.edit.getAutomationRecordManager(); vca != nullptr && arm.isParameterRecording (vca->volParam.get())) arm.punchOut (false);
        v.setProperty (te::IDs::volume, vca != nullptr ? vca->getSliderPos() : te::decibelsToVolumeFaderPosition (0.0f), nullptr);
        auto fader = cache.createNewPlugin (v);
        if (fader != nullptr) f.pluginList.insertPlugin (fader, -1, nullptr);
        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (fader.get()); vp != nullptr && vca != nullptr)
        {
            auto* um = &f.edit.getUndoManager();
            auto &from = vca->volParam->getCurve(), &to = vp->volParam->getCurve();
            for (int i = 0; i < from.getNumPoints(); ++i) to.addPoint (from.getPointTime (i), from.getPointValue (i), from.getPointCurve (i), um);
            if (from.bypass.get()) to.bypass = true;
            for (int i = from.getNumPoints(); --i >= 0;) from.removePoint (i, um);
            // (app4-4) by the parameter: a changed property alone is only the saved text, the VCA went on taking its level off as well. In Read
            // for the moment: while the song plays in Touch this is not a move of the fader
            const auto mode = f.state[te::IDs::automationMode];
            f.state.setProperty (te::IDs::automationMode, juce::VariantConverter<te::AutomationMode>::toVar (te::AutomationMode::read), nullptr);
            vca->setVolumeDb (0.0f);
            if (mode.isVoid()) f.state.removeProperty (te::IDs::automationMode, nullptr); else f.state.setProperty (te::IDs::automationMode, mode, nullptr);
        }
        if (auto p = cache.createNewPlugin (te::LevelMeterPlugin::create())) f.pluginList.insertPlugin (p, -1, nullptr);
    }

    inline void insertAtSlot (te::Edit& edit, te::Track* track, te::Plugin::Ptr plugin, int slot)
    {
        auto& list = *pluginListFor (edit, track);
        auto slots = fxSlots (list);

        if (plugin->isSynth() && track != nullptr)
        {
            if (auto existing = findInstrument (track))
                existing->deleteFromParent();
            list.insertPlugin (plugin, 0, nullptr);
            return;
        }

        if (auto* folder = dynamic_cast<te::FolderTrack*> (track)) makeFolderBus (*folder);

        // find list index: before the first fx in this slot or a later one (2026-12-26, mixer-15: the one that is there
        // moves down), else after last fx, and always before the track's volume/meter plugins
        int index = -1;
        for (auto& s : slots)
            if (s.first >= slot) { index = list.indexOf (s.second.get()); break; }

        if (index < 0)
        {
            if (slots.size() > 0)
                index = list.indexOf (slots.getLast().second.get()) + 1;
            else
            {
                index = 0;
                for (auto p : list.getPlugins())   // after the instrument and a bus's return, so effects get its signal
                    if (p->isSynth() || dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr) index = list.indexOf (p) + 1;
                // (2026-12-26, mixer-19) and after the dry sends: they stay before the inserts
                if (track != nullptr)
                    while (index < list.size() && dynamic_cast<te::AuxSendPlugin*> (list[index]) != nullptr && sendTapOf (*track, *list[index]) == 2) ++index;
            }

            if (track != nullptr)
            {
                if (auto at = dynamic_cast<te::AudioTrack*> (track))
                    if (auto vp = at->getVolumePlugin())
                        index = jmin (index, list.indexOf (vp));
                // a folder bus too: its inserts go before its fader (pre-fader, as on a track)
                if (auto ft = dynamic_cast<te::FolderTrack*> (track))
                    if (auto vp = ft->getVolumePlugin())
                        index = jmin (index, list.indexOf (vp));
            }
        }

        plugin->state.setProperty (maxSlot, slot, &edit.getUndoManager());      // (2026-12-26, mixer-34: Undo gives the old slot back too)
        list.insertPlugin (plugin, jmax (0, index), nullptr);
    }

    // "Next free slot after the last plug-in". On master the last plugin stays pinned
    // (limiter rule): the new plugin goes into the nearest free slot before it.
    inline int nextSlot (te::Edit& edit, te::Track* track)
    {
        auto slots = fxSlots (*pluginListFor (edit, track));
        if (slots.isEmpty()) return 1;

        if (track == nullptr) // master
        {
            auto last = slots.getLast().first;
            for (int s = last - 1; s >= 1; --s)
            {
                bool used = false;
                for (auto& x : slots) if (x.first == s) used = true;
                if (! used) return s;
            }
            // no gap: the pinned last plugin's slot (insertAtSlot goes before it, and it moves one down; 2026-12-26, mixer-34:
            // it was written here, also when nothing was added after all, and Undo left it there)
            return last;
        }

        return slots.getLast().first + 1;
    }

    // some plugins (AUv3, large VST3s) finish loading a moment after insertion
    inline void openWhenReady (te::Plugin::Ptr p, int attempt)
    {
        auto open = [p, attempt, e = &p->edit]
        {
            if (LiveEdit::current != e) return;                // (2026-12-26, code-10: the project was closed meanwhile)
            if (p->getOwnerList() == nullptr) return;          // removed meanwhile
            // a window that is there but hidden (closed by the system, an editor that went away) is made again
            if (auto* ws = p->windowState.get(); ws != nullptr && ws->pluginWindow != nullptr && ! ws->pluginWindow->isVisible())
                ws->hideWindowForShutdown();          // (deletes the window)
            p->showWindowExplicitly();
            if (attempt == 11 && p->windowState != nullptr && ! p->windowState->isWindowShowing())
                Settings::appDataDir().getChildFile ("plugin-windows.log").appendText (Time::getCurrentTime().toString (true, true) + "  " + p->getName()
                    + " would not open: window " + String (p->windowState->pluginWindow != nullptr ? "exists" : "missing")
                    + ", modal components " + String (ModalComponentManager::getInstance()->getNumModalComponents()) + "\n");
            if (p->windowState != nullptr && ! p->windowState->isWindowShowing() && attempt < 12)
                openWhenReady (p, attempt + 1);
        };
        // the first try right away (next message), later ones wait for slow loaders
        if (attempt == 0) MessageManager::callAsync (open);
        else Timer::callAfterDelay (200, open);
    }

    // (2026-12-26, tools-65) an instrument, an effect or a preset dragged out of the browser ("maxchoice:"): what letting it go on a
    // track (nullptr: the master, or no track) does; slot -1: after the last one
    inline std::function<void (te::Track*, int slot, bool onMaster)>& browserDrop() { static std::function<void (te::Track*, int, bool)> f; return f; }

    // (2026-12-28) one of two compared plug-ins (Quick FX, A / B) leaves its place (deleted here, or moved to another track): the
    // other one is a plain plug-in again and is on - it stood there switched off, with the mark, and nothing showed why
    inline void leavePair (te::Plugin& p, UndoManager* um)
    {
        const auto id = p.state["maxAB"].toString().upToLastOccurrenceOf (":", false, false);
        if (id.isEmpty()) return;
        if (auto* l = p.getOwnerList())
            for (auto o : l->getPlugins())
                if (o != &p && o->state["maxAB"].toString().upToLastOccurrenceOf (":", false, false) == id) { o->state.removeProperty ("maxAB", um); o->state.removeProperty ("maxABheard", um); o->setEnabled (true); }
        p.state.removeProperty ("maxAB", um); p.state.removeProperty ("maxABheard", um);
    }
    // (2026-12-27) how often each plug-in was put in by the user: Quick FX shows the most used first
    inline std::map<String, int>& fxCounts()
    {
        static std::map<String, int> m = []
        {
            std::map<String, int> r;
            for (auto& l : StringArray::fromLines (Settings::get().getValue ("fxCounts"))) if (l.contains ("\t")) r[l.upToLastOccurrenceOf ("\t", false, false)] = l.fromLastOccurrenceOf ("\t", false, false).getIntValue();
            return r;
        }();
        return m;
    }
    inline void countFx (const String& id)
    {
        auto& m = fxCounts(); ++m[id];
        StringArray l; for (auto& [k, n] : m) l.add (k + "\t" + String (n));
        Settings::get().setValue ("fxCounts", l.joinIntoString ("\n"));
    }

    // Inserts the plugin and (by default) opens its window right away, so it is
    // visible in front of the main window instead of only sitting in the slot.
    inline te::Plugin::Ptr addPluginToTrack (te::Edit& edit, te::Track* track, const PluginChoice& choice, int slot = -1, bool openWindow = true)
    {
        if (auto p = choice.create (edit))
        {
            insertAtSlot (edit, track, p, slot > 0 ? slot : nextSlot (edit, track));
            Settings::pushRecentFx (choice.id); countFx (choice.id);
            if (openWindow && Prefs::flag ("plugins.openOnAdd"))
                openWhenReady (p, 0);
            return p;
        }
        return {};
    }

    //==============================================================================
    // Every new track starts with the channel EQ (Max Studio's own Channel EQ by default; Options can pick another
    // plugin, e.g. Pro-Q, or switch it off). Flat by default, so it costs nothing to the sound or the CPU.
    inline std::optional<PluginChoice> defaultEq (te::Engine& engine)
    {
        auto id = Settings::get().getValue ("defaultEqId");
        auto list = PluginChoice::all (engine, false);
        if (id.isNotEmpty())
            for (auto& c : list) if (c.id == id) return c;
        for (auto& c : list) if (c.xmlType == ChannelEQPlugin::xmlTypeName) return c;
        for (auto want : { "pro-q 4", "pro-q4", "pro-q 3" })
        {
            // prefer the VST3 / AU stereo version, not "(Mono)" or multichannel variants
            std::optional<PluginChoice> best;
            for (auto& c : list)
                if (c.name.toLowerCase().contains (want))
                    if (! best || c.name.length() < best->name.length()) best = c;
            if (best) return best;
        }
        return {};
    }

    // (every way of adding a track calls this: the new-track settings are applied here too)
    inline te::Plugin::Ptr addDefaultEq (te::Edit& edit, te::Track* track)
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (track))
            if (auto* vp = at->getVolumePlugin())
                if (const float db[] = { 0.0f, -6.0f, -10.0f }; std::abs (vp->getVolumeDb()) < 0.01f)
                    vp->setVolumeDb (db[jlimit (0, 2, Prefs::choice ("mix.newTrackDb"))]);
        if (track == nullptr || ! Settings::get().getBoolValue ("defaultEqOnNewTracks", true)) return {};
        auto choice = defaultEq (edit.engine);
        if (! choice) return {};
        if (auto p = choice->create (edit))
        {
            insertAtSlot (edit, track, p, 1);
            return p;
        }
        return {};
    }

    // instrument track = made as one, or already playing an instrument / sampler
    inline bool isInstrumentTrack (te::Track& t)
    {
        return t.state.getProperty ("maxKind").toString() == "instrument" || findInstrument (&t) != nullptr;
    }

    // (2026-12-26, midi-1 / arrange-4) R on a track without an input, the one rule for the header, the mixer strip, the FaderPort and the
    // Track Manager: an instrument gets the MIDI inputs (never an audio input), an audio track the first audio input - without taking it
    // from the track that has it. Set by the main window: routeMidiForArm = Project::routeMidiTo, armStatus = the status line
    inline std::function<void (te::AudioTrack&)> routeMidiForArm;
    inline std::function<void (const String&)> armStatus;
    inline bool hasInput (te::AudioTrack& t)
    {
        for (auto in : t.edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, t, 0)) return true;
        return false;
    }
    inline bool giveInputForArm (te::AudioTrack& t)
    {
        if (hasInput (t)) return true;
        const bool instrument = isInstrumentTrack (t);
        if (instrument) { if (routeMidiForArm) routeMidiForArm (t); }
        else
            for (auto in : t.edit.getAllInputDevices())
                if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice)
                {
                    [[maybe_unused]] auto res = in->setTarget (t.itemID, false, &t.edit.getUndoManager(), 0);
                    break;
                }
        if (hasInput (t)) return true;
        if (armStatus) armStatus (t.edit.getTransport().isRecording() ? "Stop recording first, then arm " + t.getName()
                                  : instrument ? String ("No MIDI input to record from: connect a keyboard") : String ("No audio input to record from: see Settings > Audio"));
        return false;
    }

    // (2026-12-26, arrange-12) a fader / knob held by the mouse tells the automation when it is taken and let go: without it Touch went on
    // writing for 2 s after the release (and stopped while a fader was held still)
    struct HeldParam
    {
        ~HeldParam() { end(); }
        void begin (te::AutomatableParameter* p) { end(); param = p; if (param != nullptr) param->parameterChangeGestureBegin(); }
        void end() { if (auto p = std::exchange (param, nullptr)) p->parameterChangeGestureEnd(); }
        te::AutomatableParameter::Ptr param;
    };

    // (2026-12-23, the rule from the trimmed-clip fault) a note counts only when it can be heard: a clip cut or trimmed on the left (or
    // right) keeps the hidden notes in its sequence; a looped clip plays its loop only
    inline bool noteHeard (te::MidiClip& c, const te::MidiNote& n)
    {
        if (n.isMute()) return false;                 // (2026-12-26, midi-45: a note muted in the piano roll)
        const double s = n.getStartBeat().inBeats(), e = n.getEndBeat().inBeats();
        if (c.isLooping())
        {
            const double ls = c.getLoopStartBeats().inBeats();
            return s >= ls - 1.0e-6 && s < ls + c.getLoopLengthBeats().inBeats() - 1.0e-6;
        }
        const double from = c.getStartBeat().inBeats() - c.getContentStartBeat().inBeats(), to = c.getEndBeat().inBeats() - c.getContentStartBeat().inBeats();
        return e > from + 1.0e-6 && s < to - 1.0e-6;
    }

    // (2026-12-26, main-15) the notes of a clip as they are heard, in the project's beats: every pass of a looped clip too
    struct HeardNote { double beat, length; int pitch, velocity; };
    inline std::vector<HeardNote> heardNotes (te::MidiClip& c)
    {
        std::vector<HeardNote> out;
        const double at = c.getContentStartBeat().inBeats(), from = c.getStartBeat().inBeats(), to = c.getEndBeat().inBeats();
        for (auto* n : c.getSequenceLooped().getNotes())
        {
            if (c.isLooping() ? n->isMute() : ! noteHeard (c, *n)) continue;
            const double b = at + n->getStartBeat().inBeats(), len = n->getLengthBeats().inBeats();
            if (c.isLooping() && (b + len <= from + 1.0e-6 || b >= to - 1.0e-6)) continue;
            out.push_back ({ b, len, n->getNoteNumber(), n->getVelocity() });
        }
        return out;
    }

    inline Colour colourOf (te::Track& t)
    {
        auto c = t.getColour();
        return c.isTransparent() ? Colour (0xff6b6f7a) : c;
    }

    // the colour a clip is drawn in: its own; none, the engine's default, or the engine's automatic one (the track's hue at full
    // strength, e.g. a pure #00ff00): the track's
    inline Colour clipColour (te::Clip& c)
    {
        const auto col = c.getColour();
        auto* t = c.getTrack();
        if (t == nullptr) return col;
        const auto tc = colourOf (*t);
        const bool automatic = col.getSaturation() > 0.99f && col.getBrightness() > 0.99f 
                                && (t->getColour().isTransparent() || std::abs (col.getHue() - tc.getHue()) < 0.02f);   // (a track with no colour: grey, not the engine's neon)
        return col.isTransparent() || col == Colours::black || col == c.getDefaultColour() || automatic ? tc : col;
    }

    // A folder's level: a bus (summing) folder has its own Volume & Pan, a plain folder its VCA (it scales the
    // tracks inside). Empty when it has neither.
    inline bool hasFolderLevel (te::FolderTrack& f)    { return f.getVolumePlugin() != nullptr || f.getVCAPlugin() != nullptr; }
    inline float folderLevelDb (te::FolderTrack& f)
    {
        if (auto v = f.getVolumePlugin()) return v->getVolumeDb();
        if (auto v = f.getVCAPlugin()) return v->getVolumeDb();
        return 0.0f;
    }
    inline void setFolderLevelDb (te::FolderTrack& f, float db)
    {
        if (auto v = f.getVolumePlugin()) v->setVolumeDb (db);
        else if (auto c = f.getVCAPlugin()) c->setVolumeDb (db);
    }
    inline te::AutomatableParameter* folderLevelParam (te::FolderTrack& f)
    {
        if (auto v = f.getVolumePlugin()) return v->volParam.get();
        if (auto v = f.getVCAPlugin()) return v->volParam.get();
        return nullptr;
    }
    inline float folderSliderPos (te::FolderTrack& f)
    {
        if (auto v = f.getVolumePlugin()) return v->getSliderPos();
        if (auto v = f.getVCAPlugin()) return v->getSliderPos();
        return te::decibelsToVolumeFaderPosition (0.0f);
    }
    inline void setFolderSliderPos (te::FolderTrack& f, float pos)
    {
        if (auto v = f.getVolumePlugin()) v->setSliderPos (pos);
        else if (auto c = f.getVCAPlugin()) c->setSliderPos (pos);
    }

    inline String roleOf (te::Track& t)  { return t.state.getProperty (IDs::maxRole).toString(); }
}

//==============================================================================
// The drum pattern model (step-style Step Rack). Each rack channel is a real
// audio track (with a Sampler) inside the "Drums" folder. Pattern placements are
// MIDI clips on those tracks that stay linked to the pattern.
class PatternModel
{
public:
    static constexpr int note = 60;

    PatternModel (te::Edit& e) : edit (e)
    {
        auto root = edit.state.getOrCreateChildWithName (IDs::MAXSTUDIO, nullptr);
        patterns = root.getOrCreateChildWithName (IDs::PATTERNS, nullptr);
        follow = std::make_unique<Follow> (*this);
    }

    ValueTree getPatternsTree() const       { return patterns; }

    Array<te::AudioTrack*> getChannelTracks() const
    {
        Array<te::AudioTrack*> out;
        for (auto t : te::getAudioTracks (edit))
            if (TrackHelpers::roleOf (*t) == "rackChannel")
                out.add (t);
        return out;
    }

    te::FolderTrack* getDrumFolder() const
    {
        for (auto t : te::getAllTracks (edit))
            if (auto f = dynamic_cast<te::FolderTrack*> (t))
                if (TrackHelpers::roleOf (*f) == "drumFolder")
                    return f;
        return nullptr;
    }

    int numPatterns() const                 { return patterns.getNumChildren(); }
    ValueTree getPattern (int i) const      { return patterns.getChild (i); }

    ValueTree getPatternById (const String& id) const
    {
        return patterns.getChildWithProperty (IDs::patternId, id);
    }

    ValueTree getSelected() const
    {
        auto id = patterns.getProperty (IDs::selectedPattern).toString();
        auto p = getPatternById (id);
        if (! p.isValid() && numPatterns() > 0) p = getPattern (0);
        return p;
    }

    void select (const String& id)          { patterns.setProperty (IDs::selectedPattern, id, nullptr); }

    ValueTree addPattern (const String& name, int lengthSteps = 32, UndoManager* um = nullptr)
    {
        ValueTree p (IDs::PATTERN);
        p.setProperty (IDs::patternId, Uuid().toString(), nullptr);
        p.setProperty (IDs::name, name, nullptr);
        p.setProperty (IDs::lengthSteps, lengthSteps, nullptr);
        p.setProperty (IDs::swing, 0.0, nullptr);
        if (const double k = beatScaleAt (te::TimePosition()); k != 1.0) p.setProperty ("maxBeatScale", k, nullptr);      // (2026-12-26, app3: made in 6/8 a 16th was a 32nd)
        patterns.appendChild (p, um);
        select (p[IDs::patternId].toString());
        return p;
    }

    ValueTree clonePattern (ValueTree src, UndoManager* um = nullptr)
    {
        auto c = src.createCopy();
        c.setProperty (IDs::patternId, Uuid().toString(), nullptr);
        c.setProperty (IDs::name, src[IDs::name].toString() + " copy", nullptr);
        patterns.appendChild (c, um);
        select (c[IDs::patternId].toString());
        return c;
    }

    // velocity 0..127 per step, stored as hex string per channel (2 chars per step)
    static int getStep (ValueTree pattern, te::EditItemID trackId, int step)
    {
        auto ch = pattern.getChildWithProperty (IDs::trackId, trackId.toString());
        if (! ch.isValid()) return 0;
        auto s = ch[IDs::steps].toString();
        if (step * 2 + 1 >= s.length()) return 0;
        return s.substring (step * 2, step * 2 + 2).getHexValue32();
    }

    void setStep (ValueTree pattern, te::EditItemID trackId, int step, int vel, UndoManager* um = nullptr)
    {
        setStepNoRegen (pattern, trackId, step, vel, um);
        regenerate (pattern);
    }

    void setPatternString (ValueTree pattern, te::EditItemID trackId, const String& xs, int vel = 100)
    {
        for (int i = 0; i < xs.length(); ++i)
            setStepNoRegen (pattern, trackId, i, xs[i] == 'x' ? vel : (xs[i] == 'o' ? vel * 2 / 3 : 0));
    }

    void setStepNoRegen (ValueTree pattern, te::EditItemID trackId, int step, int vel, UndoManager* um = nullptr)
    {
        auto ch = pattern.getChildWithProperty (IDs::trackId, trackId.toString());
        if (! ch.isValid())
        {
            ch = ValueTree (IDs::CHANNEL);
            ch.setProperty (IDs::trackId, trackId.toString(), nullptr);
            pattern.appendChild (ch, nullptr);       // (2026-12-26, code-1: past Undo - empty it means nothing, and fillClip leaves a clip without one alone)
        }
        int len = (int) pattern[IDs::lengthSteps];
        auto s = ch[IDs::steps].toString().paddedRight ('0', len * 2);
        s = s.replaceSection (step * 2, 2, String::toHexString (jlimit (0, 127, vel)).paddedLeft ('0', 2));
        ch.setProperty (IDs::steps, s, um);
    }

    // (2026-12-26, code-1) copies of channel tracks: the copy's channel gets the steps of the original in every pattern (old ID -> new ID)
    void copyChannels (const std::map<te::EditItemID, te::EditItemID>& ids, UndoManager* um)
    {
        for (auto p : patterns)
            for (int i = 0, n = p.getNumChildren(); i < n; ++i)
            {
                const auto ch = p.getChild (i);
                const auto it = ids.find (te::EditItemID::fromVar (ch[IDs::trackId]));
                if (it == ids.end() || p.getChildWithProperty (IDs::trackId, it->second.toString()).isValid()) continue;
                auto c = ch.createCopy();
                c.setProperty (IDs::trackId, it->second.toString(), nullptr);
                p.appendChild (c, um);
            }
    }

    // (2026-12-24) an edit in the Step Rack is an undo step; the clips are written again from the pattern when Undo / Redo
    // brings an older one back
    UndoManager* undoStep (const String& name) { auto& um = edit.getUndoManager(); um.beginNewTransaction (name); return &um; }

    // (2026-12-26, c2-1) a 16th in the engine's beats; of a pattern or a clip made before the signature got another note (TempoEdit::beatScaleID)
    static double stepBeats (const ValueTree& v = {})  { return 0.25 * (double) v.getProperty ("maxBeatScale", 1.0); }

    double patternLengthBeats (ValueTree pattern) const
    {
        return (int) pattern[IDs::lengthSteps] * stepBeats (pattern);
    }

    // (2026-12-26, app3) the engine's beats in a quarter note at a place (an eighth is its beat in 6/8)
    double beatScaleAt (te::TimePosition t) const { return jmax (1, edit.tempoSequence.getTimeSigAt (t).denominator.get()) / 4.0; }
    // the 16ths in a bar at a place, and a new pattern's length: two bars (app3-7)
    int stepsInBar (te::TimePosition t) const
    {
        auto& sig = edit.tempoSequence.getTimeSigAt (t);
        return jlimit (1, 64, sig.numerator.get() * 16 / jmax (1, sig.denominator.get()));
    }
    int newLength (te::TimePosition t) const { return stepsInBar (t) * 2; }

    // (2026-12-26, app3-2) notes of a pattern's clip are changed by hand: the clip is his now, no step writes it again. In the edit's own undo step,
    // called before the first note is changed. Redo finds the very notes that were changed there, also when the pattern was written into the
    // clip in between (their undo steps hold them)
    struct SameNotes : public UndoableAction
    {
        explicit SameNotes (const ValueTree& s) : seq (s) { for (auto n : s) nodes.push_back (n); }
        bool perform() override
        {
            bool same = seq.getNumChildren() == (int) nodes.size();
            for (int i = 0; same && i < seq.getNumChildren(); ++i) same = seq.getChild (i) == nodes[(size_t) i];
            if (same) return true;
            seq.removeAllChildren (nullptr);
            for (auto& n : nodes) { if (n.getParent().isValid()) n.getParent().removeChild (n, nullptr); seq.appendChild (n, nullptr); }
            return true;
        }
        bool undo() override { return true; }
        int getSizeInUnits() override { return 1 + (int) nodes.size(); }
        ValueTree seq; std::vector<ValueTree> nodes;
    };
    static bool detach (te::Clip& c)
    {
        if (! c.state.hasProperty (IDs::patternId)) return false;
        auto& um = c.edit.getUndoManager();
        c.state.removeProperty (IDs::patternId, &um);
        if (auto* mc = dynamic_cast<te::MidiClip*> (&c)) um.perform (new SameNotes (mc->getSequence().state));
        return true;
    }

    // (2026-12-26, app3-9) another length: the pattern's clips that were exactly as long as it go with it, up to the next clip on their track.
    // Returns how many could not grow the whole way
    int setLength (ValueTree pattern, int steps, UndoManager* um)
    {
        const int was = (int) pattern[IDs::lengthSteps];
        pattern.setProperty (IDs::lengthSteps, steps, um);
        int held = 0;
        auto& ts = edit.tempoSequence;
        for (auto t : getChannelTracks())
            for (auto c : t->getClips())
            {
                if (c->state[IDs::patternId] != pattern[IDs::patternId] || c->isLooping() || std::abs (c->getOffsetInBeats().inBeats()) > 1.0e-3) continue;
                const double step = stepBeats (c->state), start = c->getStartBeat().inBeats();
                if (std::abs (c->getLengthInBeats().inBeats() - was * step) > 1.0e-3) continue;
                auto end = ts.toTime (te::BeatPosition::fromBeats (start + steps * step));
                const auto now = c->getPosition();
                for (auto o : t->getClips())
                    if (const auto at = o->getPosition().getStart(); o != c && at > now.getStart() && at < end - te::TimeDuration::fromSeconds (1.0e-6))
                    { end = jmax (at, jmin (end, now.getEnd())); }
                if (steps > was && end < ts.toTime (te::BeatPosition::fromBeats (start + steps * step)) - te::TimeDuration::fromSeconds (1.0e-6)) ++held;
                if (end > now.getStart()) c->setEnd (end, true);
            }
        regenerate (pattern);
        return held;
    }

    // (2026-12-26, app3-8) a channel made now: an empty clip of each pattern wherever the other channels have one, so its steps are heard there too
    void joinPlaces (te::AudioTrack& fresh)
    {
        for (auto t : getChannelTracks())
        {
            if (t == &fresh) continue;
            for (auto c : t->getClips())
            {
                auto* from = dynamic_cast<te::MidiClip*> (c);
                if (from == nullptr || ! findPatternForClip (*c).isValid()) continue;
                const auto pos = c->getPosition();
                bool there = false;
                for (auto o : fresh.getClips())
                    there = there || (o->state[IDs::patternId] == c->state[IDs::patternId] && std::abs ((o->getPosition().getStart() - pos.getStart()).inSeconds()) < 1.0e-4);
                if (there) continue;
                if (auto mc = fresh.insertMIDIClip (c->getName(), pos.time, nullptr))
                {
                    mc->setPosition (pos);
                    if (from->isLooping()) mc->setLoopRangeBeats ({ from->getLoopStartBeats(), from->getLoopLengthBeats() });
                    mc->state.setProperty (IDs::patternId, c->state[IDs::patternId], nullptr);
                    if (c->state.hasProperty ("maxBeatScale")) mc->state.setProperty ("maxBeatScale", c->state["maxBeatScale"], nullptr);
                    mc->setMuted (c->isMuted());
                    mc->setColour (TrackHelpers::colourOf (fresh));
                    fillClip (*mc, findPatternForClip (*c));
                }
            }
        }
    }

    // (2026-12-26, app3-27) a pattern taken away: its clips stay and keep their notes, as ordinary MIDI clips. Returns how many
    int deletePattern (ValueTree pattern, UndoManager* um)
    {
        int kept = 0;
        for (auto t : te::getAudioTracks (edit))
            for (auto c : t->getClips())
                if (c->state[IDs::patternId] == pattern[IDs::patternId]) { detach (*c); ++kept; }
        patterns.removeChild (pattern, um);
        return kept;
    }

    // Write the pattern into a MIDI clip's sequence
    void fillClip (te::MidiClip& mc, ValueTree pattern)
    {
        auto trackId = mc.getTrack()->itemID;
        // (2026-12-26, code-1) a track the pattern knows nothing of: its notes stay (they were cleared, past Undo)
        if (! pattern.getChildWithProperty (IDs::trackId, trackId.toString()).isValid()) return;
        auto& seq = mc.getSequence();
        seq.clear (nullptr);
        int len = (int) pattern[IDs::lengthSteps];
        double swing = (double) pattern[IDs::swing];
        const double step = stepBeats (mc.state);

        for (int i = 0; i < len; ++i)
        {
            int v = getStep (pattern, trackId, i);
            if (v <= 0) continue;
            double start = i * step + ((i % 2 == 1) ? swing * step * 0.5 : 0.0);
            auto* made = seq.addNote (note, te::BeatPosition::fromBeats (start), te::BeatDuration::fromBeats (step * 0.9),
                                      v, 0, nullptr);
            if (made != nullptr && mc.state.hasProperty ("maxBeatScale")) made->state.setProperty ("maxBeatScale", mc.state["maxBeatScale"], nullptr);
        }
    }

    // (2026-12-26, c2-1) notes written here are not in the undo history: written between a time signature change and its Undo they stay in the
    // other beats. Those clips are written again
    void mendScale()
    {
        for (auto t : getChannelTracks())
            for (auto c : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && mc->state.hasProperty (IDs::patternId) && mc->getSequence().getNumNotes() > 0)
                    if (std::abs (stepBeats (mc->getSequence().getNote (0)->state) - stepBeats (mc->state)) > 1.0e-9)
                        if (auto p = findPatternForClip (*mc); p.isValid()) fillClip (*mc, p);
    }

    // Update every clip that is linked to this pattern
    void regenerate (ValueTree pattern)
    {
        auto id = pattern[IDs::patternId].toString();
        for (auto t : getChannelTracks())
            for (auto c : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                    if (mc->state[IDs::patternId].toString() == id)
                        fillClip (*mc, pattern);
    }

    // Place the pattern on every channel track at the given time. (2026-12-26, app3-16) a channel that has this pattern there already keeps
    // the one it has; over: how many new ones lie over another clip
    struct Placed { int made = 0, there = 0, over = 0; };
    Placed placePattern (ValueTree pattern, te::TimePosition start)
    {
        Placed out;
        auto& ts = edit.tempoSequence;
        auto startBeat = ts.toBeats (start);
        // (app3: in a part with another note under the line its 16ths are the 16ths there)
        const double scale = (double) pattern.getProperty ("maxBeatScale", 1.0) * beatScaleAt (start + te::TimeDuration::fromSeconds (1.0e-6)) / beatScaleAt (te::TimePosition());
        auto endBeat = startBeat + te::BeatDuration::fromBeats ((int) pattern[IDs::lengthSteps] * 0.25 * scale);
        te::TimeRange range (start, ts.toTime (endBeat));

        for (auto t : getChannelTracks())
        {
            bool there = false, over = false;
            for (auto c : t->getClips())
            {
                const auto p = c->getPosition().time;
                if (c->state[IDs::patternId] == pattern[IDs::patternId] && std::abs ((p.getStart() - start).inSeconds()) < 1.0e-4) there = true;
                over = over || (p.getStart() < range.getEnd() - te::TimeDuration::fromSeconds (1.0e-4) && p.getEnd() > start + te::TimeDuration::fromSeconds (1.0e-4));
            }
            if (there) { ++out.there; continue; }
            if (auto mc = t->insertMIDIClip (pattern[IDs::name].toString(), range, nullptr))
            {
                mc->state.setProperty (IDs::patternId, pattern[IDs::patternId], nullptr);
                if (scale != 1.0) mc->state.setProperty ("maxBeatScale", scale, nullptr);
                mc->setColour (TrackHelpers::colourOf (*t));
                fillClip (*mc, pattern);
                ++out.made;
                if (over) ++out.over;
            }
        }
        return out;
    }

    ValueTree findPatternForClip (te::Clip& c) const
    {
        return getPatternById (c.state[IDs::patternId].toString());
    }

    te::Edit& edit;

private:
    ValueTree patterns;
    struct Follow : public ValueTree::Listener, private AsyncUpdater
    {
        Follow (PatternModel& m) : model (m), tree (m.patterns) { tree.addListener (this); }
        ~Follow() override { cancelPendingUpdate(); tree.removeListener (this); }
        void changed() { if (model.edit.getUndoManager().isPerformingUndoRedo()) triggerAsyncUpdate(); }
        void valueTreePropertyChanged (ValueTree&, const Identifier& p) override { if (p == IDs::steps || p == IDs::lengthSteps || p == IDs::swing) changed(); }
        void valueTreeChildAdded (ValueTree&, ValueTree&) override { changed(); }
        void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { changed(); }
        void handleAsyncUpdate() override { for (auto p : tree) model.regenerate (p); }
        PatternModel& model; ValueTree tree;
    };
    std::unique_ptr<Follow> follow;
};

//==============================================================================
// Factory content (built-in drum kit written to the user's Samples folder)
namespace Factory
{
    inline File writeSample (const String& resourceName, const String& fileName)
    {
        auto dir = Settings::samplesDir().getChildFile ("Max Drums");
        dir.createDirectory();
        auto f = dir.getChildFile (fileName);
        if (! f.existsAsFile())
        {
            int size = 0;
            if (auto data = MaxStudioData::getNamedResource (resourceName.toRawUTF8(), size))
                f.replaceWithData (data, (size_t) size);
        }
        return f;
    }

    struct Kit { String name, res, file; int colour; String defaultSteps; };

    inline std::vector<Kit> defaultKit()
    {
        return {
            { "Kick",       "Kick_wav",      "Kick.wav",      0, "x.........x.x...x.........x....." },
            { "Clap",       "Clap_wav",      "Clap.wav",      4, "....x.......x.......x.......x..." },
            { "Hat Closed", "HatClosed_wav", "HatClosed.wav", 6, "x.x.xxx.x.x.x.xxx.x.x.xxx.x.x.xx" },
            { "Hat Open",   "HatOpen_wav",   "HatOpen.wav",   5, "......x.......x.......x.......x." },
            { "Snare",      "Snare_wav",     "Snare.wav",     1, "..............................xx" },
            { "Perc",       "Rim_wav",       "Rim.wav",       2, "..x.....x..x..x...x.....x..x..x." },
        };
    }
}
