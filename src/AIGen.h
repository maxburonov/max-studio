#pragma once
// included from Main.cpp (after AI.h, ChordTrack.h, Session.h, Project.h)

//==============================================================================
// Max Studio AI, part 2: making MIDI.
//  beat   : a drum beat in a style, written into the Step Rack's current pattern
//           (the old one is kept as "<name> (before AI)"), different every time
//  chords : a chord progression in the project key, on the chord track + a MIDI part
//  bass   : a bass / 808 line that follows the chords; the 808 also follows the kick
namespace AI::Gen
{
    //==========================================================================
    // the project key ("Cm", "F#", "Bb"...): root 0..11 + minor
    struct Key { int root = 0; bool minor = true; bool fromProject = false; };

    inline Key projectKey (te::Edit& e)
    {
        Key k;
        auto s = e.state.getProperty ("maxKey").toString().trim();
        if (s.isEmpty()) return k;                    // C minor when nothing is set
        auto rootLen = s.length() > 1 && (s[1] == '#' || s[1] == 'b') ? 2 : 1;
        auto notes = Chords::notesOf (s.substring (0, rootLen));
        if (notes.isEmpty()) return k;
        k.root = notes[0] % 12;
        k.minor = s.substring (rootLen).startsWithIgnoreCase ("m") && ! s.substring (rootLen).startsWith ("maj");
        k.fromProject = true;
        return k;
    }

    inline String keyText (const Key& k) { return String (Chords::noteNames[k.root]) + (k.minor ? "m" : ""); }

    // where to write: the cycle when it is on, otherwise 8 bars from the bar the playhead is in
    inline std::pair<double, double> targetBeats (te::Edit& e, int defaultBars = 8)
    {
        auto& tr = e.getTransport();
        auto& ts = e.tempoSequence;
        if (tr.looping.get())
        {
            auto lr = tr.getLoopRange();
            auto a = ts.toBeats (lr.getStart()).inBeats(), b = ts.toBeats (lr.getEnd()).inBeats();
            if (b - a >= 1.0) return { std::round (a), std::round (b) };
        }
        auto bpb = (double) ts.getTimeSigAt (tr.getPosition()).numerator.get();
        const auto start = Tools::barAt (ts, tr.getPosition()).start;      // (2026-12-26, c1-2: also after a change of time signature)
        return { start, start + defaultBars * bpb };
    }

    //==========================================================================
    // chord progressions (scale degrees, 0 = I) that work in pop / hip-hop / R&B
    inline Array<int> pickProgression (bool minor, Random& rnd)
    {
        static const int major[][4] = { { 0, 4, 5, 3 }, { 0, 5, 3, 4 }, { 5, 3, 0, 4 }, { 0, 3, 5, 4 }, { 1, 4, 0, 0 }, { 0, 2, 3, 4 }, { 3, 4, 2, 5 } };
        static const int minorP[][4] = { { 0, 5, 2, 6 }, { 0, 3, 5, 4 }, { 0, 6, 5, 6 }, { 0, 3, 4, 0 }, { 5, 6, 0, 0 }, { 0, 5, 3, 4 }, { 0, 2, 6, 5 } };
        Array<int> out;
        if (minor) { auto& p = minorP[rnd.nextInt (7)]; for (auto d : p) out.add (d); }
        else       { auto& p = major[rnd.nextInt (7)];  for (auto d : p) out.add (d); }
        return out;
    }

    inline const int* scaleOf (bool minor)
    {
        static const int maj[] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[] = { 0, 2, 3, 5, 7, 8, 10 };
        return minor ? mnr : maj;
    }

    // the triad on a scale degree, as pitch classes relative to C, and its name
    inline std::pair<Array<int>, String> triad (const Key& k, int degree)
    {
        auto sc = scaleOf (k.minor);
        Array<int> pcs;
        for (int i : { 0, 2, 4 })
        {
            auto d = degree + i;
            pcs.add ((k.root + sc[d % 7] + 12 * (d / 7)) % 12);
        }
        auto third = (pcs[1] - pcs[0] + 12) % 12, fifth = (pcs[2] - pcs[0] + 12) % 12;
        String q = third == 3 ? (fifth == 6 ? "dim" : "m") : "";
        return { pcs, String (Chords::noteNames[pcs[0]]) + q };
    }

    // writes a progression (one chord per bar) to the chord track for the range; returns a summary
    inline String chordProgression (te::Edit& edit, double fromBeat, double toBeat, Random& rnd)
    {
        auto k = projectKey (edit);
        auto prog = pickProgression (k.minor, rnd);
        auto bpb = (double) edit.tempoSequence.getTimeSigAt (te::TimePosition()).numerator.get();
        // replace the chords already in the range
        if (auto l = Chords::list (edit, false); l.isValid())
            for (int i = l.getNumChildren(); --i >= 0;)
            {
                auto b = (double) l.getChild (i)[Chords::beatID];
                if (b >= fromBeat - 1.0e-6 && b < toBeat - 1.0e-6) l.removeChild (i, &edit.getUndoManager());
            }
        StringArray names;
        int i = 0;
        for (double b = fromBeat; b < toBeat - 1.0e-6; b += bpb, ++i)
        {
            auto [pcs, name] = triad (k, prog[i % prog.size()]);
            Chords::add (edit, b, jmin (bpb, toBeat - b), name);
            if (i < 4) names.add (name);
        }
        return names.joinIntoString (" - ") + "  (key " + keyText (k) + (k.fromProject ? String() : String (": no project key was set, so C minor was used")) + ")";
    }

