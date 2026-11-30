#pragma once
// included from Main.cpp
#include "maxscript/Sandbox.h"
#include "maxscript/Library.h"
// Max Script in the app (docs/script/PLAN.md part 2): the Host that lets a Lua script touch the open project, and the
// folder the scripts live in. A script runs on the message thread, as ONE undo step; a script that fails is undone.
namespace MaxScriptApp
{
    // the open edit behind maxscript::Host
    struct TeHost : maxscript::Host
    {
        te::Edit& edit;
        std::vector<std::string> lines;       // what the script logged
        bool changed = false;                 // did this run change anything (so a failed run knows whether there is something to undo)
        bool ownUndo = true;                  // false: the caller (a Max AI plan) already has the undo step and keeps it
        explicit TeHost (te::Edit& e) : edit (e) {}

        te::AudioTrack* trackAt (int i) { auto all = te::getAudioTracks (edit); return i >= 0 && i < all.size() ? all[i] : nullptr; }

        void beginUndo (const std::string& name) override { changed = false; if (ownUndo) edit.getUndoManager().beginNewTransaction (String ("Script: ") + name); }
        // a failed script leaves nothing behind: only its own (still open) transaction is undone, never the user's earlier work
        void endUndo (bool ok) override { if (ownUndo && ! ok && changed) edit.getUndoManager().undoCurrentTransactionOnly(); }
        void log (const std::string& line) override { lines.push_back (line); }

        std::vector<maxscript::TrackInfo> tracks() override
        {
            std::vector<maxscript::TrackInfo> out;
            int i = 0;
            for (auto* t : te::getAudioTracks (edit))
            {
                maxscript::TrackInfo ti;
                ti.index = i++; ti.name = t->getName().toStdString();
                if (auto vp = t->getVolumePlugin()) ti.volumeDb = (double) vp->getVolumeDb();
                ti.mute = t->isMuted (false); ti.solo = t->isSolo (false);
                out.push_back (std::move (ti));
            }
            return out;
        }
        bool setTrackName (int i, const std::string& s) override { if (auto* t = trackAt (i)) { t->setName (String (s)); changed = true; return true; } return false; }
        bool setTrackVolumeDb (int i, double db) override
        {
            auto* t = trackAt (i); if (t == nullptr) return false;
            auto vp = t->getVolumePlugin(); if (vp == nullptr) return false;
            vp->setVolumeDb ((float) jlimit (-100.0, 6.0, db)); changed = true; return true;
        }
        bool setTrackMute (int i, bool b) override { if (auto* t = trackAt (i)) { t->setMute (b); changed = true; return true; } return false; }
        bool setTrackSolo (int i, bool b) override { if (auto* t = trackAt (i)) { t->setSolo (b); changed = true; return true; } return false; }
        // --- clips ---
        te::Clip* clipAt (int t, int c)
        {
            auto* tr = trackAt (t); if (tr == nullptr) return nullptr;
            auto& all = tr->getClips();
            return c >= 0 && c < all.size() ? all.getUnchecked (c) : nullptr;
        }
        std::vector<maxscript::ClipInfo> clips (int t) override
        {
            std::vector<maxscript::ClipInfo> out;
            if (auto* tr = trackAt (t))
            {
                int i = 0;
                for (auto* c : tr->getClips())
                {
                    maxscript::ClipInfo ci;
                    ci.index = i++; ci.name = c->getName().toStdString();
                    const auto pos = c->getPosition();
                    ci.start = pos.getStart().inSeconds(); ci.length = pos.getLength().inSeconds(); ci.mute = c->isMuted();
                    if (auto* a = dynamic_cast<te::AudioClipBase*> (c)) ci.gainDb = (double) a->getGainDB();
                    ci.isMidi = dynamic_cast<te::MidiClip*> (c) != nullptr;
                    out.push_back (std::move (ci));
                }
            }
            return out;
        }
        bool setClipMute (int t, int c, bool b) override { if (auto* cl = clipAt (t, c)) { cl->setMuted (b); changed = true; return true; } return false; }
        bool setClipGainDb (int t, int c, double db) override
        {
            if (auto* a = dynamic_cast<te::AudioClipBase*> (clipAt (t, c))) { a->setGainDB ((float) jlimit (-100.0, 24.0, db)); changed = true; return true; }
            return false;
        }
        bool moveClip (int t, int c, double s) override
        {
            if (auto* cl = clipAt (t, c)) { cl->setStart (te::TimePosition::fromSeconds (jmax (0.0, s)), false, true); changed = true; return true; }
            return false;
        }
        bool splitClip (int t, int c, double s) override
        {
            auto* cl = clipAt (t, c); if (cl == nullptr) return false;
            const auto pos = cl->getPosition();
            if (s <= pos.getStart().inSeconds() || s >= pos.getEnd().inSeconds()) return false;       // (a cut must fall inside the clip)
            auto* ct = cl->getClipTrack(); if (ct == nullptr) return false;
            ct->splitClip (*cl, te::TimePosition::fromSeconds (s)); changed = true; return true;
        }
        bool deleteClip (int t, int c) override { if (auto* cl = clipAt (t, c)) { cl->removeFromParent(); changed = true; return true; } return false; }

