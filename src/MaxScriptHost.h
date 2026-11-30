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
        explicit TeHost (te::Edit& e) : edit (e) {}

        te::AudioTrack* trackAt (int i) { auto all = te::getAudioTracks (edit); return i >= 0 && i < all.size() ? all[i] : nullptr; }

        void beginUndo (const std::string& name) override { changed = false; edit.getUndoManager().beginNewTransaction (String ("Script: ") + name); }
        // a failed script leaves nothing behind: only its own (still open) transaction is undone, never the user's earlier work
        void endUndo (bool ok) override { if (! ok && changed) edit.getUndoManager().undoCurrentTransactionOnly(); }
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
        double cursor() override { return edit.getTransport().getPosition().inSeconds(); }
        bool setCursor (double s) override { edit.getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, s))); return true; }
        double tempo() override { return edit.tempoSequence.getBpmAt (edit.getTransport().getPosition()); }
        bool addMarker (double s, const std::string& name) override
        {
            if (auto m = edit.getMarkerManager().createMarker (-1, te::TimePosition::fromSeconds (jmax (0.0, s)), {}, nullptr)) { m->setName (String (name)); changed = true; return true; }
            return false;
        }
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
}