    // the chord (pitch classes) sounding at a beat, from the chord track
    inline Array<int> chordAt (te::Edit& edit, double beat, String* nameOut = nullptr)
    {
        auto l = Chords::list (edit, false);
        if (! l.isValid()) return {};
        ValueTree best;
        for (auto c : l)
            if ((double) c[Chords::beatID] <= beat + 1.0e-6 && (! best.isValid() || (double) c[Chords::beatID] > (double) best[Chords::beatID]))
                best = c;
        if (! best.isValid()) return {};
        if (nameOut) *nameOut = best[Chords::nameID].toString();
        auto n = Chords::notesOf (best[Chords::nameID].toString());
        for (auto& x : n) x %= 12;
        return n;
    }

    // a MIDI clip on the track over the beats (replaces nothing; a new clip on top)
    inline te::MidiClip* newClip (te::AudioTrack& t, double fromBeat, double toBeat, const String& name)
    {
        auto& ts = t.edit.tempoSequence;
        auto mc = t.insertMIDIClip (name, { ts.toTime (te::BeatPosition::fromBeats (fromBeat)), ts.toTime (te::BeatPosition::fromBeats (toBeat)) }, nullptr);
        if (mc != nullptr) mc->setColour (TrackHelpers::colourOf (t));
        return mc.get();
    }

    // chords as a played part: voice-led triads around middle C, one per chord, slight humanising
    inline int chordsToPart (te::AudioTrack& t, double fromBeat, double toBeat, Random& rnd)
    {
        auto& edit = t.edit;
        auto l = Chords::list (edit, false);
        if (! l.isValid()) return 0;
        auto mc = newClip (t, fromBeat, toBeat, "AI Chords");
        if (mc == nullptr) return 0;
        Array<int> prev { 60, 64, 67 };
        int n = 0;
        for (auto c : l)
        {
            auto b = (double) c[Chords::beatID], len = (double) c[Chords::lenID];
            if (b < fromBeat - 1.0e-6 || b >= toBeat) continue;
            auto pcs = Chords::notesOf (c[Chords::nameID].toString());
            // each chord tone goes to the octave nearest the previous chord (smooth voice leading)
            Array<int> voiced;
            for (auto pc : pcs)
            {
                int bestN = 60, bestD = 99;
                for (int oct = 48; oct <= 72; oct += 12)
                    for (auto p : prev)
                        if (auto cand = oct + pc % 12; std::abs (cand - p) < bestD) { bestD = std::abs (cand - p); bestN = cand; }
                voiced.add (bestN);
            }
            for (auto p : voiced)
                mc->getSequence().addNote (p, te::BeatPosition::fromBeats (b - fromBeat + rnd.nextFloat() * 0.02),
                                           te::BeatDuration::fromBeats (jmin (len, toBeat - b) - 0.05), 80 + rnd.nextInt (20), 0, nullptr);
            prev = voiced;
            ++n;
        }
        return n;
    }

    //==========================================================================
    // drum styles: one bar per string, 16 steps. x = hit, o = soft hit, ? = sometimes, r = hat roll (16ths with a ramp)
    struct Style
    {
        const char* name; int bpm;
        const char* kick[2]; const char* snare[2]; const char* clap[2]; const char* hat[2]; const char* openHat[2]; const char* perc[2];
    };

    inline const std::vector<Style>& styles()
    {
        static const std::vector<Style> s {
            { "Trap", 140,
              { "x......x..x.....", "x.....x...x..?.?" }, { "........x.......", "........x......?" }, { "........x.......", "........x......." },
              { "x.x.x.x.x.x.r.x.", "x.x.r.x.x.x.rrrr" }, { "......?.........", "..............?." }, { "...?.......?....", ".......?........" } },
            { "Boom Bap", 90,
              { "x.......x.x.....", "x......x..x...?." }, { "....x.......x...", "....x.......x..?" }, { "....x.......x...", "....x.......x..." },
              { "x.o.x.o.x.o.x.o.", "x.o.x.o.x.o.x.oo" }, { "..............?.", "......?........." }, { "......?.........", "..?.........?..." } },
            { "House", 124,
              { "x...x...x...x...", "x...x...x...x..?" }, { "....x.......x...", "....x.......x..." }, { "....x.......x...", "....x.......x..." },
              { "o.o.o.o.o.o.o.o.", "o.o.o.o.o.o.o.oo" }, { "..x...x...x...x.", "..x...x...x...x." }, { "...?..?....?..?.", "..?...?...?....?" } },
            { "Pop", 110,
              { "x.......x.?.....", "x.......x.?...?." }, { "....x.......x...", "....x.......x.?." }, { "....x.......x...", "....x.......x..." },
              { "x.x.x.x.x.x.x.x.", "x.x.x.x.x.x.x.xx" }, { "..............?.", "..............x." }, { "....?.......?...", "................" } },
            { "Reggaeton", 95,
              { "x...x...x...x...", "x...x...x...x..." }, { "...x..x....x..x.", "...x..x....x..x." }, { "...x..x....x..x.", "...x..x....x..x." },
              { "x.x.x.x.x.x.x.x.", "x.x.x.x.x.x.x.x." }, { "................", "..............?." }, { "..?...?...?...?.", "..?.....?.....?." } },
            { "Afrobeats", 105,
              { "x.....x...x.....", "x.....x...x...?." }, { "......x.......x.", "......x.......x." }, { "....?.......?...", "................" },
              { "x.xxx.xxx.xxx.xx", "x.xxx.xxx.xxx.xx" }, { "..?.......?.....", "..?.......?....." }, { "..x..x....x..x..", "..x..x....x..x.." } } };
        return s;
    }

