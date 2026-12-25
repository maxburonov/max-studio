#pragma once
#include "maxdsp/SoundFeatures.h"
// included from Panels.h (before MediaBrowser.h)
#include "ChordAI.h"

//==============================================================================
// What the unified Browser searches and does, apart from drawing:
//   Index        : every audio / MIDI file under your sound places (shortcuts, Max Studio Samples, Renders, this project),
//                  made in the background, with words taken from the name AND the folders ("Kicks/808 Sub C.wav" is a
//                  kick, an 808, a sub, in C), BPM and key read from the name.
//   score()      : relevance of an entry for the typed words (name > folders, whole word > part, synonyms: lofi = lo-fi).
//   Similar      : "Find similar": a few numbers of the sound (length, loudness, brightness, noisiness, attack) and the
//                  nearest sounds of the same kind.
//   midiChords() : the chords of a MIDI file, by name ("D minor - Gm7, Em7, Bm, DM7").
//   SamplerTracks: a Drum Kit track (one sound per key from C1) or a chromatic Sampler track from files.
namespace BrowserIndex
{
    inline bool isAudio (const File& f) { return f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg;m4a;caf"); }
    inline bool isMidi (const File& f)  { return f.hasFileExtension ("mid;midi"); }

    // words of a name: "DECAP_kick_brash_full-metal 140bpm" -> decap kick brash full metal 140bpm
    inline StringArray wordsOf (const String& s)
    {
        String t;
        t.preallocateBytes ((size_t) s.getNumBytesAsUTF8() + 1);
        for (auto c : s.toLowerCase())
            t += String::charToString (CharacterFunctions::isLetterOrDigit (c) || c == '#' ? c : (juce_wchar) ' ');
        auto w = StringArray::fromTokens (t, " ", {});
        w.removeEmptyStrings();
        return w;
    }

    // a few spellings that mean the same
    inline String canonical (String w)
    {
        static const std::map<String, String> syn {
            { "lofi", "lofi" }, { "lo", "lofi" }, { "hihat", "hat" }, { "hh", "hat" }, { "hats", "hat" }, { "hat", "hat" },
            { "kicks", "kick" }, { "bd", "kick" }, { "snares", "snare" }, { "sd", "snare" }, { "claps", "clap" },
            { "percussion", "perc" }, { "percs", "perc" }, { "vox", "vocal" }, { "vocals", "vocal" }, { "voice", "vocal" },
            { "keys", "keys" }, { "pianos", "piano" }, { "ep", "rhodes" }, { "synths", "synth" }, { "pads", "pad" },
            { "basses", "bass" }, { "808s", "808" }, { "fx", "fx" }, { "sfx", "fx" }, { "riser", "rise" }, { "risers", "rise" },
            { "loops", "loop" }, { "oneshot", "shot" }, { "oneshots", "shot" }, { "shots", "shot" }, { "guitars", "guitar" } };
        if (auto it = syn.find (w); it != syn.end()) return it->second;
        return w;
    }

    struct Entry
    {
        File file;
        String name, hay;            // lower-case name; every word (name + folders), space separated, canonical
        int64 size = 0;
        bool midi = false;
    };

    // "lo-fi" typed as two words still finds "lofi"
    inline StringArray queryWords (const String& q)
    {
        auto w = wordsOf (q.replace ("lo-fi", "lofi").replace ("lo fi", "lofi").replace ("hi-hat", "hihat").replace ("hi hat", "hihat")
                           .replace ("one-shot", "oneshot").replace ("one shot", "oneshot"));
        StringArray out;
        for (auto& x : w) out.add (canonical (x));
        return out;
    }

    // relevance (0 = no match): every word must be found somewhere
    inline int score (const Entry& e, const StringArray& words)
    {
        if (words.isEmpty()) return 1;
        int s = 0;
        const auto nameWords = " " + e.hay.upToFirstOccurrenceOf ("|", false, false) + " ";
        const auto folderWords = " " + e.hay.fromFirstOccurrenceOf ("|", false, false) + " ";
        for (auto& w : words)
        {
            if (nameWords.contains (" " + w + " ")) s += 30;
            else if (nameWords.contains (" " + w)) s += 18;
            else if (e.name.contains (w)) s += 10;
            else if (folderWords.contains (" " + w + " ")) s += 8;
            else if (folderWords.contains (w)) s += 4;
            else return 0;
        }
        if (e.name.startsWith (words[0])) s += 6;
        s -= jmin (10, e.name.length() / 12);          // shorter names first among equals
        return jmax (1, s);
    }

    //==========================================================================
    class Index : private Thread
    {
    public:
        static Index& get() { static Index i; return i; }

        // (message thread) the folders to index; started again when they change
        void setRoots (const Array<File>& dirs)
        {
            {
                const ScopedLock sl (lock);
                if (dirs == roots && (built || isThreadRunning())) return;
                roots = dirs;
                wanted = true;
            }
            if (! isThreadRunning()) startThread (Priority::low);
            else notify();
        }
        void rebuild() { { const ScopedLock sl (lock); wanted = true; } if (! isThreadRunning()) startThread (Priority::low); else notify(); }

        std::vector<Entry> snapshot() { const ScopedLock sl (lock); return entries; }
        bool ready() const { return built; }
        std::atomic<int> generation { 0 };
        std::atomic<uint32> builtAt { 0 };    // Time::getMillisecondCounter() when it was last finished
        std::function<void()> onChanged;      // (message thread)

        static Entry makeEntry (const File& f, const File& root)
        {
            Entry e;
            e.file = f; e.name = f.getFileNameWithoutExtension().toLowerCase(); e.midi = isMidi (f);
            StringArray nw, fw;
            for (auto& w : wordsOf (f.getFileNameWithoutExtension())) nw.add (canonical (w));
            for (auto& w : wordsOf (f.getParentDirectory().getRelativePathFrom (root.getParentDirectory()))) fw.add (canonical (w));
            if (e.midi) fw.add ("midi");
            e.hay = nw.joinIntoString (" ") + "|" + fw.joinIntoString (" ");
            return e;
        }

    private:
        CriticalSection lock;
        Array<File> roots;
        std::vector<Entry> entries;
        std::atomic<bool> built { false };
        bool wanted = false;

        Index() : Thread ("Max Studio browser index") {}
        ~Index() override { stopThread (3000); }

        void run() override
        {
            while (! threadShouldExit())
            {
                Array<File> dirs;
                {
                    const ScopedLock sl (lock);
                    if (! wanted) { dirs.clear(); }
                    else { dirs = roots; wanted = false; }
                }
                if (dirs.isEmpty()) { wait (-1); continue; }
                std::vector<Entry> found;
                std::set<String> seen;
                for (auto& root : dirs)
                {
                    if (! root.isDirectory()) continue;
                    int visited = 0;
                    for (const auto& it : RangedDirectoryIterator (root, true, "*", File::findFiles))
                    {
                        if (threadShouldExit()) return;
                        if (++visited > 200000 || found.size() > 150000) break;
                        auto f = it.getFile();
                        if (f.getFileName().startsWithChar ('.') || ! (isAudio (f) || isMidi (f))) continue;
                        if (f.getFullPathName().contains ("/Peaks/") || f.getFullPathName().contains ("/Backups/")) continue;
                        if (! seen.insert (f.getFullPathName()).second) continue;
                        found.push_back (makeEntry (f, root));
                    }
                }
                {
                    const ScopedLock sl (lock);
                    entries = std::move (found);
                }
                built = true; builtAt = Time::getMillisecondCounter();
                ++generation;
                MessageManager::callAsync ([] { if (auto& f = Index::get().onChanged) f(); });
            }
        }
    };

    //==========================================================================
    // "Find similar" (309): the character of a sound - timbre in 24 bands, noisiness, level in time, length, loudness,
    // attack (maxdsp/SoundFeatures.h, Catch2: on a set of 9 close kinds of drum / bass / pad sounds the 4 nearest are
    // all the same kind; the 5 numbers used before got 91 %). First 4 s, mono.
    using Features = maxdsp::SoundFeatures;

    inline Features featuresOf (const File& f, AudioFormatManager& fm)
    {
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr || rd->sampleRate <= 0 || rd->lengthInSamples <= 0) return {};
        const int n = (int) jmin ((int64) (rd->sampleRate * 4.0), rd->lengthInSamples);
        AudioBuffer<float> b ((int) jmax (1u, rd->numChannels), n);
        rd->read (&b, 0, n, 0, true, true);
        std::vector<float> m ((size_t) n);
        for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < b.getNumChannels(); ++c) v += b.getSample (c, i); m[(size_t) i] = v / (float) b.getNumChannels(); }
        return maxdsp::soundFeatures (m.data(), n, rd->sampleRate, (double) rd->lengthInSamples / rd->sampleRate);
    }

    inline float distance (const Features& a, const Features& b) { return maxdsp::soundDistance (a, b); }

    // the features of every file looked at, kept on disk (Max Studio/similar.cache): the library is listened to once
    struct FeatureCache
    {
        static FeatureCache& get() { static auto* c = new FeatureCache(); return *c; }      // never destroyed (threads)

        bool find (const File& f, Features& out)
        {
            const ScopedLock sl (lock);
            load();
            auto it = map.find (f.getFullPathName());
            if (it == map.end() || it->second.first != stamp (f)) return false;
            out = it->second.second; return true;
        }
        void put (const File& f, const Features& ft)
        {
            const ScopedLock sl (lock);
            load();
            map[f.getFullPathName()] = { stamp (f), ft };
            if (++unsaved >= 200) saveLocked();
        }
        void save() { const ScopedLock sl (lock); saveLocked(); }

    private:
        CriticalSection lock;
        std::map<String, std::pair<int64, Features>> map;
        bool loaded = false; int unsaved = 0;

        static int64 stamp (const File& f) { return f.getSize() * 1000003 + f.getLastModificationTime().toMilliseconds(); }
        static File file() { auto d = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio"); d.createDirectory(); return d.getChildFile ("similar.cache"); }
        static constexpr int fields = 4 + Features::numBands + Features::numSlots;

        void load()
        {
            if (loaded) return;
            loaded = true;
            for (auto& line : StringArray::fromLines (file().loadFileAsString()))
            {
                auto p = StringArray::fromTokens (line, "\t", {});
                if (p.size() != 2 + fields) continue;
                Features ft; int k = 2;
                ft.seconds = p[k++].getFloatValue(); ft.rmsDb = p[k++].getFloatValue(); ft.attack = p[k++].getFloatValue(); ft.flatness = p[k++].getFloatValue();
                for (auto& v : ft.timbre) v = p[k++].getFloatValue();
                for (auto& v : ft.shape) v = p[k++].getFloatValue();
                ft.ok = true;
                map[p[0]] = { p[1].getLargeIntValue(), ft };
            }
        }
        void saveLocked()
        {
            unsaved = 0;
            String out;
            for (auto& [path, e] : map)
            {
                auto& ft = e.second;
                if (! ft.ok) continue;
                out << path << "\t" << String (e.first) << "\t" << ft.seconds << "\t" << ft.rmsDb << "\t" << ft.attack << "\t" << ft.flatness;
                for (auto v : ft.timbre) out << "\t" << String (v, 2);
                for (auto v : ft.shape) out << "\t" << String (v, 2);
                out << "\n";
            }
            file().replaceWithText (out);
        }
    };

    //==========================================================================
    // the chord that a set of notes played together makes (at least 3 pitch classes; empty = none)
    inline String nameChord (const std::array<int, 12>& pc, int lowest)
    {
        int count = 0; for (auto v : pc) if (v > 0) ++count;
        if (count < 3) return {};
        int bestRoot = -1, bestQ = -1; float best = -100;
        for (int root = 0; root < 12; ++root)
            for (int q = 0; q < (int) ChordAI::qualities().size(); ++q)
            {
                std::array<bool, 12> want {};
                for (auto iv : ChordAI::qualities()[(size_t) q].iv) want[(size_t) ((root + iv) % 12)] = true;
                float s = ChordAI::qualities()[(size_t) q].prior;
                for (int p = 0; p < 12; ++p) s += (pc[(size_t) p] > 0) == want[(size_t) p] ? (want[(size_t) p] ? 1.0f : 0.0f) : (want[(size_t) p] ? -1.0f : -0.6f);
                if (lowest % 12 == root) s += 0.3f;
                if (s > best) { best = s; bestRoot = root; bestQ = q; }
            }
        return String (ChordAI::chordName (bestRoot, bestQ));
    }

    // notes (beat, note number) -> the chords in order with the beat each starts on (repeats joined);
    // notes that start within an eighth of a beat of each other are one chord
    inline std::vector<std::pair<double, String>> chordsOfNotes (std::vector<std::pair<double, int>> ns)
    {
        std::vector<std::pair<double, String>> out;
        std::sort (ns.begin(), ns.end());
        size_t i = 0;
        while (i < ns.size())
        {
            const double t0 = ns[i].first;
            std::array<int, 12> pc {}; int lowest = 128;
            while (i < ns.size() && ns[i].first - t0 < 0.125) { ++pc[(size_t) (ns[i].second % 12)]; lowest = jmin (lowest, ns[i].second); ++i; }
            auto nm = nameChord (pc, lowest);
            if (nm.isNotEmpty() && (out.empty() || out.back().second != nm)) out.push_back ({ t0, nm });
        }
        return out;
    }

    // the chords of a MIDI file, in order (repeats joined): "Gm7, Em7, Bm, DM7"
    inline String midiChords (const File& f, int maxChords = 8)
    {
        FileInputStream in (f);
        MidiFile mf;
        if (! in.openedOk() || ! mf.readFrom (in)) return {};
        const double tpq = jmax (1, (int) mf.getTimeFormat());
        std::vector<std::pair<double, int>> ns;
        for (int tr = 0; tr < mf.getNumTracks(); ++tr)
            for (auto* ev : *mf.getTrack (tr))
                if (ev->message.isNoteOn()) ns.push_back ({ ev->message.getTimeStamp() / tpq, ev->message.getNoteNumber() });
        StringArray names;
        for (auto& c : chordsOfNotes (ns)) { if (names.size() >= maxChords) break; names.add (c.second); }
        return names.joinIntoString (", ");
    }
}

