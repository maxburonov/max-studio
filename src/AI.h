#pragma once
#include <mutex>
// included from Main.cpp (after Warp.h, AudioToMidi.h, TrackIcons.h)

//==============================================================================
// Max Studio AI, part 1: what is on a track?
// Listens to the audio (no model download, runs on the computer in a moment) and says
// what it is: kick, snare, hats, drum loop, 808, bass, vocals, keys, synth, pad, guitar, FX.
// The file name is used first when it clearly says it ("Lead Vox.wav"), the sound decides otherwise.
// Then the track gets a fitting name, icon and colour.
namespace AI
{
    struct Result
    {
        String kind;          // icon key: kick, snare, hihat, drums, bass808, bass, vocal, keys, synth, pad, guitar, fx, perc, audio
        String name;          // track name to use: "Kick", "Vocals"...
        String why;           // short reason, for the status line
        float confidence = 0; // 0..1
    };

    struct Features
    {
        double activeSec = 0, totalSec = 0;
        float low = 0, lowMid = 0, high = 0;   // share of the energy below 150 Hz, 150-800 Hz, above 5 kHz
        float onsetRate = 0;                   // hits per second of sound
        float voiced = 0;                      // share of the sounding frames with a clear pitch
        float medianMidi = 0, rangeSemis = 0;  // pitch of the voiced frames
        float glide = 0;                       // share of pitch steps that are not whole semitones (voice, slides)
        float dynamics = 0;                    // spread of the loudness in dB (pads are even, voices move)
        float zcr = 0;                         // zero crossings per sample (noise / cymbals are high)
    };

    inline String nameFor (const String& kind)
    {
        static const std::map<String, String> names {
            { "kick", "Kick" }, { "snare", "Snare" }, { "clap", "Clap" }, { "hihat", "Hats" }, { "drums", "Drums" },
            { "perc", "Percussion" }, { "bass808", "808" }, { "bass", "Bass" }, { "vocal", "Vocals" }, { "choir", "Backing Vocals" },
            { "keys", "Keys" }, { "synth", "Synth" }, { "pad", "Pad" }, { "guitar", "Guitar" }, { "eguitar", "Electric Guitar" },
            { "strings", "Strings" }, { "brass", "Brass" }, { "fx", "FX" }, { "riser", "Riser" }, { "audio", "Audio" } };
        auto it = names.find (kind);
        return it != names.end() ? it->second : String ("Audio");
    }

    // a colour family per kind (drums warm, bass deep blue, vocals pink, keys green, pads violet...)
    inline Colour colourFor (const String& kind)
    {
        // by category from the curated palette (Settings > Appearance > Track colours), never a random hue
        return TrackPalette::forCategory (TrackPalette::categoryOf (kind));
    }

    // 1) the file name, when it clearly says what it is
    inline String kindFromName (const String& fileName)
    {
        auto n = " " + fileName.toLowerCase().replaceCharacters ("_-.()[]", "       ") + " ";
        auto has = [&] (std::initializer_list<const char*> words)
        {
            for (auto w : words)
                if (n.contains (" " + String (w) + " ") || (String (w).length() > 3 && n.contains (w))) return true;
            return false;
        };
        if (has ({ "kick", "kck", "bd", "bassdrum" })) return "kick";
        if (has ({ "snare", "snr", "sd", "rim" })) return "snare";
        if (has ({ "clap", "clp" })) return "clap";
        if (has ({ "hihat", "hi hat", "hat", "hats", "hh", "cymbal", "ride", "crash", "open hat", "oh" })) return "hihat";
        if (has ({ "perc", "shaker", "conga", "bongo", "tamb", "tambourine" })) return "perc";
        if (has ({ "drum", "drums", "beat", "break", "loop drum", "top" })) return "drums";
        if (has ({ "808", "sub" })) return "bass808";
        if (has ({ "bass", "bs" })) return "bass";
        if (has ({ "backing", "bvs", "bv", "choir", "harmony", "harm" })) return "choir";
        if (has ({ "vox", "vocal", "vocals", "voc", "vocal", "lead vox", "adlib", "ad lib", "voice", "acapella", "acappella" }) || StringArray::fromTokens (n, " _-.()[]0123456789", "").contains ("hook") || StringArray::fromTokens (n, " _-.()[]0123456789", "").contains ("verse")) return "vocal";      // ("Reverse Piano" is no verse)
        if (has ({ "gtr", "guitar", "gt", "acoustic" })) return "guitar";
        if (has ({ "piano", "keys", "rhodes", "wurli", "epiano", "ep", "organ" })) return "keys";
        if (has ({ "pad", "atmos", "ambient" })) return "pad";
        if (has ({ "string", "strings", "violin", "cello", "orch" })) return "strings";
        if (has ({ "brass", "horn", "trumpet", "sax" })) return "brass";
        if (has ({ "riser", "sweep", "uplifter", "downlifter", "impact", "fx", "sfx", "noise" })) return "fx";
        if (has ({ "synth", "lead", "pluck", "arp", "saw" })) return "synth";
        return {};
    }

