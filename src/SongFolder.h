#pragma once
#include "MidiImport.h"

//==============================================================================
// (2026-12-26, ideas-B 1 / ideas-C 61) A song's folder dropped onto the arrangement: its audio (stems) and MIDI files, also out of
// "Stems" and "MIDI" folders in it, each on a new track named after its file, all from the project's start; its tempo out of the MIDI
// files or the names. The tracks that are there stay as they are (muted when he says so). One undo step.
namespace SongFolder
{
    constexpr int mostFiles = 64;          // (more: a sample folder, not a song)

    struct Item { File file; bool mute = false; };                       // mute: a whole mix beside its own stems
    struct Plan
    {
        String name;
        std::vector<Item> audio; std::vector<File> midi;
        double bpm = 0; String bpmFrom;                                  // 0: it cannot be told
        bool severalTempos = false;                                      // (the MIDI files do not agree, or change the tempo)
        StringArray bad;                                                 // audio files that cannot be read
        bool empty() const { return audio.empty() && midi.empty(); }
    };

    inline bool isMidi (const File& f)   { return f.hasFileExtension ("mid;midi"); }
    inline bool isAudio (const File& f)  { return f.hasFileExtension ("wav;aif;aiff;mp3;flac;m4a;ogg;caf"); }
    inline bool hasFolder (const StringArray& paths) { for (auto& p : paths) if (File (p).isDirectory()) return true; return false; }

    inline String bpmText (double b) { return String (b, std::abs (b - std::round (b)) < 0.005 ? 0 : 2) + " BPM"; }

    // the first tempo of a MIDI file (0: it has none); others: it has another one later
    inline double tempoOf (const File& f, bool& others)
    {
        MidiFile mf; FileInputStream in (f);
        if (! in.openedOk() || ! mf.readFrom (in)) return 0;
        MidiMessageSequence t; mf.findAllTempoEvents (t);
        double first = 0;
        for (auto* ev : t)
        {
            const double b = std::round (60000.0 / jmax (0.001, ev->message.getTempoSecondsPerQuarterNote())) / 1000.0;
            if (first == 0) first = b; else if (std::abs (b - first) > 0.02) others = true;
        }
        return first;
    }