//==============================================================================
// Tracks made from sounds: a Drum Kit (one sound per key from C1 = 36) or a Sampler that plays one sound across the
// keyboard (its root from a note in the name, "Pad C3", else C3)
namespace SamplerTracks
{
    inline int rootFromName (const String& name)
    {
        static const char* nm[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        auto w = BrowserIndex::wordsOf (name);
        for (int i = w.size(); --i >= 0;)
        {
            auto s = w[i].toUpperCase();
            for (int pc = 11; pc >= 0; --pc)
                if (s.startsWith (nm[pc]) && s.length() <= (int) strlen (nm[pc]) + 2)
                {
                    auto oct = s.substring ((int) strlen (nm[pc]));
                    if (oct.containsOnly ("0123456789-") && oct.isNotEmpty()) return jlimit (0, 127, (oct.getIntValue() + 2) * 12 + pc);   // C3 = 60
                }
        }
        return 60;
    }

    inline te::AudioTrack* newTrack (te::Edit& edit, const String& name, te::Track* after)
    {
        auto nt = after != nullptr ? edit.insertNewAudioTrack (te::TrackInsertPoint (*after, false), nullptr)
                                   : edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (nt == nullptr) return nullptr;
        nt->setName (name);
        nt->state.setProperty ("maxKind", "instrument", nullptr);
        nt->setColour (TrackPalette::forNewInstrument (name, te::getAudioTracks (edit).size() - 1));
        return nt.get();
    }

    // Drum Kit: every file on its own key, C1 (36) upwards
    inline te::AudioTrack* makeKit (te::Edit& edit, const Array<File>& files, te::Track* after = nullptr)
    {
        if (files.isEmpty()) return nullptr;
        auto* t = newTrack (edit, "Drum Kit", after);
        if (t == nullptr) return nullptr;
        if (auto s = dynamic_cast<te::SamplerPlugin*> (edit.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get()))
        {
            t->pluginList.insertPlugin (*s, 0, nullptr);
            int key = 36;
            for (auto& f : files)
            {
                if (key > 127) break;
                s->addSound (f.getFullPathName(), f.getFileNameWithoutExtension(), 0.0, 0.0, 0.0f);
                const int i = s->getNumSounds() - 1;
                s->setSoundParams (i, key, key, key);
                s->setSoundOpenEnded (i, true);
                ++key;
            }
        }
        TrackHelpers::addDefaultEq (edit, t);
        return t;
    }

    // a Max Sampler track playing one sound across the keyboard (its root note from the name)
    inline te::AudioTrack* makeChromatic (te::Edit& edit, const File& file, te::Track* after = nullptr)
    {
        auto* t = newTrack (edit, file.getFileNameWithoutExtension(), after);
        if (t == nullptr) return nullptr;
        if (auto p = edit.getPluginCache().createNewPlugin (MaxSamplerPlugin::xmlTypeName, {}))
        {
            t->pluginList.insertPlugin (p, 0, nullptr);
            if (auto* ms = dynamic_cast<MaxSamplerPlugin*> (p.get())) ms->setSoundFile (0, file);
        }
        TrackHelpers::addDefaultEq (edit, t);
        return t;
    }
}
