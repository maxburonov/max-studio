#pragma once
// included from Main.cpp (after MaxAIRebuild.h, DrumKit.h, RebuildSong.h)
#include "maxdsp/SongRead.h"

//==============================================================================
// Max AI's ears for a rebuild (user 2026-12-25 04:18 "max ai ni ishlash prinsipini yaxshila"): the stems on the
// arrangement read as a song (maxdsp/SongRead: grid, key, chords, form, bass line, drums, every part's notes), a part
// written from that reading, a part checked against its stem bar by bar, a sound chosen by playing the part with it,
// a kick layered from three samples. Everything here only measures or writes what it was told; the musical choices
// are the brain's.
namespace MaxAI::SongTools
{
    namespace S = maxdsp::song;

    struct ClipBit { File file; int64 from = 0, num = 0; double at = 0, speed = 1; bool reversed = false; float gain = 1.0f; };      // (2026-12-26, main-14: reversed, gain)
    struct StemRef { String name; te::EditItemID track; S::Kind kind = S::Kind::harmony; std::vector<ClipBit> clips; };
    struct Store
    {
        S::Song song; std::vector<StemRef> stems; double t0 = 0;                    // t0: where the stems' time 0 is in the project, seconds
        uint32 serial = 0;
        double projectSec (double songBeat) const { return t0 + song.sec (songBeat); }
    };
    inline std::shared_ptr<Store>& store() { static std::shared_ptr<Store> s; return s; }
    inline std::atomic<float>& progress() { static std::atomic<float> p { -1.0f }; return p; }
    inline std::atomic<bool>& stop() { static std::atomic<bool> b { false }; return b; }

    inline std::optional<S::Kind> kindOf (const String& name)
    {
        const auto n = " " + name.toLowerCase() + " "; auto has = [&] (std::initializer_list<const char*> w) { for (auto* x : w) if (n.contains (x)) return true; return false; };
        if (has ({ "master", "full mix", "mixdown", "instrumental", "referen", "minus", "tempo-locked", "karaoke" })) return {};
        if (has ({ "vocal", "vokal", "vox", "voice", "choir", "bgv", "bek ", "acapella" })) return S::Kind::vocal;
        if (has ({ "perc", "shaker" })) return S::Kind::percussion;
        if (has ({ "drum", "baraban", "beat", "kick", "snare", "clap", "cymbal", "crash", " snap", "_snap", " hat", "_hat", "-hat", "hihat", " tom ", " toms ", "_tom" })) return S::Kind::drums;      // (2026-12-26, tools-16)
        if (has ({ "bass", "808", " bas " })) return S::Kind::bass;
        if (has ({ " fx", "sfx", "riser", "noise" })) return {};
        return S::Kind::harmony;
    }