    inline Plan read (te::Engine& engine, const StringArray& paths)
    {
        Plan p;
        std::vector<std::pair<File, bool>> files;                        // (out of a Stems folder?)
        // ("._name": the Mac's own notes beside each file on a drive that is not formatted for the Mac)
        auto real = [] (const File& f) { return ! f.getFileName().startsWithChar ('.') && f.getFileName() != "__MACOSX"; };
        auto sorted = [&] (const File& dir, int what) { Array<File> a; for (auto& f : dir.findChildFiles (what, false)) if (real (f)) a.add (f); struct { int compareElements (const File& x, const File& y) const { return x.getFileName().compareNatural (y.getFileName()); } } c; a.sort (c); return a; };
        for (auto& path : paths)
        {
            File d (path);
            if (! d.isDirectory()) { if (d.existsAsFile() && real (d)) files.push_back ({ d, false }); continue; }
            if (p.name.isEmpty()) p.name = d.getFileName();
            // an unpacked archive: the folder in a folder of the same song
            if (auto subs = sorted (d, File::findDirectories); subs.size() == 1 && sorted (d, File::findFiles).isEmpty()) d = subs[0];
            for (auto& f : sorted (d, File::findFiles)) files.push_back ({ f, false });
            auto kind = [] (const File& s) { const auto n = s.getFileName().trim().toLowerCase(); return n == "stems" || n == "stem" || n == "audio" ? 1 : n == "midi" || n == "mid" ? 2 : 0; };
            const bool isStems = kind (d) == 1;
            if (isStems) for (auto& f : files) f.second = true;
            for (auto& s : sorted (d, File::findDirectories))
                if (const int k = kind (s); k != 0) for (auto& f : sorted (s, File::findFiles)) files.push_back ({ f, k == 1 });
        }
        bool stems = false; for (auto& [f, inStems] : files) stems = stems || (inStems && isAudio (f));
        std::vector<double> midiBpm;
        for (auto& [f, inStems] : files)
        {
            if (isMidi (f)) { p.midi.push_back (f); if (const double b = tempoOf (f, p.severalTempos); b > 0) midiBpm.push_back (b); continue; }
            if (! isAudio (f)) continue;
            // the same sound as an mp3 beside the wav
            bool twice = false;
            if (f.hasFileExtension ("mp3;m4a;ogg")) for (auto& o : files) twice = twice || (o.first != f && o.first.hasFileExtension ("wav;aif;aiff;flac") && o.first.getParentDirectory() == f.getParentDirectory() && o.first.getFileNameWithoutExtension() == f.getFileNameWithoutExtension());
            if (twice) continue;
            if (! te::AudioFile (engine, f).isValid()) { p.bad.add (f.getFileName()); continue; }
            // a whole mix beside the Stems folder would play everything twice: it comes along muted
            p.audio.push_back ({ f, stems && ! inStems });
        }
        std::stable_partition (p.audio.begin(), p.audio.end(), [] (auto& a) { return ! a.mute; });

        // the tempo: what the MIDI files say; a name that says "127 BPM" goes before a 120 there (many programs write that when they know none)
        double named = 0; bool says = false;
        for (auto n : [&] { StringArray a; a.add (p.name); for (auto& a2 : p.audio) a.add (a2.file.getFileNameWithoutExtension()); for (auto& m : p.midi) a.add (m.getFileNameWithoutExtension()); return a; }())
            if (named == 0) { const double b = Tools::tempoInName (n, 0, says); if (says) named = b; }
        for (auto b : midiBpm) if (std::abs (b - midiBpm[0]) > 0.02) p.severalTempos = true;
        if (! midiBpm.empty() && (named == 0 || std::abs (midiBpm[0] - 120.0) > 0.01)) { p.bpm = midiBpm[0]; p.bpmFrom = "MIDI file"; }
        else if (named > 0) { p.bpm = named; p.bpmFrom = "name"; }
        if (p.bpm < 20.0 || p.bpm > 400.0) p.bpm = 0;
        return p;
    }

    // the topmost tracks that hold the clips there are and can be heard
    inline Array<te::Track*> oldTracks (te::Edit& e, bool heardOnly)
    {
        Array<te::Track*> out;
        for (auto* t : te::getAudioTracks (e))
        {
            if (t->getClips().isEmpty() || (heardOnly && t->isMuted (true))) continue;
            te::Track* top = t; while (auto* f = top->getParentFolderTrack()) top = f;
            out.addIfNotAlreadyThere (top);
        }
        return out;
    }
    inline bool sameTempo (te::Edit& e, const Plan& p) { return p.bpm <= 0 || std::abs (e.tempoSequence.getTempo (0)->getBpm() - p.bpm) < 0.01; }
    inline bool oneTempo (te::Edit& e) { return e.tempoSequence.getNumTempos() == 1; }

    // what is asked before (empty: nothing). mute: it is about the old tracks; else only about the tempo
    inline String question (te::Edit& e, const Plan& p, bool& mute)
    {
        const auto heard = oldTracks (e, true), all = oldTracks (e, false);
        const bool tempo = ! sameTempo (e, p) && oneTempo (e) && ! all.isEmpty();
        mute = ! heard.isEmpty();
        if (! mute && ! tempo) return {};
        const auto now = bpmText (e.tempoSequence.getTempo (0)->getBpm()), its = bpmText (p.bpm);
        String s; s << "\"" << p.name << "\" goes onto new tracks, from the start of the project.\n\n";
        if (! mute) return s + "It is at " + its + ", the project at " + now + ". Set the project to " + its + "?";
        s << "Mute the old tracks" << (heard.size() > 1 ? " (" + String (heard.size()) + ")?" : String ("?"));
        if (tempo) s << "\n\nThe folder is at " << its << ", the project at " << now << ". When the old tracks are muted the project goes to " << its << "; when they play on it stays at " << now << ", and the new audio does not lie on its grid.";
        return s;
    }