    // which drum each Step Rack channel is, from its name / icon
    inline String drumRole (te::Track& t)
    {
        auto n = t.getName().toLowerCase();
        if (n.contains ("open") || n.contains (" oh") || n.startsWith ("oh")) return "openHat";
        auto k = AI::kindFromName (t.getName());
        if (k.isEmpty()) k = t.state.getProperty (IDs::trackIcon).toString();
        if (k == "kick" || k == "snare" || k == "clap" || k == "perc") return k;
        if (k == "hihat") return "hat";
        if (n.contains ("rim") || n.contains ("shaker") || n.contains ("tom")) return "perc";
        return {};
    }

    // writes a beat into the current pattern (kept a copy first); returns a summary
    inline String drumBeat (PatternModel& pm, int styleIndex, Random& rnd)
    {
        auto& st = styles()[(size_t) jlimit (0, (int) styles().size() - 1, styleIndex)];
        // (2026-12-26, tools-11) every change is in the undo step; nothing is touched when there is no channel to write to
        auto* um = &pm.edit.getUndoManager();
        bool any = false; for (auto t : pm.getChannelTracks()) any |= drumRole (*t).isNotEmpty();
        if (! any) return "AI beat: no Kick / Snare / Hat channels in the Step Rack (name them, or add samples)";
        auto pat = pm.getSelected();
        if (! pat.isValid()) pat = pm.addPattern ("Beat A", 32, um);
        auto id = pat[IDs::patternId].toString();
        // keep the old beat
        {
            auto copy = pm.clonePattern (pat, um);
            copy.setProperty (IDs::name, pat[IDs::name].toString() + " (before AI)", um);
            pm.select (id);
        }
        int len = jmax (32, (int) pat[IDs::lengthSteps]);
        if (len != (int) pat[IDs::lengthSteps]) pm.setLength (pat, len, um);      // (2026-12-26, app3-9: with its clips)
        pat.setProperty (IDs::swing, st.bpm < 100 ? 0.12 : 0.0, um);      // a little swing for the slow grooves
        StringArray missing { "kick", "snare / clap", "hat" };
        for (auto t : pm.getChannelTracks())
        {
            auto role = drumRole (*t);
            const char* const* rows = role == "kick" ? st.kick : role == "snare" ? st.snare : role == "clap" ? st.clap
                                    : role == "hat" ? st.hat : role == "openHat" ? st.openHat : role == "perc" ? st.perc : nullptr;
            if (rows == nullptr) continue;
            if (role == "kick") missing.removeString ("kick");
            if (role == "snare" || role == "clap") missing.removeString ("snare / clap");
            if (role == "hat") missing.removeString ("hat");
            for (int s = 0; s < len; ++s)
            {
                auto bar = (s / 16) % 2;
                auto ch = rows[bar][s % 16];
                int v = 0;
                switch (ch)
                {
                    case 'x': v = 100 + rnd.nextInt (20); break;
                    case 'o': v = 60 + rnd.nextInt (15); break;
                    case '?': v = rnd.nextFloat() < 0.5f ? 70 + rnd.nextInt (30) : 0; break;
                    case 'r': v = 55 + (s % 4) * 15 + rnd.nextInt (8); break;      // a roll climbs up to the next beat
                    default: v = 0;
                }
                // the last bar of a 4-bar pattern gets a small fill on the snare
                if (role == "snare" && len >= 64 && s >= len - 4 && rnd.nextFloat() < 0.6f) v = 70 + (s - (len - 4)) * 12;
                pm.setStepNoRegen (pat, t->itemID, s, jlimit (0, 127, v), um);
            }
        }
        pm.regenerate (pat);
        String msg = "AI beat: " + String (st.name) + " (" + String (st.bpm) + " BPM feel) into " + pat[IDs::name].toString()
                   + ", the old one is kept as \"" + pat[IDs::name].toString() + " (before AI)\"";
        if (! missing.isEmpty()) msg << ". No channel for: " << missing.joinIntoString (", ");
        return msg;
    }

    //==========================================================================
    // bass: roots of the chord track. style 0 = 808 (on the kick steps, long notes), 1 = 8ths, 2 = root & fifth
    inline String bassLine (te::AudioTrack& t, PatternModel& pm, double fromBeat, double toBeat, int style, Random& rnd)
    {
        auto& edit = t.edit;
        if (! Chords::list (edit, false).isValid() || Chords::list (edit, false).getNumChildren() == 0)
            chordProgression (edit, fromBeat, toBeat, rnd);
        auto mc = newClip (t, fromBeat, toBeat, style == 0 ? "AI 808" : "AI Bass");
        if (mc == nullptr) return "AI bass: could not add a clip";
        auto& seq = mc->getSequence();
        auto rootAt = [&] (double b, int base)
        {
            auto ch = chordAt (edit, b);
            auto pc = ch.isEmpty() ? projectKey (edit).root : ch[0];
            return base + pc;                       // base = the C of the octave
        };
        int notes = 0;
        if (style == 0)
        {
            // hits where the kick plays in the current pattern (or a trap kick when there is none)
            std::vector<double> hits;
            auto pat = pm.getSelected();
            for (auto ct : pm.getChannelTracks())
                if (drumRole (*ct) == "kick" && pat.isValid())
                {
                    int len = (int) pat[IDs::lengthSteps];
                    for (double bar = fromBeat; bar < toBeat; bar += len * PatternModel::stepBeats (pat))
                        for (int s = 0; s < len; ++s)
                            if (PatternModel::getStep (pat, ct->itemID, s) > 0) hits.push_back (bar + s * PatternModel::stepBeats (pat));
                    break;
                }
            if (hits.empty())
                for (double b = fromBeat; b < toBeat; b += 4.0)
                    for (double o : { 0.0, 1.75, 2.5 }) hits.push_back (b + o);
            std::sort (hits.begin(), hits.end());
            for (size_t i = 0; i < hits.size(); ++i)
            {
                auto b = hits[i];
                if (b >= toBeat) break;
                auto next = i + 1 < hits.size() ? jmin (hits[i + 1], toBeat) : toBeat;
                auto p = rootAt (b, 24);
                if (p < 28) p += 12;                // keep the 808 between E1 and D#2 (where it hits hardest)
                seq.addNote (p, te::BeatPosition::fromBeats (b - fromBeat), te::BeatDuration::fromBeats (jmax (0.2, next - b - 0.02)), 110, 0, nullptr);
                ++notes;
            }
            return "AI 808: " + String (notes) + " notes on the kick, following the chords";
        }
        for (double b = fromBeat; b < toBeat - 1.0e-6; b += style == 1 ? 0.5 : 1.0)
        {
            auto p = rootAt (b, 36);
            if (style == 2 && std::fmod (b - fromBeat, 2.0) >= 1.0) p += 7;
            if (style == 1 && rnd.nextFloat() < 0.12f) p += 12;            // an octave jump now and then
            auto vel = (std::fmod (b, 1.0) < 0.01 ? 100 : 78) + rnd.nextInt (10);
            seq.addNote (p, te::BeatPosition::fromBeats (b - fromBeat), te::BeatDuration::fromBeats (style == 1 ? 0.42 : 0.9), vel, 0, nullptr);
            ++notes;
        }
        return "AI bass: " + String (notes) + " notes following the chords";
    }

