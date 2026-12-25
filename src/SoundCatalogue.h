#pragma once
// included from Main.cpp (after BrowserIndex.h, MaxAIListen.h, Session.h)

//==============================================================================
// Sound catalogue - "Learn my sounds" (user 2026-12-13 00:02: "Nexus presetlarini o'rganib mukammal qilish kerak"): every preset
// of an instrument plug-in that Max Studio can load by itself is played once (2 bars: C2 for a bar, then C4 - the low and the mid
// register) through an offline render, its sound portrait measured (maxdsp::SoundFeatures: timbre in 24 bands, shape in time,
// noisiness, attack) and kept in a catalogue - name, category, how it was loaded, the portrait and a few plain words
// (dark / bright, sub, short / long, noisy). After that a preset is found by SOUND ("warm sub bass", "bright pluck", "soft pad"),
// not only by its name. Presets the plug-in keeps for itself (reFX's own .nxp library, "pick in window") cannot be loaded from
// here, so they stay by name only - the catalogue says so.
// The catalogue lives in Application Support/Max Studio/sounds/<plugin>.json. The sample library's portraits are the
// FeatureCache of the Browser (the same numbers), filled by "Find similar" and the Drum Kit as they go.
namespace SoundCatalogue
{
    using Features = maxdsp::SoundFeatures;

    struct Entry { String name, category; int kind = 0, program = -1; String file; Features f; };

    // the usual preset categories of instruments (a category word matched inside the preset's category name)
    inline StringArray categoryGuesses() { return { "Bass", "Pad", "Key", "Piano", "Lead", "Pluck", "Synth", "Guitar", "String", "Brass", "Organ", "Bell", "Arp", "Drum", "FX", "Vocal" }; }

    inline File dir() { auto d = Settings::appDataDir().getChildFile ("sounds"); d.createDirectory(); return d; }
    inline File fileFor (const String& plugin) { return dir().getChildFile (File::createLegalFileName (plugin) + ".json"); }

    inline var featuresToVar (const Features& f)
    {
        var a; a.append ((double) f.seconds); a.append ((double) f.rmsDb); a.append ((double) f.attack); a.append ((double) f.flatness);
        for (auto v : f.timbre) a.append ((double) v);
        for (auto v : f.shape) a.append ((double) v);
        return a;
    }
    inline Features featuresFromVar (const var& v)
    {
        Features f;
        auto* a = v.getArray();
        if (a == nullptr || a->size() != 4 + Features::numBands + Features::numSlots) return f;
        int k = 0;
        f.seconds = (float) (double) (*a)[k++]; f.rmsDb = (float) (double) (*a)[k++]; f.attack = (float) (double) (*a)[k++]; f.flatness = (float) (double) (*a)[k++];
        for (auto& x : f.timbre) x = (float) (double) (*a)[k++];
        for (auto& x : f.shape) x = (float) (double) (*a)[k++];
        f.ok = true;
        return f;
    }

    inline std::vector<Entry> load (const String& plugin)
    {
        std::vector<Entry> out;
        auto v = JSON::parse (fileFor (plugin));
        if (auto* arr = v.getProperty ("presets", var()).getArray())
            for (auto& e : *arr)
            {
                Entry en; en.name = e.getProperty ("name", var()).toString(); en.category = e.getProperty ("category", var()).toString();
                en.kind = (int) e.getProperty ("kind", 0); en.program = (int) e.getProperty ("program", -1); en.file = e.getProperty ("file", var()).toString();
                en.f = featuresFromVar (e.getProperty ("f", var()));
                out.push_back (en);
            }
        return out;
    }
    inline void save (const String& plugin, const std::vector<Entry>& list)
    {
        auto* o = new DynamicObject();
        o->setProperty ("plugin", plugin); o->setProperty ("when", Time::getCurrentTime().toISO8601 (true));
        var arr;
        for (auto& en : list)
        {
            auto* e = new DynamicObject();
            e->setProperty ("name", en.name); e->setProperty ("category", en.category); e->setProperty ("kind", en.kind); e->setProperty ("program", en.program);
            if (en.file.isNotEmpty()) e->setProperty ("file", en.file);
            if (en.f.ok) e->setProperty ("f", featuresToVar (en.f));
            arr.append (var (e));
        }
        o->setProperty ("presets", arr);
        fileFor (plugin).replaceWithText (JSON::toString (var (o), true));
    }

