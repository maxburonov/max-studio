#pragma once
// Max Studio settings: one central, typed store.
//  - every setting is described once (Prefs::Def): key, section, group, label, one-line help, type, default,
//    range / choices, unit, scope (Global or Project), "restart required", and how it is applied
//  - values live in the app's settings file (the same file and keys as before, so nothing is lost);
//    a Project-scope setting can be overridden inside the project (saved with it; never in Undo)
//  - change notifications: everything that depends on a setting listens and applies it live
//  - reset (one / section / all), export / import, a backup of the file before every migration
// See SETTINGS.md for the full list.
#include "Common.h"

namespace Prefs
{
    class Store;
    void registerCatalogue (Store&);
    int middleC();                         // the octave number written for MIDI note 60 (3 or 4)
    //       // SettingsCatalogue.h

    enum class Type { toggle, choice, number, text, folder, colour, action, embed };
    enum class Scope { global, project };

    struct Def
    {
        String key, section, group, label, help;
        Type type = Type::toggle;
        var def;                                    // bool / int (choice index) / double / String
        StringArray choices;                        // Type::choice
        double min = 0, max = 1, step = 1;          // Type::number
        String unit;                                // "ms", "dB", "%", "px", "bars", "min"...
        Scope scope = Scope::global;
        bool restart = false;                       // takes effect after a restart (shown as a tag)
        bool secret = false;                        // Type::text: shown as dots (2026-12-26, render-settings-36)
        bool advanced = false;                     // only with "Show hidden / experimental settings"
        String inPlace;                             // has a place of its own in the app (that place): not on the pages, search finds it
        std::function<String()> unavailable;        // non-empty text = disabled on this system, with the reason
        std::function<String (const var&)> warning; // inline warning for a risky value
        std::function<void (const var&)> apply;     // called on start, on every change and on project load
        StringArray keywords;                       // extra words for search
        std::function<void()> run;                  // Type::action: the button's job
        String buttonText;                          // Type::action
        std::function<std::unique_ptr<Component>()> make;   // Type::embed: a whole panel (device, plugin list...)
        int height = 0;                             // Type::embed: its height in the page
    };

    class Store : public ChangeBroadcaster
    {
    public:
        static Store& get()
        {
            static Store s;
            static bool ready = [] { registerCatalogue (s); s.migrate(); return true; }();
            ignoreUnused (ready);
            return s;
        }

        static constexpr int currentVersion = 3;

        void add (Def d)
        {
            jassert (index.find (d.key) == index.end());
            index[d.key] = (int) defs.size();
            defs.push_back (std::move (d));
        }

        const std::vector<Def>& all() const { return defs; }
        void markInPlace (const String& key, const String& where)
        {
            if (auto it = index.find (key); it != index.end()) defs[(size_t) it->second].inPlace = where;
            else jassertfalse;
        }
        const Def* find (const String& key) const
        {
            auto it = index.find (key);
            return it != index.end() ? &defs[(size_t) it->second] : nullptr;
        }

        // the pages in the order of the sidebar (PROJECT: as a song is made; STUDIO: the gear; LOOK & KEYS; SYSTEM)
        static const StringArray& pageOrder()
        {
            static const StringArray o { "General", "Recording", "Playback & Playhead", "Editing", "Mixing",
                                         "Audio & Performance", "MIDI & Controllers", "Plugins", "Files & Render",
                                         "Appearance", "Keyboard Shortcuts", "Max AI", "Advanced" };
            return o;
        }
        static String pageGroup (const String& section)
        {
            const int i = pageOrder().indexOf (section);
            return i < 0 ? String() : i < 5 ? "PROJECT" : i < 9 ? "STUDIO" : i < 11 ? "LOOK & KEYS" : "SYSTEM";
        }
        StringArray sections() const
        {
            StringArray s;
            for (auto& o : pageOrder()) for (auto& d : defs) if (d.section == o) { s.add (o); break; }
            for (auto& d : defs) s.addIfNotAlreadyThere (d.section);
            return s;
        }
        // a setting moves to another page / group (its key and value stay)
        void relocate (const String& key, const String& section, const String& group)
        {
            if (auto it = index.find (key); it != index.end()) { defs[(size_t) it->second].section = section; defs[(size_t) it->second].group = group; }
            else jassertfalse;
        }
        void relocateSection (const String& from, const String& to)
        {
            for (auto& d : defs) if (d.section == from) d.section = to;
        }

        //==============================================================================
        // the project whose overrides count (set when a project opens; empty = none)
        void setProjectState (ValueTree editState)
        {
            project = editState.isValid() ? editState.getOrCreateChildWithName ("MAXSETTINGS", nullptr) : ValueTree();
            applyAll();
            sendChangeMessage();
        }
        Identifier idOf (const String& key) const { return Identifier (safeId (key)); }
        bool hasProject() const { return project.isValid(); }