    //==========================================================================
    // melody: a 2-bar rhythm motif, chord tones on the strong beats, scale steps in between, between C4 and C6;
    // the second half answers the first (the same rhythm, new notes) and the phrase ends on the root
    inline String melody (te::AudioTrack& t, double fromBeat, double toBeat, Random& rnd)
    {
        auto& edit = t.edit;
        if (! Chords::list (edit, false).isValid() || Chords::list (edit, false).getNumChildren() == 0)
            chordProgression (edit, fromBeat, toBeat, rnd);
        auto k = projectKey (edit);
        auto sc = scaleOf (k.minor);
        // the scale as MIDI notes from C4 to C6
        std::vector<int> scale;
        for (int n = 60; n <= 84; ++n)
            for (int d = 0; d < 7; ++d) if ((n - k.root - sc[d]) % 12 == 0) { scale.push_back (n); break; }
        // rhythm motifs over 2 bars (beats; negative = rest)
        static const std::vector<std::vector<double>> motifs {
            { 1, 0.5, 0.5, 1, 1,   1.5, 0.5, -1, 1 },
            { 0.5, 0.5, 1, -0.5, 0.5, 1,   2, 1, -1 },
            { 0.75, 0.75, 0.5, 1, 1,   0.75, 0.75, 0.5, 2 },
            { -0.5, 0.5, 0.5, 0.5, 1, 1,   -0.5, 0.5, 0.5, 0.5, 2 },
            { 1.5, 0.5, 1, 1,   1, 1, 2 } };
        auto& motif = motifs[(size_t) rnd.nextInt ((int) motifs.size())];
        auto mc = newClip (t, fromBeat, toBeat, "AI Melody");
        if (mc == nullptr) return "AI melody: could not add a clip";
        auto nearestIndex = [&] (int pitch) { int best = 0; for (int i = 0; i < (int) scale.size(); ++i) if (std::abs (scale[(size_t) i] - pitch) < std::abs (scale[(size_t) best] - pitch)) best = i; return best; };
        int idx = nearestIndex (67), notes = 0;
        double b = fromBeat;
        int phrase = 0;
        while (b < toBeat - 1.0e-6)
        {
            double inMotif = 0;
            for (auto len : motif)
            {
                auto dur = std::abs (len);
                if (b >= toBeat - 1.0e-6) break;
                if (len > 0)
                {
                    bool strong = std::fmod (b - fromBeat, 1.0) < 0.01;
                    auto chord = chordAt (edit, b);
                    if (strong && ! chord.isEmpty())
                    {
                        // jump to the nearest chord tone
                        int best = idx, bestD = 99;
                        for (int i = jmax (0, idx - 4); i <= jmin ((int) scale.size() - 1, idx + 4); ++i)
                            if (chord.contains (scale[(size_t) i] % 12) && std::abs (i - idx) < bestD) { bestD = std::abs (i - idx); best = i; }
                        idx = best;
                    }
                    else
                    {
                        // a step (sometimes a skip), drifting back towards the middle
                        int step = rnd.nextFloat() < 0.75f ? (rnd.nextBool() ? 1 : -1) : (rnd.nextBool() ? 2 : -2);
                        if (idx > (int) scale.size() * 3 / 4) step = -std::abs (step);
                        if (idx < (int) scale.size() / 4) step = std::abs (step);
                        idx = jlimit (0, (int) scale.size() - 1, idx + step);
                    }
                    auto last = b + dur >= toBeat - 1.0e-6;
                    if (last)
                    {
                        auto root = (int) k.root;
                        auto ch = chordAt (edit, b);
                        if (! ch.isEmpty()) root = ch[0];
                        for (int i = 0; i < (int) scale.size(); ++i) if (scale[(size_t) i] % 12 == root && std::abs (i - idx) <= 4) { idx = i; break; }
                    }
                    auto vel = (strong ? 100 : 82) + rnd.nextInt (12) - (phrase % 2) * 6;
                    mc->getSequence().addNote (scale[(size_t) idx], te::BeatPosition::fromBeats (b - fromBeat),
                                               te::BeatDuration::fromBeats (jmax (0.1, jmin (dur, toBeat - b) * 0.9)), jlimit (40, 127, vel), 0, nullptr);
                    ++notes;
                }
                b += dur; inMotif += dur;
            }
            ++phrase;
        }
        return "AI melody: " + String (notes) + " notes in " + keyText (k) + ", following the chords";
    }
}