        // --- plug-ins: what the user sees in the chain (not the fader, the meter, sends and returns) ---
        std::vector<te::Plugin*> chain (int t)
        {
            std::vector<te::Plugin*> out;
            if (auto* tr = trackAt (t))
                for (auto* pl : tr->pluginList)
                {
                    if (dynamic_cast<te::VolumeAndPanPlugin*> (pl) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr
                        || dynamic_cast<te::AuxSendPlugin*> (pl) != nullptr || dynamic_cast<te::AuxReturnPlugin*> (pl) != nullptr) continue;
                    out.push_back (pl);
                }
            return out;
        }
        std::vector<maxscript::PluginInfo> plugins (int t) override
        {
            std::vector<maxscript::PluginInfo> out;
            int i = 0;
            for (auto* pl : chain (t)) out.push_back ({ i++, pl->getName().toStdString(), pl->isEnabled() });
            return out;
        }
        bool setPluginEnabled (int t, int p, bool b) override
        {
            auto c = chain (t); if (p < 0 || p >= (int) c.size()) return false;
            c[(size_t) p]->setEnabled (b); changed = true; return true;
        }
        std::vector<maxscript::ParamInfo> params (int t, int p) override
        {
            std::vector<maxscript::ParamInfo> out;
            auto c = chain (t); if (p < 0 || p >= (int) c.size()) return out;
            int i = 0;
            for (auto* q : c[(size_t) p]->getAutomatableParameters())
                out.push_back ({ i++, q->getParameterName().toStdString(), (double) q->getCurrentNormalisedValue(), q->getCurrentValueAsString().toStdString() });
            return out;
        }
        bool setParam (int t, int p, int q, double v) override
        {
            auto c = chain (t); if (p < 0 || p >= (int) c.size()) return false;
            auto all = c[(size_t) p]->getAutomatableParameters();
            if (q < 0 || q >= all.size()) return false;
            all[q]->setNormalisedParameter ((float) jlimit (0.0, 1.0, v), juce::sendNotification); changed = true; return true;
        }