    // (message thread) the audio tracks that are stems: "only": just these
    inline std::vector<StemRef> stemsOf (const Array<te::Track*>& tracks, const Array<te::Track*>& only, double& t0)
    {
        std::vector<StemRef> out; t0 = 1e9; AudioFormatManager fm; fm.registerBasicFormats();
        for (auto* t : tracks)
        {
            if (! only.isEmpty() && ! only.contains (t)) continue;
            auto* ct = dynamic_cast<te::ClipTrack*> (t); const auto k = kindOf (t->getName()); if (ct == nullptr || ! k) continue;
            if (*k == S::Kind::drums && t->getName().containsIgnoreCase ("beat") && ! t->getName().containsIgnoreCase ("drum"))       // (tools-44: "... Beat" may be the whole instrumental)
                if (auto* at = dynamic_cast<te::AudioTrack*> (t)) if (auto* mc = AI::mainClipOf (*at); mc != nullptr && AI::classify (mc->edit.engine, mc->getOriginalFile()).kind == "audio") continue;
            StemRef r; r.name = t->getName(); r.track = t->itemID; r.kind = *k;
            for (auto* c : ct->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && ! w->isMuted())        // (tools-16: a muted clip is not in the song)
                {
                    std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (w->getOriginalFile())); if (rd == nullptr) continue;
                    ClipBit b; b.file = w->getOriginalFile(); b.speed = Tools::fileRate (*w); b.at = w->getPosition().getStart().inSeconds();
                    b.from = (int64) (w->getPosition().getOffset().inSeconds() * b.speed * rd->sampleRate); b.num = jmin ((int64) (w->getPosition().getLength().inSeconds() * b.speed * rd->sampleRate), rd->lengthInSamples - b.from);
                    b.reversed = w->getIsReversed(); b.gain = Decibels::decibelsToGain (w->getGainDB());
                    if (b.reversed) b.from = jmax ((int64) 0, rd->lengthInSamples - b.from - b.num);
                    if (b.num > 0) { t0 = jmin (t0, b.at); r.clips.push_back (b); }
                }
            if (! r.clips.empty()) out.push_back (r);
        }
        return out;
    }

    // a stem's sound, mono 44100 Hz, from the project's t0
    inline std::vector<float> readStem (const StemRef& r, double t0)
    {
        std::vector<float> out; AudioFormatManager fm; fm.registerBasicFormats();
        for (auto& b : r.clips)
        {
            std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (b.file)); if (rd == nullptr) continue;
            AudioBuffer<float> a ((int) rd->numChannels, (int) b.num); rd->read (&a, 0, (int) b.num, b.from, true, true);
            for (int c = 1; c < a.getNumChannels(); ++c) a.addFrom (0, 0, a, c, 0, a.getNumSamples()); a.applyGain (0, 0, a.getNumSamples(), b.gain / (float) a.getNumChannels());
            if (b.reversed) a.reverse (0, 0, a.getNumSamples());
            const double ratio = b.speed * rd->sampleRate / 44100.0; const int n = (int) ((double) b.num / ratio) - 8; if (n <= 0) continue;
            std::vector<float> x ((size_t) n);
            if (std::abs (ratio - 1) < 1e-9) std::copy (a.getReadPointer (0), a.getReadPointer (0) + n, x.begin());
            else { WindowedSincInterpolator i; i.process (ratio, a.getReadPointer (0), x.data(), n, a.getNumSamples(), 0);
                   const int late = roundToInt (WindowedSincInterpolator::getBaseLatency() / ratio); if (late > 0 && late < n) { x.erase (x.begin(), x.begin() + late); x.resize ((size_t) n, 0.0f); } }
            const size_t at = (size_t) jmax (0.0, (b.at - t0) * 44100.0); if (out.size() < at + x.size()) out.resize (at + x.size(), 0.0f);
            for (size_t i = 0; i < x.size(); ++i) out[at + i] += x[i];
        }
        return out;
    }

    inline bool noteNet (const std::vector<float>& x, S::Posteriors& P)
    {
        std::vector<NeuralModels::NoteOut> none; NeuralModels::RawNotes r;
        if (! NeuralModels::notes (x, 22050.0, false, none, [] (float) { return ! stop().load(); }, &r)) return false;
        P.t = std::move (r.t); P.frames = std::move (r.frames); P.onsets = std::move (r.onsets); return true;
    }

    //==========================================================================
    inline int rootOfKey (const String& key)          // "F#m" -> 6; none: 0
    {
        const auto k = key.trim(); if (k.isEmpty()) return 0; const int i = String ("C D EF G A B").indexOfChar (CharacterFunctions::toUpperCase (k[0]));
        return i < 0 ? 0 : (i + (k[1] == '#' ? 1 : k[1] == 'b' ? 11 : 0)) % 12;
    }
    inline double beatOf (te::Edit& e, double sec) { return e.tempoSequence.toBeats (te::TimePosition::fromSeconds (sec)).inBeats(); }
    inline int beatsPerBar (te::Edit& e) { return jmax (1, e.tempoSequence.getTimeSigAt (te::TimePosition()).numerator.get()); }
    inline int barOf (te::Edit& e, const Store& s, int songBar) { return (int) std::floor (beatOf (e, s.projectSec (songBar * 4)) / beatsPerBar (e) + 0.25) + 1; }
    // how far the song's bar lines are from the project's, in ms (+ = the stems are late), and in beats
    inline double gridErrorMs (te::Edit& e, const Store& s)
    {
        const double b = beatOf (e, s.projectSec (0)), bpb = beatsPerBar (e), at = std::round (b / bpb) * bpb;
        return (s.projectSec (0) - e.tempoSequence.toTime (te::BeatPosition::fromBeats (at)).inSeconds()) * 1000.0;
    }
    inline String chordName (const S::Chord& c) { return String (S::noteName (c.root)) + (c.minor ? "m" : ""); }
    inline S::Part* partNamed (Store& s, const String& n)
    {
        for (auto& p : s.song.parts) if (String (p.name).equalsIgnoreCase (n.trim())) return &p;
        for (auto& p : s.song.parts) if (String (p.name).containsIgnoreCase (n.trim()) && n.trim().isNotEmpty()) return &p;
        return nullptr;
    }

    inline String report (te::Edit& e, Store& s)
    {
        auto& g = s.song; String o; const double err = gridErrorMs (e, s), pb = e.tempoSequence.getBpmAt (te::TimePosition());
        o << "THE SONG, READ FROM ITS STEMS (bars are the project's):\n";
        if (beatsPerBar (e) == 2) o << "the project counts in 2/4: one bar of the reading (four beats) is two of its bars; \"every N bars\", \"a bar\" and the chord rows below count four-beat bars, the bar numbers are the project's\n";      // (tools-15)
        o << "grid: the stems play at " << String (g.bpm, 2) << " BPM (project " << String (pb, 2) << "), beat clearness " << roundToInt (g.gridFit * 100) << " %; their bar lines are " << roundToInt (std::abs (err)) << " ms " << (err >= 0 ? "late" : "early") << " of the project's";
        double spread = 0; for (auto d : g.driftMs) spread = jmax (spread, std::abs (d));
        o << (std::abs (err) > 8 ? " -> run alignStems FIRST, then write parts" : " (fine)") << "; drift through the song at most " << roundToInt (spread) << " ms\n";
        if (std::abs (g.bpm - pb) > 0.02) o << "WARNING: the tempo differs: set the project to " << String (g.bpm, 2) << " (\"tempo\"), then alignStems, before writing anything (no need to read again; the bar numbers here are still in the old tempo, alignStems gives the right ones). Other tempos that fit: " << [&] { StringArray t; for (auto& [b, f] : g.tempos) t.add (String (b, 2) + " (" + String (roundToInt (f * 100)) + " %)"); return t.joinIntoString (", "); }() << "\n";
        o << "key: " << S::noteName (g.tonic) << (g.minor ? " minor" : " major") << "; the harmony repeats every " << g.loop << " bars\n";
        o << "sections (from what plays) with their chords, two per bar, \".\" = the same goes on; the first " << g.loop << " bars of each:\n";
        for (auto& [a, z] : g.sections)
        {
            StringArray on; for (auto& st : s.stems) { auto it = g.on.find (st.name.toStdString()); if (it == g.on.end()) continue; int c = 0; for (int b = a; b < z; ++b) c += it->second[(size_t) b]; if (c * 2 >= z - a) on.add (st.name); }
            o << " bars " << barOf (e, s, a) << "-" << barOf (e, s, z) - 1 << ": "; String last;
            for (int b = a; b < jmin (z, a + g.loop); ++b) { for (int h = 0; h < 2; ++h) { const auto c = chordName (g.chords[(size_t) (b * 2 + h)]); o << (c == last ? "." : c) << (h == 0 ? " " : ""); last = c; } o << " | "; }
            o << " plays: " << on.joinIntoString (", ") << "\n";
        }
        o << "parts read (use the name in writePart / readPart). match = how well the notes agree with the stem's sound, 0-100; over 75 is good, under 65 do not trust it:\n";
        for (auto& p : g.parts)
        {
            if (p.notes.empty()) continue; int lo = 127, hi = 0; for (auto& n : p.notes) { lo = jmin (lo, n.pitch); hi = jmax (hi, n.pitch); } int bars = 0; { std::set<int> b; for (auto& n : p.notes) b.insert ((int) (n.beat / 4)); bars = (int) b.size(); }
            o << " \"" << p.name << "\": " << (int) p.notes.size() << " notes in " << bars << " bars (" << String (p.notes.size() / (double) jmax (1, bars), 1) << " a bar)";
            if (p.kind != S::Kind::drums) { o << ", " << MidiMessage::getMidiNoteName (lo, true, true, 4) << "-" << MidiMessage::getMidiNoteName (hi, true, true, 4) << ", match " << roundToInt (p.match * 100); if (! p.weakBars.empty()) { StringArray w; for (int b : p.weakBars) if (w.size() < 12) w.add (String (barOf (e, s, b))); o << ", doubtful bars " << w.joinIntoString (",") << (p.weakBars.size() > 12 ? " ..." : ""); } if (hi >= 84 && p.notes.size() / (double) jmax (1, bars) > 24) o << " - many high notes: on a plucked sound this turns into bells; keep the chords and the tune, not every note"; }
            o << "\n";
        }
        if (std::abs (g.swing) > 0.03) o << "swing: the odd 16ths are " << roundToInt (g.swing * 100) << " % of a 16th late\n";
        return o;
    }

    //==========================================================================
    // a part's notes in project beats; bars are the project's (0: all)
    inline std::vector<S::Note> notesIn (te::Edit& e, const Store& s, const std::vector<S::Note>& in, int fromBar, int toBar)
    {
        std::vector<S::Note> out; const int bpb = beatsPerBar (e);
        // the song's sixteenths land on the project's: the offset is rounded to a sixteenth (alignStems makes it exact)
        const double shift = std::round (beatOf (e, s.projectSec (0)) * 4) / 4;
        for (auto n : in) { n.beat += shift; if (n.beat < 0) continue; const int b = (int) (n.beat / bpb) + 1; if ((fromBar > 0 && b < fromBar) || (toBar > 0 && b > toBar)) continue; out.push_back (n); }
        return out;
    }
    inline var toVar (const std::vector<S::Note>& notes, int transpose)
    {
        Array<var> a; for (auto& n : notes) a.add (Array<var> { jlimit (0, 127, n.pitch + transpose), n.beat, n.len, n.vel }); return a;
    }
    // compact, bar by bar: "17: C2@0 .45v90, ..."
    inline String notesText (te::Edit& e, const std::vector<S::Note>& notes, const String& name)
    {
        String o; o << "\"" << name << "\" bar by bar - note@beat in the bar:length*velocity\n"; const int bpb = beatsPerBar (e); int bar = -1, shown = 0;
        auto num = [] (double v) { return String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); };
        for (auto& n : notes) { const int b = (int) (n.beat / bpb); if (b != bar) { o << (bar < 0 ? "" : "\n") << b + 1 << ": "; bar = b; } if (++shown > 1500) { o << "... (ask for fewer bars)"; break; } o << MidiMessage::getMidiNoteName (n.pitch, true, true, 4) << "@" << num (n.beat - b * bpb) << ":" << num (n.len) << "*" << n.vel << " "; }
        return o + "\n";
    }
    // the MIDI on a track in the song's own beats (for the check)
    inline std::vector<S::Note> notesOfTrack (te::Edit& e, te::Track& t, const Store& s)
    {
        std::vector<S::Note> out; auto* ct = dynamic_cast<te::ClipTrack*> (&t); if (ct == nullptr) return out; const double shift = std::round (beatOf (e, s.projectSec (0)) * 4) / 4;
        for (auto* c : ct->getClips()) if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            for (auto& n : TrackHelpers::heardNotes (*mc)) out.push_back ({ n.pitch, n.beat - shift, n.length, n.velocity, 1 });      // (2026-12-26, main-15: with the passes of a loop)
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.beat < b.beat; }); return out;
    }

    //==========================================================================
    // the sound of a library file, mono 48000 Hz
    inline std::vector<float> sample48 (const File& f, AudioFormatManager& fm, double seconds)
    {
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f)); if (r == nullptr || r->sampleRate <= 0) return {};
        const int n = (int) jmin (r->lengthInSamples, (int64) (seconds * r->sampleRate)); if (n < 64) return {}; AudioBuffer<float> a ((int) jmax (1u, r->numChannels), n + 256); a.clear(); r->read (&a, 0, n, 0, true, true);
        for (int c = 1; c < a.getNumChannels(); ++c) a.addFrom (0, 0, a, c, 0, n); a.applyGain (1.0f / (float) a.getNumChannels()); const double q = r->sampleRate / 48000.0;
        if (std::abs (q - 1) < 1e-9) return { a.getReadPointer (0), a.getReadPointer (0) + n };
        std::vector<float> o ((size_t) ((double) n / q)); WindowedSincInterpolator i; i.process (q, a.getReadPointer (0), o.data(), (int) o.size(), a.getNumSamples(), 0); return o;
    }

    struct Pick { File file; float dist = 0; double midi = 60, gainDb = 0; };
    struct PickJob { std::vector<S::Note> notes; double sp = 0.5, seconds = 8; std::vector<float> stem48; bool bass = false; String words, role; int want = 6; };

    // the library's single notes that fit the role, each played with the part and set beside the stem; nearest first
    inline std::vector<Pick> pickSounds (const PickJob& j)
    {
        const auto ref = S::look (j.stem48); double rs = 0; for (auto v : j.stem48) rs += v * v; const double refDb = 10 * std::log10 (rs / jmax (1.0, (double) j.stem48.size()) + 1e-12);
        std::vector<double> ps; for (auto& n : j.notes) ps.push_back (n.pitch); std::sort (ps.begin(), ps.end()); const double mid = ps.empty() ? 60 : ps[ps.size() / 2];
        const auto ask = BrowserIndex::queryWords (j.words); StringArray roles;
        if (j.bass) roles = { "bass", "808", "sub", "reese" }; else roles = { "pluck", "synth", "stab", "key", "piano", "guitar", "string", "pad", "lead", "brass", "organ", "rhodes", "note", "mallet", "flute", "sax", "choir" };
        std::vector<std::pair<int, File>> named;
        for (auto& en : BrowserIndex::Index::get().snapshot())
        {
            if (en.midi) continue; const auto h = " " + en.hay.replaceCharacter ('|', ' ') + " "; if (h.contains (" loop") || h.contains (" chord") || h.contains (" kick") || h.contains (" snare") || h.contains (" clap") || h.contains (" hat") || h.contains ("cymbal") || h.contains (" fill") || h.contains (" vocal") || h.contains (" vox") || h.contains (" riser") || h.contains (" rise") || h.contains (" impact") || h.contains (" fx") || h.contains (" perc") || h.contains (" tom ") || h.contains (" song") || h.contains (" demo") || h.contains (" stem") || en.size > 12000000) continue;
            int sc = 0; bool isRole = false; for (auto& r : roles) if (h.contains (r)) { isRole = true; sc += 10; break; } if (! isRole) continue; if (! j.bass && h.contains ("bass")) continue;
            for (auto& w : ask) if (w.isNotEmpty() && h.contains (" " + w)) sc += 25; if (j.role.isNotEmpty() && h.contains (j.role)) sc += 15; if (h.contains (" shot")) sc += 8; if (h.contains (" note")) sc += 6; if (MaxSamp::rootInName (en.file.getFileNameWithoutExtension()) >= 0) sc += 6;      // (2026-12-26, c10-20: only when there is one)
            named.push_back ({ sc * 1000 + (int) (std::abs (en.file.hashCode64()) % 1000), en.file });          // equals in a mixed order, not one folder only
        }
        std::sort (named.begin(), named.end(), [] (auto& a, auto& b) { return a.first > b.first; }); if (named.size() > 260) named.resize (260);
        std::vector<Pick> out; CriticalSection lock; std::atomic<size_t> next { 0 }; std::vector<std::thread> th;
        for (int k = 0; k < jlimit (1, 6, SystemStats::getNumPhysicalCpus() - 1); ++k) th.emplace_back ([&]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            for (;;)
            {
                const size_t i = next++; if (i >= named.size() || stop()) return; progress() = 0.1f + 0.9f * (float) i / (float) named.size();
                const auto z = S::shot (sample48 (named[i].second, fm, 6.0)); if (! z.ok || z.attack > 0.12 || z.length < 0.10 || (j.bass ? z.midi > 55 : z.midi < 40)) continue;
                const double far = std::abs (z.midi - mid); if (far > 26) continue; const auto y = S::playPart (z, j.notes, j.sp, j.seconds); double q = 0; for (auto v : y) q += v * v; if (q < 1e-9) continue;
                const float d = S::lookDistance (S::look (y), ref) + (float) (jmax (0.0, far - 9) * 0.35) - (named[i].first >= 35000 ? 1.0f : 0.0f);      // what was asked for by name counts a little
                const ScopedLock sl (lock); out.push_back ({ named[i].second, d, z.midi, refDb - 10 * std::log10 (q / (double) y.size() + 1e-12) });
            }
        });
        for (auto& t : th) t.join(); std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.dist < b.dist; }); if ((int) out.size() > j.want) out.resize ((size_t) j.want); return out;
    }

    // the part's fullest four bars, notes from 0
    inline void fourBars (const Store& s, const S::Part& p, PickJob& j, double& fromSec)
    {
        int best = 0; double bv = -1e9; for (int b = 0; b + 4 <= s.song.bars; ++b) { int c = 0; for (auto& n : p.notes) c += n.beat >= b * 4 && n.beat < (b + 4) * 4; if (c < 4) continue; double lv = 0; for (auto& nm : p.stems) if (auto it = s.song.level.find (nm); it != s.song.level.end()) for (int k = 0; k < 4; ++k) lv += it->second[(size_t) (b + k)]; if (lv > bv) { bv = lv; best = b; } }
        for (auto n : p.notes) if (n.beat >= best * 4 && n.beat < (best + 4) * 4) { n.beat -= best * 4; j.notes.push_back (n); } j.sp = 60 / s.song.bpm; j.seconds = 16 * j.sp; fromSec = s.song.sec (best * 4);
    }

    // the picked sound on a track, as a Max Sampler (chromatic, its real pitch, a soft release)
    // (2026-12-26, tools-18) it takes the place of the track's instrument: two played at once. replaced: what was there
    inline bool putSound (te::Edit& e, te::AudioTrack& t, const Pick& p, String* replaced = nullptr)
    {
        for (int i = t.pluginList.size(); --i >= 0;) if (auto* x = t.pluginList[i]; x != nullptr && x->state.hasProperty ("maxPicked")) x->deleteFromParent();
        if (auto old = TrackHelpers::findInstrument (&t); old != nullptr && replaced != nullptr) *replaced = old->getName();
        auto pl = e.getPluginCache().createNewPlugin (MaxSamplerPlugin::xmlTypeName, {}); auto* ms = dynamic_cast<MaxSamplerPlugin*> (pl.get()); if (ms == nullptr) return false;
        TrackHelpers::insertAtSlot (e, &t, pl, 1); ms->setSoundFile (0, p.file); const int root = roundToInt (p.midi);
        ms->setValue (0, "root", root); ms->setValue (0, "fine", (float) ((root - p.midi) * 100.0)); ms->setValue (0, "release", 90.0f); ms->setValue (0, "gain", (float) jlimit (-24.0, 12.0, p.gainDb));
        ms->voicesV = 16; ms->state.setProperty ("maxPicked", p.file.getFullPathName(), e.getUndoManager().isPerformingUndoRedo() ? nullptr : &e.getUndoManager()); return true;
    }

    //==========================================================================
    // the kick: sub + punch + click from three of the library's kicks, tuned to the key; a WAV in Samples / Max AI
    // avoid: files not to use again (another choice); used: the three that were taken
    inline File makeKick (const String& style, int root, double bpm, String& what, const StringArray& avoid = {}, StringArray* used = nullptr)
    {
        const auto words = BrowserIndex::queryWords ("kick"), sw = BrowserIndex::queryWords (style); std::vector<std::pair<int, File>> named;
        for (auto& en : BrowserIndex::Index::get().snapshot())
        {
            if (en.midi || en.size > 4000000) continue; int sc = BrowserIndex::score (en, words); if (sc <= 0 || avoid.contains (en.file.getFullPathName()) || en.name.startsWith ("kick layered") || en.hay.contains ("loop") || en.hay.contains ("fill") || en.hay.contains ("top")) continue;
            for (auto& w : sw) if (w.isNotEmpty() && en.hay.contains (w)) sc += 15; named.push_back ({ sc * 1000 + (int) (std::abs (en.file.hashCode64()) % 1000), en.file });
        }
        std::sort (named.begin(), named.end(), [] (auto& a, auto& b) { return a.first > b.first; }); if (named.size() > 220) named.resize (220); if (named.size() < 3) return {};
        std::vector<std::vector<float>> x (named.size()); std::vector<S::KickInfo> k (named.size()); std::atomic<size_t> next { 0 }; std::vector<std::thread> th;
        for (int q = 0; q < jlimit (1, 6, SystemStats::getNumPhysicalCpus() - 1); ++q) th.emplace_back ([&] { AudioFormatManager fm; fm.registerBasicFormats(); for (;;) { const size_t i = next++; if (i >= named.size() || stop()) return; x[i] = sample48 (named[i].second, fm, 1.0); k[i] = S::kickInfo (x[i]); } });
        for (auto& t : th) t.join(); const auto p = S::pickKick (k, root, bpm); if (p.sub < 0 || p.punch < 0 || p.click < 0) return {};
        const auto y = S::tunedKick (x[(size_t) p.sub], x[(size_t) p.punch], x[(size_t) p.click], k[(size_t) p.sub].f0, p.target, bpm); if (y.empty()) return {}; auto dir = Settings::samplesDir().getChildFile ("Max AI"); dir.createDirectory();
        const auto f = dir.getNonexistentChildFile ("Kick layered " + String (S::noteName (root)) + " " + String (roundToInt (bpm)), ".wav"); std::unique_ptr<OutputStream> os (f.createOutputStream()); if (os == nullptr) return {};
        WavAudioFormat wf; auto w = wf.createWriterFor (os, AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24)); if (w == nullptr) return {};
        AudioBuffer<float> b (1, (int) y.size()); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, y[(size_t) i] * 0.9f); w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); w.reset();
        if (used != nullptr) for (int i : { p.sub, p.punch, p.click }) used->add (named[(size_t) i].second.getFullPathName());
        what = "sub " + named[(size_t) p.sub].second.getFileNameWithoutExtension() + " (" + String (roundToInt (k[(size_t) p.sub].f0)) + " -> " + String (roundToInt (p.target)) + " Hz) + punch " + named[(size_t) p.punch].second.getFileNameWithoutExtension() + " + click " + named[(size_t) p.click].second.getFileNameWithoutExtension(); return f;
    }
}