//==============================================================================
// Max Studio AI, part 3: song structure on the Arranger track
//  template : a ready song form for a style (Pop, Hip-hop, EDM, R&B, Short / TikTok)
//  detect   : reads what plays where in the project and marks Intro / Verse / Chorus / Bridge / Outro
namespace AI::Song
{
    struct Part { const char* name; int bars; };
    struct Form { const char* name; std::vector<Part> parts; };

    inline const std::vector<Form>& forms()
    {
        static const std::vector<Form> f {
            { "Pop",          { { "Intro", 4 }, { "Verse", 8 }, { "Pre-Chorus", 4 }, { "Chorus", 8 }, { "Verse", 8 }, { "Pre-Chorus", 4 }, { "Chorus", 8 }, { "Bridge", 8 }, { "Chorus", 8 }, { "Outro", 4 } } },
            { "Hip-hop",      { { "Intro", 4 }, { "Hook", 8 }, { "Verse", 16 }, { "Hook", 8 }, { "Verse", 16 }, { "Hook", 8 }, { "Outro", 4 } } },
            { "EDM",          { { "Intro", 16 }, { "Build", 8 }, { "Drop", 16 }, { "Break", 16 }, { "Build", 8 }, { "Drop", 16 }, { "Outro", 16 } } },
            { "R&B",          { { "Intro", 4 }, { "Verse", 8 }, { "Chorus", 8 }, { "Verse", 8 }, { "Chorus", 8 }, { "Bridge", 4 }, { "Chorus", 8 }, { "Outro", 4 } } },
            { "Short / TikTok", { { "Hook", 4 }, { "Verse", 8 }, { "Hook", 8 } } } };
        return f;
    }

    inline double beatsPerBar (te::Edit& e) { return (double) e.tempoSequence.getTimeSigAt (te::TimePosition()).numerator.get(); }