        double cursor() override { return edit.getTransport().getPosition().inSeconds(); }
        bool setCursor (double s) override { edit.getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, s))); return true; }
        double tempo() override { return edit.tempoSequence.getBpmAt (edit.getTransport().getPosition()); }
        bool addMarker (double s, const std::string& name) override
        {
            if (auto m = edit.getMarkerManager().createMarker (-1, te::TimePosition::fromSeconds (jmax (0.0, s)), {}, nullptr)) { m->setName (String (name)); changed = true; return true; }
            return false;
        }
    };

    // The same project, read-only: every change is only checked (does that track / clip / plug-in / parameter exist?) and said to have
    // worked. A script written by Max AI is run on this first, so a wrong index or a parameter name that is not there shows up before
    // the user sees the script.
    struct DryHost : TeHost
    {
        using TeHost::TeHost;
        void beginUndo (const std::string&) override {}
        void endUndo (bool) override {}
        bool setTrackName (int i, const std::string&) override { return trackAt (i) != nullptr; }
        bool setTrackVolumeDb (int i, double) override { return trackAt (i) != nullptr; }
        bool setTrackMute (int i, bool) override { return trackAt (i) != nullptr; }
        bool setTrackSolo (int i, bool) override { return trackAt (i) != nullptr; }
        bool setClipMute (int t, int c, bool) override { return clipAt (t, c) != nullptr; }
        bool setClipGainDb (int t, int c, double) override { return dynamic_cast<te::AudioClipBase*> (clipAt (t, c)) != nullptr; }
        bool moveClip (int t, int c, double) override { return clipAt (t, c) != nullptr; }
        bool splitClip (int t, int c, double s) override
        {
            auto* cl = clipAt (t, c); if (cl == nullptr) return false;
            const auto pos = cl->getPosition(); return s > pos.getStart().inSeconds() && s < pos.getEnd().inSeconds();
        }
        bool deleteClip (int t, int c) override { return clipAt (t, c) != nullptr; }
        bool setPluginEnabled (int t, int p, bool) override { return p >= 0 && p < (int) chain (t).size(); }
        bool setParam (int t, int p, int q, double) override
        {
            auto c = chain (t); if (p < 0 || p >= (int) c.size()) return false;
            return q >= 0 && q < c[(size_t) p]->getAutomatableParameters().size();
        }
        bool setCursor (double) override { return true; }
        bool addMarker (double, const std::string&) override { return true; }
    };

    inline File folder()
    {
        auto d = Settings::appDataDir().getChildFile ("Scripts");
        d.createDirectory();
        return d;
    }

    // The scripts folder as a duplicate-free library (the same function is listed once however many copies lie in the folder).
    // Built-in command ids a script may claim with `-- @builtin <id>` are the names of the app's own commands.
    struct Store
    {
        maxscript::Library library;
        maxscript::ScanReport report;
        void rescan()
        {
            // an empty folder gets one small example, so there is something to read and run
            if (! folder().findChildFiles (File::findFiles, true, "*.lua").size())
                folder().getChildFile ("example_clean_names.lua").replaceWithText (
                    "-- @title Clean track names\n-- @about Trims the spaces at the end of every track name\n"
                    "for _, t in ipairs(max.tracks()) do\n  max.setTrackName(t.index, (t.name:gsub('%s+$', '')))\nend\n");
            library = maxscript::Library();
            library.setBuiltins ({ "nextGridLine", "prevGridLine", "selectAll", "toggleSnap", "addMarker", "undo", "redo", "zoomIn", "zoomOut" });
            report = library.scanFolder (folder().getFullPathName().toStdString());
        }
    };

    struct Outcome { bool ok = false, changed = false; String text; };

    // run the named script of the store on the open project; the text is what the user is told (the script's log or its error)
    inline Outcome runNamed (Store& store, const String& name, te::Edit& edit)
    {
        Outcome o;
        const auto* s = store.library.find (name.toStdString());
        if (s == nullptr) { o.text = "No script named " + name; return o; }
        TeHost host (edit);
        const auto r = maxscript::run (s->source, s->name, host);
        o.ok = r.ok; o.changed = host.changed;
        if (r.ok) { StringArray out; for (auto& l : host.lines) out.add (String (l)); o.text = out.isEmpty() ? String ("Done") : out.joinIntoString ("\n"); }
        else o.text = String (r.error) + (host.changed ? "\n(its changes were undone)" : String());
        return o;
    }

    // --- a script written by Max AI ---
    struct Saved { bool ok = false, duplicate = false; String name, title, error; };

    inline String safeName (String n)
    {
        n = n.trim().toLowerCase().replaceCharacter (' ', '_');
        String out; for (auto c : n) if (CharacterFunctions::isLetterOrDigit (c) || c == '_' || c == '-') out << String::charToString (c);
        return out.substring (0, 40).isEmpty() ? String ("script") : out.substring (0, 40);
    }

    // Checks the script (compiles, runs it dry on this project), and saves it into the scripts folder unless the library
    // already has the same function. Never overwrites a file: a name that is taken gets _2, _3 ... The script is NOT run.
    inline Saved saveAiScript (Store& store, const String& wantName, const String& title, const String& about, const String& lua, te::Edit& edit)
    {
        Saved r;
        if (lua.trim().isEmpty()) { r.error = "the script has no code"; return r; }
        String text = lua.replace ("\r\n", "\n");
        if (maxscript::Library::header (text.toStdString(), "title").empty())
            text = "-- @title " + (title.isNotEmpty() ? title : wantName) + "\n" + (about.isNotEmpty() ? "-- @about " + about.replaceCharacter ('\n', ' ') + "\n" : String()) + text;
        std::string err;
        const auto key = maxscript::functionKey (text.toStdString(), &err);
        if (key.empty()) { r.error = "does not compile: " + String (err); return r; }
        {
            DryHost dry (edit);
            maxscript::Limits lim; lim.maxInstructions = 2'000'000; lim.maxMemory = 16u << 20;
            const auto run = maxscript::run (text.toStdString(), wantName.toStdString(), dry, lim);
            if (! run.ok) { r.error = "fails on this project: " + String (run.error); return r; }
        }
        store.rescan();
        for (auto& sc : store.library.scripts())
            if (sc.key == key) { r.ok = true; r.duplicate = true; r.name = String (sc.name); r.title = String (sc.title); return r; }
        String base = safeName (wantName), name = base;
        for (int n = 2; folder().getChildFile (name + ".lua").exists(); ++n) name = base + "_" + String (n);
        if (! folder().getChildFile (name + ".lua").replaceWithText (text)) { r.error = "the file could not be written"; return r; }
        r.ok = true; r.name = name;
        r.title = String (maxscript::Library::header (text.toStdString(), "title"));
        return r;
    }
}