    // 2) listen: band energies, hits, pitch
    inline bool listen (te::Engine& engine, const File& f, Features& out)
    {
        std::vector<float> a; double rate = 0;
        if (! Warp::readMono (engine, f, a, rate, 40.0) || a.size() < 2048) return false;
        // work at ~22 kHz
        if (rate > 30000)
        {
            std::vector<float> d (a.size() / 2);
            for (size_t i = 0; i < d.size(); ++i) d[i] = 0.5f * (a[2 * i] + a[2 * i + 1]);
            a.swap (d); rate *= 0.5;
        }
        out.totalSec = (double) a.size() / rate;

        // band energies with one-pole filters
        auto coef = [rate] (double hz) { return (float) std::exp (-2.0 * MathConstants<double>::pi * hz / rate); };
        auto c150 = coef (150), c800 = coef (800), c5k = coef (5000);
        float lp150 = 0, lp800 = 0, hp = 0, prev = 0;
        double eLow = 0, eLowMid = 0, eHigh = 0, eAll = 0;
        long zc = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            auto x = a[i];
            lp150 = c150 * lp150 + (1 - c150) * x;
            lp800 = c800 * lp800 + (1 - c800) * x;
            hp = c5k * (hp + x - prev);
            if ((x >= 0) != (prev >= 0)) ++zc;
            prev = x;
            eLow += lp150 * lp150; eLowMid += (lp800 - lp150) * (lp800 - lp150); eHigh += hp * hp; eAll += (double) x * x;
        }
        if (eAll < 1.0e-6) return false;
        out.low = (float) (eLow / eAll); out.lowMid = (float) (eLowMid / eAll); out.high = (float) (eHigh / eAll);
        out.zcr = (float) zc / (float) a.size();