    // puts the form after the last section (or at the start); returns a summary
    inline String applyForm (te::Edit& edit, int index)
    {
        auto& f = forms()[(size_t) jlimit (0, (int) forms().size() - 1, index)];
        auto bpb = beatsPerBar (edit);
        double at = 0;
        if (auto l = Arranger::list (edit, false); l.isValid())
            for (auto s : l) at = jmax (at, (double) s[Arranger::startID] + (double) s[Arranger::lenID]);
        int bars = 0;
        for (auto& p : f.parts) { Arranger::add (edit, at, p.bars * bpb, p.name); at += p.bars * bpb; bars += p.bars; }
        auto secs = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (at)).inSeconds();
        return "AI song form: " + String (f.name) + ", " + String ((int) f.parts.size()) + " parts, " + String (bars) + " bars ("
             + String::formatted ("%d:%02d", (int) secs / 60, (int) secs % 60) + " at this tempo)";
    }

    // which of the tracks play in each bar (MIDI: only bars where notes really sound)
    inline std::vector<std::vector<bool>> activity (te::Edit& edit, const Array<te::AudioTrack*>& tracks, int bars)
    {
        auto bpb = beatsPerBar (edit);
        auto& ts = edit.tempoSequence;
        std::vector<std::vector<bool>> on ((size_t) jmax (0, bars), std::vector<bool> ((size_t) tracks.size(), false));
        for (int ti = 0; ti < tracks.size(); ++ti)
            for (auto c : tracks[ti]->getClips())
            {
                if (c->isMuted()) continue;
                auto s = ts.toBeats (c->getPosition().getStart()).inBeats(), e = ts.toBeats (c->getPosition().getEnd()).inBeats();
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                {
                    for (auto& n : TrackHelpers::heardNotes (*mc))            // (2026-12-26, main-15: with the passes of a loop)
                    {
                        auto nb = n.beat;
                        if (nb < s - 1.0e-6 || nb >= e) continue;
                        auto bar = (int) std::floor (nb / bpb);
                        if (bar >= 0 && bar < bars) on[(size_t) bar][(size_t) ti] = true;
                    }
                }
                else
                    for (int bar = jmax (0, (int) std::floor (s / bpb)); bar < bars && bar * bpb < e - 1.0e-6; ++bar)
                        on[(size_t) bar][(size_t) ti] = true;
            }
        return on;
    }

    // what one bar of the song sounds like: loudness, harmony (chroma), low / mid / high balance, who plays
    struct Bar { float db = -100.0f; std::array<float, 12> chroma {}; float lo = 0, mid = 0, hi = 0; std::vector<bool> on; };

    // the song is rendered (mono, 22 kHz: instruments and plugins included) and measured bar by bar
    inline std::vector<Bar> listen (te::Edit& edit, const Array<te::AudioTrack*>& tracks, int bars)
    {
        auto bpb = beatsPerBar (edit);
        auto& ts = edit.tempoSequence;
        std::vector<Bar> out ((size_t) bars);
        auto act = activity (edit, tracks, bars);
        for (int b = 0; b < bars; ++b) out[(size_t) b].on = act[(size_t) b];

        auto endSec = ts.toTime (te::BeatPosition::fromBeats (bars * bpb)).inSeconds();
        auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxstudio_song_" + String (Random::getSystemRandom().nextInt (1 << 30)) + ".wav");
        te::Renderer::Parameters p (edit);
        p.destFile = tmp;
        p.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 16;
        p.sampleRateForAudio = 22050.0;
        p.mustRenderInMono = true;
        p.time = { te::TimePosition(), te::TimePosition::fromSeconds (endSec) };
        { juce::Array<te::Track*> all; for (auto t : tracks) all.add (t); p.tracksToDo = te::toBitSet (all); }
        p.usePlugins = true;
        p.useMasterPlugins = false;
        if (! te::Renderer::renderToFile ("Song structure", p).existsAsFile()) { tmp.deleteFile(); return {}; }       // (tools-43: stopped - nothing was heard)

        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (tmp));
        if (reader != nullptr)
        {
            const auto rate = reader->sampleRate;
            constexpr int order = 12, N = 1 << order;
            dsp::FFT fft (order);
            std::vector<float> window ((size_t) N), data ((size_t) N * 2);
            for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (N - 1));
            std::vector<int> pc ((size_t) N / 2, -1);
            for (int k = 1; k < N / 2; ++k)
            {
                auto f = k * rate / N;
                if (f >= 55.0 && f <= 2000.0) pc[(size_t) k] = ((int) std::round (69.0 + 12.0 * std::log2 (f / 440.0)) % 12 + 12) % 12;
            }
            AudioBuffer<float> buf (1, N);
            for (int b = 0; b < bars; ++b)
            {
                auto s0 = (int64) (ts.toTime (te::BeatPosition::fromBeats (b * bpb)).inSeconds() * rate);
                auto s1 = (int64) (ts.toTime (te::BeatPosition::fromBeats ((b + 1) * bpb)).inSeconds() * rate);
                double sq = 0; int64 n = 0;
                auto& bar = out[(size_t) b];
                for (int64 s = s0; s + N <= s1 + N / 2 && s + N <= reader->lengthInSamples; s += N / 2)
                {
                    reader->read (&buf, 0, N, s, true, false);
                    auto* d = buf.getReadPointer (0);
                    std::fill (data.begin(), data.end(), 0.0f);
                    for (int i = 0; i < N; ++i) { sq += (double) d[i] * d[i]; data[(size_t) i] = d[i] * window[(size_t) i]; }
                    n += N;
                    fft.performFrequencyOnlyForwardTransform (data.data());
                    for (int k = 1; k < N / 2; ++k)
                    {
                        auto e = data[(size_t) k] * data[(size_t) k];
                        auto f = k * rate / N;
                        (f < 250.0 ? bar.lo : f < 2000.0 ? bar.mid : bar.hi) += e;
                        if (pc[(size_t) k] >= 0) bar.chroma[(size_t) pc[(size_t) k]] += std::sqrt (data[(size_t) k]);
                    }
                }
                bar.db = n > 0 ? (float) (10.0 * std::log10 (sq / (double) n + 1.0e-12)) : -100.0f;
                auto tot = bar.lo + bar.mid + bar.hi + 1.0e-20f;
                bar.lo /= tot; bar.mid /= tot; bar.hi /= tot;
                float cs = 1.0e-20f;
                for (auto c : bar.chroma) cs += c;
                for (auto& c : bar.chroma) c /= cs;
            }
        }
        reader = nullptr;
        tmp.deleteFile();
        return out;
    }

    struct Section { int start = 0, len = 0; String name; int letter = 0; float db = 0; };

    // finds the parts: where the sound changes (loudness, low / high balance, instruments) a new part starts;
    // parts that sound alike (same chords in the same order, same loudness) are the same part repeating.
    // The loudest part that comes back is the chorus, a soft start / end is the intro / outro, a part heard
    // once late in the song (after a chorus) is the bridge. Works from one stereo mix as well as from many tracks.
    inline std::vector<Section> analyse (const std::vector<Bar>& bars)
    {
        const int nb = (int) bars.size();
        const int block = nb >= 24 ? 4 : 2;
        const int nBlocks = (nb + block - 1) / block;
        std::vector<Bar> blk ((size_t) nBlocks);
        for (int i = 0; i < nBlocks; ++i)
        {
            auto& B = blk[(size_t) i];
            B.on = std::vector<bool> (bars.empty() ? 0 : bars[0].on.size(), false);
            double sq = 0; int cnt = 0;
            for (int b = i * block; b < jmin (nb, (i + 1) * block); ++b, ++cnt)
            {
                auto& x = bars[(size_t) b];
                sq += std::pow (10.0, x.db / 10.0);
                B.lo += x.lo; B.mid += x.mid; B.hi += x.hi;
                for (int k = 0; k < 12; ++k) B.chroma[(size_t) k] += x.chroma[(size_t) k];
                for (size_t t = 0; t < B.on.size(); ++t) if (x.on[t]) B.on[t] = true;
            }
            cnt = jmax (1, cnt);
            B.db = (float) (10.0 * std::log10 (sq / cnt + 1.0e-12));
            B.lo /= cnt; B.mid /= cnt; B.hi /= cnt;
            for (auto& c : B.chroma) c /= (float) cnt;
        }
        auto cosine = [] (const std::array<float, 12>& a, const std::array<float, 12>& b)
        {
            double ab = 0, aa = 0, bb = 0;
            for (int k = 0; k < 12; ++k) { ab += a[(size_t) k] * b[(size_t) k]; aa += a[(size_t) k] * a[(size_t) k]; bb += b[(size_t) k] * b[(size_t) k]; }
            return aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0.0;
        };
        // how different two blocks SOUND (not which chord: the chords change inside a part too)
        auto texture = [&] (const Bar& a, const Bar& b)
        {
            double d = std::abs (a.db - b.db) / 4.0;
            d += (std::abs (a.lo - b.lo) + std::abs (a.mid - b.mid) + std::abs (a.hi - b.hi)) * 4.0;
            int diff = 0;
            for (size_t t = 0; t < a.on.size(); ++t) if (a.on[t] != b.on[t]) ++diff;
            if (! a.on.empty()) d += 2.0 * diff / (double) a.on.size();
            return d;
        };
        // 1) boundaries
        std::vector<int> starts { 0 };
        for (int i = 1; i < nBlocks; ++i)
            if (texture (blk[(size_t) i - 1], blk[(size_t) i]) > 1.0) starts.push_back (i);
        std::vector<Section> secs;
        for (size_t s = 0; s < starts.size(); ++s)
        {
            Section x;
            x.start = starts[s];
            x.len = (s + 1 < starts.size() ? starts[s + 1] : nBlocks) - starts[s];
            double sq = 0;
            for (int i = x.start; i < x.start + x.len; ++i) sq += std::pow (10.0, blk[(size_t) i].db / 10.0);
            x.db = (float) (10.0 * std::log10 (sq / x.len + 1.0e-12));
            secs.push_back (x);
        }
        // 2) the same part again: the same chords block by block, the same sound
        auto alike = [&] (const Section& a, const Section& b)
        {
            if (std::abs (a.db - b.db) > 3.0f) return false;
            int n = jmin (a.len, b.len);
            if (n <= 0 || jmax (a.len, b.len) > 2 * n) return false;
            double c = 0, t = 0;
            for (int i = 0; i < n; ++i)
            {
                c += cosine (blk[(size_t) (a.start + i)].chroma, blk[(size_t) (b.start + i)].chroma);
                t += texture (blk[(size_t) (a.start + i)], blk[(size_t) (b.start + i)]);
            }
            return c / n > 0.90 && t / n < 1.0;
        };
        int letters = 0;
        for (size_t i = 0; i < secs.size(); ++i)
        {
            secs[i].letter = -1;
            for (size_t j = 0; j < i && secs[i].letter < 0; ++j)
                if (alike (secs[j], secs[i])) secs[i].letter = secs[j].letter;
            if (secs[i].letter < 0) secs[i].letter = letters++;
        }
        std::vector<int> count ((size_t) letters, 0);
        for (auto& s : secs) ++count[(size_t) s.letter];
        float loud = -200.0f, quiet = 200.0f;
        for (auto& s : secs) if (s.db > -60.0f) { loud = jmax (loud, s.db); quiet = jmin (quiet, s.db); }
        // 3) names: the chorus = the loudest part that repeats (or the loudest part at all)
        int chorus = -1; float best = -200.0f;
        for (auto& s : secs) if (count[(size_t) s.letter] > 1 && s.db > best) { best = s.db; chorus = s.letter; }
        if (chorus < 0) for (auto& s : secs) if (s.db > best) { best = s.db; chorus = s.letter; }
        int verse = -1; best = -200.0f;
        for (auto& s : secs) if (s.letter != chorus && count[(size_t) s.letter] > 1 && s.db > best) { best = s.db; verse = s.letter; }
        bool chorusSeen = false;
        for (size_t i = 0; i < secs.size(); ++i)
        {
            auto& s = secs[i];
            const bool first = i == 0, last = i + 1 == secs.size() && secs.size() > 2;
            if (s.db < -50.0f) s.name = "Break";
            else if (s.letter == chorus) { s.name = "Chorus"; chorusSeen = true; }
            else if (first && secs.size() > 2 && s.letter != verse) s.name = "Intro";
            else if (last && s.letter != verse) s.name = "Outro";
            else if (s.letter == verse) s.name = "Verse";
            else if (i + 1 < secs.size() && secs[i + 1].letter == chorus && s.len == 1) s.name = "Pre-Chorus";
            else if (chorusSeen && count[(size_t) s.letter] == 1 && s.start * 2 > nBlocks) s.name = "Bridge";
            else s.name = "Verse";
        }
        for (auto& s : secs) { s.start *= block; s.len = jmin (s.len * block, nb - s.start); }
        return secs;
    }

    // finds the parts of the song (from the given tracks; all audio tracks when none are given) and puts them on the
    // Arranger track, replacing the sections there
    inline String detect (te::Edit& edit, Array<te::AudioTrack*> tracks = {})
    {
        if (tracks.isEmpty()) tracks = te::getAudioTracks (edit);
        auto bpb = beatsPerBar (edit);
        auto& ts = edit.tempoSequence;
        double endBeat = 0;
        for (auto t : tracks)
            for (auto c : t->getClips()) if (! c->isMuted()) endBeat = jmax (endBeat, ts.toBeats (c->getPosition().getEnd()).inBeats());
        const int bars = (int) std::ceil (endBeat / bpb - 1.0e-6);
        if (bars < 8) return "Song structure: the song is too short (needs at least 8 bars of music)";
        // (2026-12-26, tools-43) Cancel in the render wrote "Break" over the song's parts
        const auto heard = listen (edit, tracks, bars);
        if (heard.empty()) return "Song structure: stopped - nothing was changed";
        auto secs = analyse (heard);
        if (secs.size() < 2) return "Song structure: the song sounds the same all the way through - no parts to mark";

        auto& um = edit.getUndoManager();
        int old = 0;
        if (auto l = Arranger::list (edit, false); l.isValid()) { old = l.getNumChildren(); l.removeAllChildren (&um); }
        StringArray summary;
        for (auto& s : secs)
        {
            Arranger::add (edit, s.start * bpb, s.len * bpb, s.name);
            summary.add (s.name + " " + String (s.len));
        }
        return "Song structure (bars): " + summary.joinIntoString (", ") + (old > 0 ? " - in place of the " + String (old) + " parts there were (Undo brings them back)" : String());
    }
}