    // everything in one undo step. Returns a line for the status bar; notes: what he has to know beside it
    inline String place (te::Edit& e, const Plan& p, bool muteOld, bool setTempo, StringArray& notes, te::AudioTrack** toSelect = nullptr)
    {
        auto& um = e.getUndoManager();
        um.beginNewTransaction ("Song folder");
        if (muteOld) for (auto* t : oldTracks (e, true)) t->state.setProperty (te::IDs::mute, true, &um);
        const double was = e.tempoSequence.getTempo (0)->getBpm();
        const bool moved = setTempo && ! sameTempo (e, p) && oneTempo (e);
        if (moved) TempoEdit::setBpm (e, *e.tempoSequence.getTempo (0), p.bpm);

        int stems = 0, parts = 0, mixes = 0; StringArray names, wrong (p.bad);
        auto track = [&] (const String& name, bool instrument) -> te::AudioTrack*
        {
            auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
            if (t == nullptr) return nullptr;
            t->setName (name); names.add (name);
            const int n = te::getAudioTracks (e).size() - 1;
            if (instrument) t->state.setProperty ("maxKind", "instrument", nullptr);
            t->setColour (instrument ? TrackPalette::forNewInstrument (name, n) : TrackPalette::forNewTrack (name, n));
            TrackHelpers::addDefaultEq (e, t.get());
            if (toSelect != nullptr && *toSelect == nullptr) *toSelect = t.get();
            return t.get();
        };
        for (auto& a : p.audio)
        {
            const auto name = a.file.getFileNameWithoutExtension();
            auto* t = track (name, false);
            if (t == nullptr) continue;
            const double len = te::AudioFile (e.engine, a.file).getLength();
            auto c = t->insertWaveClip (name, a.file, { { te::TimePosition(), te::TimeDuration::fromSeconds (len) }, {} }, false);
            if (c == nullptr) { wrong.add (a.file.getFileName()); continue; }
            c->setAutoTempo (false);
            c->setTimeStretchMode (te::TimeStretcher::defaultMode);
            c->setColour (TrackHelpers::colourOf (*t));
            if (a.mute) { t->state.setProperty (te::IDs::mute, true, &um); ++mixes; } else ++stems;
        }
        for (auto& f : p.midi)
        {
            const auto file = f.getFileNameWithoutExtension(); const auto in = MidiImport::partsOf (f);
            if (in.empty()) wrong.add (f.getFileName() + " (no notes)");
            for (auto& part : in)
            {
                auto name = in.size() == 1 ? file : p.midi.size() == 1 ? part.name : file + " - " + part.name;
                if (names.contains (name, true)) name << " MIDI";
                auto* t = track (name, true);
                if (t == nullptr) continue;
                const auto r = MidiImport::intoTrack (*t, f, 0.0, 0, part.channel, name, part.track);
                if (r.clip != nullptr) { r.clip->setColour (TrackHelpers::colourOf (*t)); ++parts; }
                else { e.deleteTrack (t); wrong.add (f.getFileName() + " (" + r.error + ")"); }
            }
        }
        // (the status line holds 70 letters; what needs more room goes to `notes`)
        String s = String (stems + mixes) + " audio";
        if (parts > 0) s = (stems + mixes > 0 ? s + " and " : String()) + String (parts) + " MIDI " + (parts == 1 ? "track" : "tracks") + " (no instrument)";
        else s << (stems + mixes == 1 ? " track" : " tracks");
        s << ", " << (p.bpm <= 0 ? "tempo unknown (" + bpmText (was) + ")" : moved ? bpmText (p.bpm) + " now" : sameTempo (e, p) ? bpmText (was) : String (p.bpm, std::abs (p.bpm - std::round (p.bpm)) < 0.005 ? 0 : 2) + " on a " + bpmText (was) + " grid");
        if (p.severalTempos) notes.add ("Its MIDI files have more than one tempo. Only the first is used: " + bpmText (p.bpm) + ".");
        if (! wrong.isEmpty()) notes.add ("Could not be read: " + wrong.joinIntoString (", "));
        for (auto* t : te::getAllTracks (e)) if (t->isSolo (false)) { notes.add ("\"" + t->getName() + "\" is soloed: the new tracks are silent until that is off."); break; }
        return s;
    }
}