        bool hasProjectValue (const String& key) const { return project.isValid() && project.hasProperty (Identifier (safeId (key))); }

        var get (const String& key) const
        {
            auto* d = find (key);
            if (d != nullptr && d->scope == Scope::project && hasProjectValue (key))
                return project.getProperty (Identifier (safeId (key)));
            return getGlobal (key);
        }

        var getGlobal (const String& key) const
        {
            auto* d = find (key);
            auto& pf = Settings::get();
            if (d == nullptr) return pf.getValue (key);
            if (! pf.containsKey (key)) return d->def;
            switch (d->type)
            {
                case Type::toggle: return pf.getBoolValue (key, (bool) d->def);
                case Type::choice: return jlimit (0, jmax (0, d->choices.size() - 1), pf.getIntValue (key, (int) d->def));
                case Type::number: return jlimit (d->min, d->max, pf.getDoubleValue (key, (double) d->def));
                default:           return pf.getValue (key, d->def.toString());
            }
        }

        bool   getBool   (const String& key) const { return (bool) get (key); }
        int    getInt    (const String& key) const { return (int) get (key); }
        double getDouble (const String& key) const { return (double) get (key); }
        String getString (const String& key) const { return get (key).toString(); }

        // global value, or the project's own value when inProject (Project-scope settings only)
        void set (const String& key, const var& v, bool inProject = false)
        {
            auto* d = find (key);
            if ((inProject || onlyInProject (key)) && d != nullptr && d->scope == Scope::project && project.isValid())
                project.setProperty (Identifier (safeId (key)), v, nullptr);           // never in Undo
            else
            {
                Settings::get().setValue (key, v);
                Settings::get().saveIfNeeded();
            }
            changed (key);
        }

        void clearProjectValue (const String& key)
        {
            if (project.isValid()) project.removeProperty (Identifier (safeId (key)), nullptr);
            changed (key);
        }

        bool isDefault (const String& key) const
        {
            auto* d = find (key);
            if (d == nullptr || d->type == Type::action || d->type == Type::embed) return true;
            if (hasProjectValue (key)) return (key == "mix.panLaw" && (int) get (key) == (int) get ("new.panLaw"))      // (2026-12-26, render-settings-7: what a new project has)
                                               || (onlyInProject (key) && getBool (key));
            return ! Settings::get().containsKey (key) || getGlobal (key) == d->def
                   || (d->type == Type::number && std::abs ((double) getGlobal (key) - (double) d->def) < 1.0e-9);
        }

        void reset (const String& key)
        {
            if (hasProjectValue (key))
            {
                // (2026-12-24) back to what a new project gets (it fell to the app's own default: another pan law, a louder mix)
                // (2026-12-26, render-settings-7) only the project's own value: the app-wide one is what older projects play with
                if (key == "mix.panLaw") project.setProperty (Identifier (safeId (key)), get ("new.panLaw"), nullptr);
                else if (onlyInProject (key)) project.setProperty (Identifier (safeId (key)), true, nullptr);
                else project.removeProperty (Identifier (safeId (key)), nullptr);
                changed (key);
                return;
            }
            Settings::get().removeValue (key);
            Settings::get().saveIfNeeded();
            changed (key);
        }
        void resetSection (const String& section) { for (auto& d : defs) if (d.section == section && d.key != "ai.apiKey" && ! hasProjectValue (d.key)) reset (d.key); }      // (the open project's own values stay)
        void resetAll() { for (auto& d : defs) if (d.key != "ai.apiKey" && ! hasProjectValue (d.key)) reset (d.key); }      // (2026-12-26, code-19: the key is no setting, as in resetSection)

        // the current project's values become the defaults for new projects, or the other way round
        void saveProjectAsDefaults()
        {
            if (! project.isValid()) return;
            for (auto& d : defs)
                if (d.scope == Scope::project && hasProjectValue (d.key) && ! onlyInProject (d.key))
                    set (d.key == "mix.panLaw" ? String ("new.panLaw") : d.key, project.getProperty (Identifier (safeId (d.key))));      // (2026-12-26, render-settings-6: the app-wide law is the older projects' one)
        }

        //==============================================================================
        // listeners: fn runs on the message thread whenever `key` changes (or for any key when key is empty)
        int listen (const String& key, std::function<void()> fn)
        {
            listeners.push_back ({ ++nextId, key, std::move (fn) });
            return nextId;
        }
        void unlisten (int id) { listeners.erase (std::remove_if (listeners.begin(), listeners.end(), [id] (auto& l) { return l.id == id; }), listeners.end()); }