//==============================================================================
// Max Studio AI, part 4: a first mix balance
// Measures how loud each track's audio really is (clips with their gain, Step Rack samples),
// knows what the track is (AI part 1), and sets the faders so the parts sit like in a typical
// modern mix: kick / 808 / vocal on top, snare a little under, hats and pads well under.
// Also spreads hats, percussion, doubles and guitars in the stereo field. Nothing else is touched.
namespace AI::Mix
{
    // RMS of the loud part of a file (dBFS), between start and start + length seconds (length 0 = all)
    inline float loudnessDb (te::Engine& engine, const File& f, double start = 0, double length = 0)
    {
        std::vector<float> a; double rate = 0;
        if (! Warp::readMono (engine, f, a, rate, start + (length > 0 ? length : 60.0))) return -100.0f;
        auto s0 = (size_t) jlimit (0.0, (double) a.size(), start * rate);
        const size_t win = (size_t) jmax (256.0, rate * 0.05);
        std::vector<float> wins;
        for (size_t s = s0; s + win <= a.size(); s += win)
        {
            double e = 0; for (size_t i = 0; i < win; ++i) e += (double) a[s + i] * a[s + i];
            wins.push_back ((float) (10.0 * std::log10 (1.0e-12 + e / (double) win)));
        }
        if (wins.empty()) return -100.0f;
        std::sort (wins.begin(), wins.end());
        // the average of the loudest 30 % (the parts that are actually playing)
        double sum = 0; int n = 0;
        for (size_t i = (size_t) (wins.size() * 0.7); i < wins.size(); ++i) { sum += wins[i]; ++n; }
        return n > 0 ? (float) (sum / n) : -100.0f;
    }