    //==========================================================================
    // the character of a portrait in plain words, from the numbers: the brain reads these next to the name
    inline float tilt (const Features& f)         // bright (+) or dark (-): the high bands against the low ones, dB
    {
        float lo = 0, hi = 0;
        for (int i = 0; i < 8; ++i) lo += f.timbre[(size_t) i];
        for (int i = 16; i < 24; ++i) hi += f.timbre[(size_t) i];
        return (hi - lo) / 8.0f;
    }
    inline float sub (const Features& f) { return (f.timbre[0] + f.timbre[1] + f.timbre[2]) / 3.0f; }       // the lowest bands re the mean, dB
    inline float tail (const Features& f) { return (f.shape[5] + f.shape[6] + f.shape[7]) / 3.0f; }          // the end of the note re its loudest, dB
    inline String words (const Features& f)
    {
        if (! f.ok) return {};
        StringArray w;
        const float t = tilt (f);
        w.add (t > 6 ? "bright" : t < -6 ? "dark" : "even");
        if (sub (f) > 4) w.add ("sub");
        if (f.attack < 0.015f) w.add ("sharp attack"); else if (f.attack > 0.15f) w.add ("slow attack");
        w.add (tail (f) < -30 ? "short" : tail (f) > -8 ? "long" : "medium");
        if (f.flatness > 0.35f) w.add ("noisy");
        return w.joinIntoString (", ");
    }

    // a query of sound words ("warm sub bass pluck") -> how well a portrait fits (0 = not asked, higher = better), and the words left for the name
    inline float soundScore (const Features& f, StringArray& wordsLeft)
    {
        if (! f.ok) return 0;
        float s = 0; StringArray left;
        const float t = tilt (f), sb = sub (f), tl = tail (f);
        for (auto& w0 : wordsLeft)
        {
            const auto w = w0.toLowerCase();
            if (w == "bright" || w == "sharp" || w == "crisp") s += jlimit (-1.0f, 1.0f, t / 8.0f);
            else if (w == "dark" || w == "warm" || w == "soft" || w == "mellow") s += jlimit (-1.0f, 1.0f, -t / 8.0f);
            else if (w == "sub" || w == "deep" || w == "808") s += jlimit (-1.0f, 1.0f, sb / 6.0f);
            else if (w == "pluck" || w == "short" || w == "stab" || w == "staccato") s += jlimit (-1.0f, 1.0f, -(tl + 20.0f) / 15.0f);
            else if (w == "pad" || w == "long" || w == "sustained" || w == "legato") s += jlimit (-1.0f, 1.0f, (tl + 20.0f) / 15.0f);
            else if (w == "noisy" || w == "airy" || w == "breathy") s += jlimit (-1.0f, 1.0f, (f.flatness - 0.25f) / 0.2f);
            else if (w == "clean" || w == "pure") s += jlimit (-1.0f, 1.0f, (0.25f - f.flatness) / 0.2f);
            else if (w == "punchy" || w == "percussive") s += jlimit (-1.0f, 1.0f, (0.03f - f.attack) / 0.03f);
            else left.add (w0);
        }
        wordsLeft = left;
        return s;
    }

    // the presets of a plug-in ranked for a query: the name / category words must all match, the sound words rank; "(no catalogue)" when none
    struct Hit { const Entry* e; float score; };
    inline std::vector<Hit> find (const std::vector<Entry>& list, const String& query, int max = 30)
    {
        std::vector<Hit> out;
        StringArray words = StringArray::fromTokens (query.toLowerCase(), " ,/", ""); words.removeEmptyStrings();
        for (auto& e : list)
        {
            StringArray left = words;
            const float sound = soundScore (e.f, left);
            const auto hay = (e.category + " " + e.name).toLowerCase();
            bool all = true; for (auto& w : left) if (! hay.contains (w)) { all = false; break; }
            // a sound word may also live in the name ("Sub Bass 3"): a name hit counts when the portrait is missing
            if (! all)
            {
                StringArray soundInName; bool allButSound = true;
                for (auto& w : words) if (! hay.contains (w)) { if (left.contains (w)) { allButSound = false; break; } }
                if (! allButSound) continue;
                if (e.f.ok) continue;
            }
            // (2026-12-26, tools-56) a sound word in the name or the category counts too: "pad" is a preset called or filed under Pad, not any long sound
            float named = 0; for (auto& w : words) if (! left.contains (w) && hay.contains (w)) named += 0.6f;
            out.push_back ({ &e, sound + named + (all ? 0.5f : 0.0f) });
        }
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.score > b.score; });
        if ((int) out.size() > max) out.resize ((size_t) max);
        return out;
    }
}