        void applyAll()
        {
            for (auto& d : defs)
                if (d.apply) d.apply (get (d.key));
        }

        //==============================================================================
        // (2026-12-26, render-settings-31) kept in the settings file but not settings of the pages: the shortcuts, the Quick Actions (c1-7) and the user's own track colours
        static const StringArray& besides() { static const StringArray k { "keyMappings", "contextKeys", "quickMacros", "palette.custom" }; return k; }
        bool exportTo (const File& f) const
        {
            DynamicObject::Ptr o = new DynamicObject();
            o->setProperty ("app", "Max Studio");
            o->setProperty ("version", currentVersion);
            DynamicObject::Ptr vals = new DynamicObject();
            for (auto& d : defs)
                if (d.key != "ai.apiKey" && (! isDefault (d.key) || Settings::get().containsKey (d.key))) vals->setProperty (d.key, getGlobal (d.key));
            for (auto k : besides()) if (Settings::get().getValue (k).isNotEmpty()) vals->setProperty (Identifier (k), Settings::get().getValue (k));
            o->setProperty ("settings", var (vals.get()));
            return f.replaceWithText (JSON::toString (var (o.get())));
        }

        // returns how many settings were taken
        int importFrom (const File& f)
        {
            auto v = JSON::parse (f);
            auto* vals = v.getProperty ("settings", {}).getDynamicObject();
            if (vals == nullptr) return 0;
            backupFile ("before-import");
            int n = 0;
            for (auto& p : vals->getProperties())
                if (find (p.name.toString()) != nullptr || besides().contains (p.name.toString())) { Settings::get().setValue (p.name.toString(), p.value); ++n; }
            Settings::get().saveIfNeeded();
            applyAll();
            auto copy = listeners;                      // (2026-12-26, render-settings-17: they act at once, not after a restart)
            for (auto& l : copy) l.fn();
            sendChangeMessage();
            return n;
        }

        File backupFile (const String& why) const
        {
            Settings::get().saveIfNeeded();
            auto src = Settings::get().getFile();
            auto dir = Settings::appDataDir().getChildFile ("Settings backups");
            dir.createDirectory();
            auto dst = dir.getChildFile ("Max Studio " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + " " + why + ".settings");
            src.copyFileTo (dst);
            return dst;
        }

        // older settings files: keep every value, rename / convert what changed (a backup is made first)
        void migrate()
        {
            auto& pf = Settings::get();
            auto v = pf.getIntValue ("prefs.version", 1);
            if (v >= currentVersion) return;
            if (pf.getFile().existsAsFile()) backupFile ("before-migration-v" + String (v));
            if (v < 2)
            {
                // v1 "clickRecordOnly" (on / off) -> "Metronome plays" choice (0 = playback and recording, 1 = recording only)
                if (pf.containsKey ("clickRecordOnly") && ! pf.containsKey ("metronome.when"))
                    pf.setValue ("metronome.when", pf.getBoolValue ("clickRecordOnly", false) ? 1 : 0);
                // v1 loudness target was a list id starting at 1: now an index starting at 0
                if (pf.containsKey ("lufsTarget") && ! pf.containsKey ("loud.target"))
                    pf.setValue ("loud.target", jmax (0, pf.getIntValue ("lufsTarget", 1) - 1));
            }
            if (v < 3)
            {
                // v2 "maxcomp.look" = "classic" / "fresh" -> "maxcomp.classic" on / off
                if (pf.containsKey ("maxcomp.look") && ! pf.containsKey ("maxcomp.classic"))
                    pf.setValue ("maxcomp.classic", pf.getValue ("maxcomp.look") == "classic");
            }
            pf.setValue ("prefs.version", currentVersion);
            pf.saveIfNeeded();
        }

        static String safeId (const String& key) { return key.replaceCharacters (".:/ ", "____"); }

        // (2026-12-26, sound-6) a rule of the project itself, never an app-wide value: it would change the sound of every older project
        static bool onlyInProject (const String& key) { return key == "mix.busLaw"; }

    private:
        std::vector<Def> defs;
        std::map<String, int> index;
        ValueTree project;
        struct L { int id; String key; std::function<void()> fn; };
        std::vector<L> listeners;
        int nextId = 0;

        void changed (const String& key)
        {
            if (auto* d = find (key)) if (d->apply) d->apply (get (key));
            auto copy = listeners;
            for (auto& l : copy) if (l.key.isEmpty() || l.key == key) l.fn();
            sendChangeMessage();
        }
    };

    inline Store& S() { return Store::get(); }
    inline bool   flag   (const char* key) { return S().getBool (key); }
    inline int    choice (const char* key) { return S().getInt (key); }
    inline double number (const char* key) { return S().getDouble (key); }
}

#include "SettingsCatalogue.h"