    // where each kind sits (loudness of its loud part after the fader, dBFS RMS) and its pan
    inline float targetFor (const String& kind)
    {
        static const std::map<String, float> t {
            { "kick", -13 }, { "bass808", -14 }, { "vocal", -14 }, { "snare", -15 }, { "clap", -16 }, { "drums", -15 },
            { "bass", -16 }, { "choir", -20 }, { "keys", -19 }, { "synth", -19 }, { "guitar", -19 }, { "eguitar", -19 }, { "strings", -21 },
            { "brass", -20 }, { "hihat", -23 }, { "perc", -22 }, { "pad", -23 }, { "fx", -25 }, { "riser", -25 } };
        auto it = t.find (kind);
        return it != t.end() ? it->second : -19.0f;
    }

    inline String balance (te::Edit& edit)
    {
        auto& um = edit.getUndoManager();
        int done = 0, skipped = 0, leftRight = 0;
        StringArray lines;
        std::map<String, int> seen;        // for spreading doubles left / right
        for (auto t : te::getAudioTracks (edit))
        {
            auto vp = t->getVolumePlugin();
            if (vp == nullptr) continue;
            if (TrackHelpers::roleOf (*t) == "bus") continue;
            float measured = -100.0f;
            String kind;
            if (TrackHelpers::roleOf (*t) == "rackChannel")
            {
                if (auto sp = t->pluginList.findFirstPluginOfType<te::SamplerPlugin>(); sp != nullptr && sp->getNumSounds() > 0)
                {
                    auto f = sp->getSoundFile (0).getFile();
                    measured = loudnessDb (edit.engine, f, sp->getSoundStartTime (0), sp->getSoundLength (0));
                    kind = AI::Gen::drumRole (*t);
                    if (kind == "hat" || kind == "openHat") kind = "hihat";
                    if (kind.isEmpty()) kind = AI::classify (edit.engine, f).kind;
                }
            }
            else if (TrackHelpers::findInstrument (t) == nullptr)
            {
                if (auto c = AI::mainClipOf (*t))
                {
                    const double rate = Tools::fileRate (*c);           // (2026-12-26, c10-21)
                    measured = loudnessDb (edit.engine, c->getOriginalFile(), c->getPosition().getOffset().inSeconds() * rate,
                                           c->getPosition().getLength().inSeconds() * rate) + c->getGainDB();
                    kind = t->state.getProperty (IDs::trackIcon).toString();
                    if (kind.isEmpty()) kind = AI::classify (edit.engine, c->getOriginalFile()).kind;
                }
            }
            if (measured <= -90.0f) { ++skipped; continue; }      // instruments (no audio to measure yet) or silence
            auto gainDb = jlimit (-30.0f, 9.0f, targetFor (kind) - measured);
            vp->setVolumeDb (gainDb);
            // stereo placement
            float pan = 0;
            auto& n = seen[kind];
            if (kind == "hihat") pan = 0.15f;
            else if (kind == "perc") pan = n % 2 == 0 ? -0.25f : 0.25f;
            else if (kind == "choir" || kind == "guitar" || kind == "eguitar") pan = n % 2 == 0 ? -0.4f : 0.4f;
            else if (kind == "keys") pan = -0.12f;
            else if (kind == "synth" && n > 0) pan = n % 2 == 0 ? -0.2f : 0.2f;
            ++n;
            if (std::abs (pan) > 0.01f) { vp->setPan (pan); ++leftRight; }
            lines.add (t->getName() + " " + (gainDb >= 0 ? "+" : "") + String (gainDb, 1));
            ++done;
        }
        (void) um;
        if (done == 0) return "AI mix: nothing to measure (audio tracks and Step Rack samples are balanced; instrument tracks are not yet)";
        String msg = "AI mix: " + String (done) + " faders set (" + lines.joinIntoString (", ") + ")";
        if (leftRight > 0) msg << ", " << leftRight << " panned";
        if (skipped > 0) msg << ". " << skipped << " instrument track" << (skipped > 1 ? "s" : "") << " left as they are";
        return msg;
    }
}