        // frames: loudness, pitch
        const int N = 1024, hop = 1024;
        std::vector<float> db;
        float peakDb = -100.0f;
        for (size_t s = 0; s + N <= a.size(); s += hop)
        {
            double e = 0; for (int i = 0; i < N; ++i) e += a[s + (size_t) i] * a[s + (size_t) i];
            auto d = (float) (10.0 * std::log10 (1.0e-12 + e / N));
            db.push_back (d); peakDb = jmax (peakDb, d);
        }
        std::vector<int> pitches;
        std::vector<float> activeDb;
        int active = 0, voicedN = 0, onsets = 0;
        float lastMin = 0;
        for (size_t k = 0; k < db.size(); ++k)
        {
            bool on = db[k] > peakDb - 30.0f;
            if (! on) { lastMin = jmin (lastMin, db[k]); continue; }
            ++active; activeDb.push_back (db[k]);
            // a hit: the level jumps 6 dB over the recent floor
            float floorDb = db[k];
            for (int b = 1; b <= 3 && (int) k - b >= 0; ++b) floorDb = jmin (floorDb, db[k - (size_t) b]);
            if (db[k] - floorDb > 6.0f) ++onsets;
            if ((k % 2) == 0 && (k + 2) * (size_t) hop <= a.size())
            {
                float conf = 0;
                auto hz = AudioToMidi::yin (a.data() + k * (size_t) hop, 2 * N, rate, conf);
                if (hz > 30 && conf > 0.82f) { ++voicedN; pitches.push_back ((int) std::lround ((69.0 + 12.0 * std::log2 (hz / 440.0)) * 4.0)); }  // quarter-tones
            }
        }
        auto frameSec = (double) hop / rate;
        out.activeSec = active * frameSec;
        out.onsetRate = out.activeSec > 0.05 ? (float) (onsets / out.activeSec) : 0.0f;
        out.voiced = active > 1 ? (float) voicedN / (float) ((active + 1) / 2) : 0.0f;
        if (! activeDb.empty())
        {
            std::sort (activeDb.begin(), activeDb.end());
            out.dynamics = activeDb[(size_t) (activeDb.size() * 0.9)] - activeDb[(size_t) (activeDb.size() * 0.1)];
        }
        if (pitches.size() >= 4)
        {
            auto sorted = pitches; std::sort (sorted.begin(), sorted.end());
            out.medianMidi = sorted[sorted.size() / 2] / 4.0f;
            out.rangeSemis = (sorted[(size_t) (sorted.size() * 0.9)] - sorted[(size_t) (sorted.size() * 0.1)]) / 4.0f;
            int steps = 0, glides = 0;
            for (size_t i = 1; i < pitches.size(); ++i)
            {
                auto d = std::abs (pitches[i] - pitches[i - 1]);
                if (d == 0 || d > 16) continue;          // same note / a jump to another phrase
                ++steps;
                if (d % 4 != 0) ++glides;                // not a whole semitone: sliding / vibrato
            }
            out.glide = steps > 0 ? (float) glides / (float) steps : 0.0f;
        }
        return true;
    }

    // 3) decide
    inline Result decide (const Features& x)
    {
        Result r;
        auto set = [&] (const char* kind, float conf, const String& why) { r.kind = kind; r.confidence = conf; r.why = why; };
        bool oneShot = x.activeSec < 1.6;
        if (oneShot)
        {
            // an 808 rings on with a steady pitch; a kick is short and falls away fast
            if (x.voiced > 0.6f && x.medianMidi > 0 && x.medianMidi < 50 && x.activeSec > 0.7 && x.dynamics < 18.0f) set ("bass808", 0.75f, "a long low tone");
            else if (x.low > 0.5f)            set ("kick", 0.85f, "a short low hit");
            else if (x.high > 0.35f || x.zcr > 0.25f) set ("hihat", 0.8f, "a short bright noise");
            else if (x.zcr > 0.12f)           set ("snare", 0.65f, "a short mid hit with noise");
            else                              set ("perc", 0.5f, "a short hit");
            return r;
        }
        // a finished song / full mix (bass + pitched parts + hits, long): it is not one instrument, so no guess
        // (a single stem lacks one of these: drums have no pitch, bass no highs, a voice no lows)
        // (when unsure this leaves the track alone, which is the safe side)
        if (x.activeSec > 25.0 && x.low > 0.12f && x.lowMid > 0.08f && x.voiced > 0.12f && (x.high > 0.001f || x.onsetRate > 1.0f))
        {
            set ("audio", 0.1f, "a full mix (several instruments)");
            return r;
        }
        // loops and parts
        if ((x.onsetRate > 2.5f && x.voiced < 0.35f) || (x.onsetRate > 4.0f && x.voiced < 0.6f && x.low + x.high > 0.4f))
        {
            if (x.high > 0.45f && x.low < 0.15f) set ("hihat", 0.7f, "fast bright hits");
            else                                 set ("drums", 0.8f, "many hits, little pitch");
            return r;
        }
        if (x.voiced >= 0.4f && x.medianMidi > 0)
        {
            if (x.medianMidi < 48 && x.low > 0.45f)
            {
                set (x.medianMidi < 40 && x.low > 0.85f ? "bass808" : "bass", 0.8f, x.low > 0.85f ? "a deep sine-like sub line" : "a low pitched line");
                return r;
            }
            if (x.glide > 0.5f && x.medianMidi >= 48 && x.medianMidi <= 84 && x.rangeSemis < 26)
            {
                set ("vocal", 0.6f + jmin (0.3f, x.glide - 0.5f), "a sung line (slides between notes)");
                return r;
            }
            if (x.onsetRate < 0.8f && x.dynamics < 12.0f && x.rangeSemis < 3.0f) { set ("pad", 0.55f, "a long held chord"); return r; }
            if (x.onsetRate > 1.2f) set ("keys", 0.5f, "played notes with clear attacks");
            else                    set ("synth", 0.5f, "a held pitched line");
            return r;
        }
        if (x.zcr > 0.3f && x.voiced < 0.2f) { set ("fx", 0.6f, "a noisy texture / sweep"); return r; }
        if (x.onsetRate < 1.0f && x.dynamics < 12.0f) { set ("pad", 0.55f, "a soft even sound with no hits"); return r; }
        if (x.voiced > 0.15f && x.glide > 0.35f) { set ("vocal", 0.45f, "speech-like"); return r; }
        if (x.onsetRate > 1.5f) { set ("perc", 0.45f, "hits"); return r; }
        set ("audio", 0.2f, "not sure");
        return r;
    }

    inline Result classify (te::Engine& engine, const File& f)
    {
        static std::map<String, Result> cache;
        static std::mutex lock;                        // a background naming run can fill the cache meanwhile
        auto key = f.getFullPathName() + String (f.getLastModificationTime().toMilliseconds());
        { std::lock_guard<std::mutex> g (lock); if (auto it = cache.find (key); it != cache.end()) return it->second; }
        Result r;
        if (auto k = kindFromName (f.getFileNameWithoutExtension()); k.isNotEmpty())
        {
            r.kind = k; r.confidence = 0.95f; r.why = "the file name";
            // (2026-12-26, tools-44) "beat", "break", "top" are also what a whole instrumental is called ("Sevgi Beat.wav"): a long file is
            // listened to, and a full mix stays a full mix
            if (Features x; k == "drums" && ! f.getFileNameWithoutExtension().containsIgnoreCase ("drum") && listen (engine, f, x) && x.totalSec > 25.0)
                if (const auto heard = decide (x); heard.kind == "audio") r = heard;
        }
        else
        {
            Features x;
            if (listen (engine, f, x)) r = decide (x);
            else { r.kind = "audio"; r.why = "silent or unreadable"; }
        }
        r.name = nameFor (r.kind);
        { std::lock_guard<std::mutex> g (lock); cache[key] = r; }
        return r;
    }

    // the audio that tells most about a track: its longest audio clip (2026-12-26, c10-21: a muted one only when there is no other)
    inline te::WaveAudioClip* mainClipOf (te::AudioTrack& t)
    {
        te::WaveAudioClip* best = nullptr;
        for (auto c : t.getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
                if (best == nullptr || (w->isMuted() != best->isMuted() ? best->isMuted() : w->getPosition().getLength() > best->getPosition().getLength())) best = w;
        return best;
    }

    // a name the user did not really choose ("Audio 3", "Track 2", "untitled", the file's own name...)
    inline bool isGenericName (te::AudioTrack& t)
    {
        auto n = t.getName().trim();
        return n.isEmpty() || n.matchesWildcard ("Audio*", true) || n.matchesWildcard ("Track*", true) || n.matchesWildcard ("untitled*", true)
               || n.matchesWildcard ("Recording*", true) || n.containsOnly ("0123456789 ");
    }

    inline bool isDefaultName (te::AudioTrack& t, te::WaveAudioClip* c)
    {
        auto n = t.getName().trim();
        if (n.isEmpty() || n.matchesWildcard ("Audio*", true) || n.matchesWildcard ("Track*", true) || n.matchesWildcard ("untitled*", true)
            || n.matchesWildcard ("Recording*", true) || n.containsOnly ("0123456789 "))
            return true;
        if (c != nullptr && n.equalsIgnoreCase (c->getOriginalFile().getFileNameWithoutExtension())) return true;
        return false;
    }

    // names every audio track (all, or only the given ones): name, icon, colour. Returns a summary.
    inline String nameTracks (te::Edit& edit, const Array<te::AudioTrack*>& only, bool renameAll)
    {
        edit.getUndoManager().beginNewTransaction ("AI: name tracks");
        std::map<String, int> used;
        for (auto t : te::getAudioTracks (edit)) used[t->getName()]++;
        int done = 0;
        StringArray lines;
        for (auto t : te::getAudioTracks (edit))
        {
            if (! only.isEmpty() && ! only.contains (t)) continue;
            if (TrackHelpers::findInstrument (t) != nullptr || TrackHelpers::roleOf (*t) == "bus" || TrackHelpers::roleOf (*t) == "rackChannel") continue;
            auto c = mainClipOf (*t);
            if (c == nullptr) continue;
            auto r = classify (edit.engine, c->getOriginalFile());
            // only a sure answer changes anything: a guess is worse than nothing (a song named "Drums")
            if (r.kind == "audio" || r.confidence < 0.75f) { lines.add (t->getName() + ": not sure (" + r.why + "), left as it is"); continue; }
            // the name: from a clear file name, or when the track has a generic name ("Audio 3"); a real file name stays
            const bool fromFileName = r.why == "the file name";
            if (renameAll || (fromFileName ? isDefaultName (*t, c) : isGenericName (*t)))
            {
                auto base = r.name, n = base;
                for (int k = 2; n != t->getName() && used[n] > 0; ++k) n = base + " " + String (k);
                used[t->getName()]--;
                t->setName (n);
                used[n]++;
            }
            t->state.setProperty (IDs::trackIcon, r.kind, &edit.getUndoManager());
            // the clips that wore the old track colour follow the new one
            auto oldCol = t->getColour(), newCol = colourFor (r.kind);
            t->setColour (newCol);
            for (auto cl : t->getClips())
                if (cl->getColour() == oldCol || cl->getColour().isTransparent()) cl->setColour (newCol);
            lines.add (t->getName() + " (" + r.why + ")");
            ++done;
        }
        return done == 0 ? String ("AI: no audio tracks to name") : "AI named " + String (done) + " track" + (done > 1 ? "s" : "") + ": " + lines.joinIntoString (", ");
    }
}
