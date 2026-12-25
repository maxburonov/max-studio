#pragma once
// included from Main.cpp (after MaxAIListen.h, AudioToMidi.h)

//==============================================================================
// Max AI steps for the careful rebuild (user 2026-12-12 23:48 / 2026-12-13 00:02: "the cloud does the thinking, Max Studio gives
// it numbers and hands", as in the video - the Suno stems measured, the brain writes the parts again, renders, compares, fixes):
//   groove  - the hits of a drum stem as numbers: per class (kick / snare / hat) the count, the histogram per 16th of the bar,
//             the timing against the grid (mean / sd ms), the strength; and the first bars as x... patterns
//   notes   - the notes of a track's MIDI clips as a compact list, or a list written onto a track (the brain's own part)
//   compare - two renders (the live track vs its stem, the same bars) measured side by side: bands, loudness, crest, likeness %
//             (the rendering is in Main.cpp, the numbers in MaxAIListen.h)
namespace MaxAI::Rebuild
{
    //==========================================================================
    // clips: all the audio clips of the stem's track (2026-12-26, tools-37: it was the first one only)
    inline String groove (te::Edit& e, const juce::Array<te::WaveAudioClip*>& clips, int fromBar, int toBar)
    {
        if (clips.isEmpty()) return "no audio clip";
        auto& c = *clips.getFirst();
        struct Hit { te::TimePosition at; int pitch = 0, vel = 0; };
        std::vector<Hit> hits;
        for (auto* w : clips)
        {
            std::vector<float> audio; double rate = 0;
            if (! AudioToMidi::readUsed (*w, audio, rate)) return "could not read " + w->getName();
            const double sp = Tools::fileRate (*w);                                             // (2026-12-26, tools-19: the times are the file's)
            for (auto& n : AudioToMidi::drumsByBands (audio, rate)) hits.push_back ({ w->getPosition().getStart() + te::TimeDuration::fromSeconds (n.start / sp), n.pitch, n.vel });
        }
        if (hits.empty()) return "no drum hits heard in " + c.getName();
        auto& ts = e.tempoSequence;
        const auto clipStart = c.getPosition().getStart();
        const int beatsPerBar = ts.getTimeSigAt (clipStart).numerator.get();
        const int stepsPerBar = beatsPerBar * 4;
        const double bpm = ts.getBpmAt (clipStart);
        // every hit: bar, step (16th in the bar), offset to the nearest 16th in ms
        struct H { int cls, bar, step; double offMs; int vel; };
        std::vector<H> all;
        for (auto& n : hits)
        {
            const double beats = ts.toBeats (n.at).inBeats();
            const double step = beats * 4.0;
            const int si = (int) std::round (step);
            const double offBeats = (step - si) / 4.0;
            const double offMs = offBeats * 60000.0 / bpm;
            const int bar = si / stepsPerBar + 1;
            if (fromBar > 0 && bar < fromBar) continue;
            if (toBar > 0 && bar > toBar) continue;
            all.push_back ({ n.pitch == 36 ? 0 : n.pitch == 38 ? 1 : 2, bar, si % stepsPerBar, offMs, n.vel });
        }
        if (all.empty()) return "no hits in those bars";
        int firstBar = all.front().bar, lastBar = all.front().bar;
        for (auto& h : all) { firstBar = jmin (firstBar, h.bar); lastBar = jmax (lastBar, h.bar); }
        static const char* names[3] = { "kick", "snare", "hat" };
        String o;
        o << "GROOVE of " << c.getName() << " (bars " << firstBar << "-" << lastBar << ", " << String (bpm, 1) << " BPM, " << beatsPerBar << "/4, "
          << all.size() << " hits; classes by frequency band: kick = low, snare = mid, hat = high):\n";
        for (int cls = 0; cls < 3; ++cls)
        {
            std::vector<int> hist ((size_t) stepsPerBar, 0);
            double sumOff = 0, sumOff2 = 0, sumV = 0, sumV2 = 0; int n = 0;
            for (auto& h : all) if (h.cls == cls) { ++hist[(size_t) h.step]; sumOff += h.offMs; sumOff2 += h.offMs * h.offMs; sumV += h.vel; sumV2 += (double) h.vel * h.vel; ++n; }
            if (n == 0) { o << names[cls] << ": none\n"; continue; }
            const int bars = lastBar - firstBar + 1;
            const double mOff = sumOff / n, sdOff = std::sqrt (jmax (0.0, sumOff2 / n - mOff * mOff));
            const double mV = sumV / n, sdV = std::sqrt (jmax (0.0, sumV2 / n - mV * mV));
            o << names[cls] << ": " << n << " hits (" << String (n / (double) bars, 1) << " per bar); on which 16th of the bar (% of bars):";
            for (int s = 0; s < stepsPerBar; ++s) { const int pc = roundToInt (100.0 * hist[(size_t) s] / bars); if (pc >= 5) o << " " << (s + 1) << ":" << pc; }
            o << "; timing vs the grid: mean " << (mOff >= 0 ? "+" : "") << String (mOff, 0) << " ms, sd " << String (sdOff, 0) << " ms"
              << (sdOff < 8 ? " (tight)" : sdOff < 18 ? " (human)" : " (loose)") << "; strength mean " << String (mV, 0) << ", sd " << String (sdV, 0) << "\n";
        }
        // the first 8 bars as patterns
        const int showBars = jmin (8, lastBar - firstBar + 1);
        o << "bars " << firstBar << "-" << (firstBar + showBars - 1) << " (x = hit, X = strong, . = none, one char per 16th, | = bar):\n";
        for (int cls = 0; cls < 3; ++cls)
        {
            String line = String (names[cls]).paddedRight (' ', 6);
            for (int b = firstBar; b < firstBar + showBars; ++b)
            {
                for (int s = 0; s < stepsPerBar; ++s)
                {
                    int v = 0; for (auto& h : all) if (h.cls == cls && h.bar == b && h.step == s) v = jmax (v, h.vel);
                    line << (v == 0 ? "." : v >= 100 ? "X" : "x");
                }
                line << "|";
            }
            o << line << "\n";
        }
        o << "(timing offsets are the stem's own feel: write the part with the same offsets, not on the grid)\n";
        return o;
    }

    //==========================================================================
    inline String notesOf (te::Edit& e, te::Track& t, int maxNotes = 1200, int fromBar = 0, int toBar = 0)
    {
        auto* ct = dynamic_cast<te::ClipTrack*> (&t);
        if (ct == nullptr) return "not a clip track";
        auto& ts = e.tempoSequence;
        struct N { double b, l; int p, v; };
        std::vector<N> all;
        for (auto* c : ct->getClips())
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
            {
                const double clipBeat = ts.toBeats (mc->getPosition().getStart()).inBeats();
                for (auto* n : mc->getSequence().getNotes())
                    if (TrackHelpers::noteHeard (*mc, *n))
                    all.push_back ({ clipBeat + n->getStartBeat().inBeats() - mc->getContentBeatAtTime (mc->getPosition().getStart()).inBeats(), n->getLengthBeats().inBeats(), n->getNoteNumber(), n->getVelocity() });
            }
        if (fromBar > 0)
        {
            const int bpb = ts.getTimeSigAt (te::TimePosition()).numerator.get(); if (toBar < fromBar) toBar = fromBar + 7;
            std::erase_if (all, [&] (const N& n) { const int b = (int) std::floor (n.b / bpb) + 1; return b < fromBar || b > toBar; });
        }
        if (all.empty()) return "no notes on " + t.getName() + (fromBar > 0 ? " in those bars" : "");
        std::sort (all.begin(), all.end(), [] (auto& x, auto& y) { return x.b < y.b; });
        int lo = 127, hi = 0; for (auto& n : all) { lo = jmin (lo, n.p); hi = jmax (hi, n.p); }
        String o;
        o << "NOTES of " << t.getName() << ": " << all.size() << " notes, range " << MidiMessage::getMidiNoteName (lo, true, true, 4) << "-" << MidiMessage::getMidiNoteName (hi, true, true, 4)
          << "; [pitch, start beat from the song start (bar 1 = 0), length beats, velocity]:\n";
        int shown = 0;
        for (auto& n : all)
        {
            if (shown++ >= maxNotes) { o << "... (" << (int) all.size() - maxNotes << " more)"; break; }
            o << "[" << n.p << "," << String (n.b, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << "," << String (n.l, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << "," << n.v << "] ";
        }
        o << "\n";
        return o;
    }

    // notes: [[pitch, startBeat, lengthBeats, velocity], ...] (beats from the song start) or [{"p","b","l","v"}, ...]
    // replace: the track's MIDI clips go first; else the notes join a new clip after what is there
    // (2026-12-26, tools-4) with a bar range (0: none) replace takes out only the notes that start in those bars; it took the whole
    // part off. removed: what went, in words
    inline String writeNotes (te::Edit& e, te::Track& t, const var& notes, bool replace, int& written, int fromBar = 0, int toBar = 0, String* removed = nullptr)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        auto* arr = notes.getArray();
        if (at == nullptr) return "not an audio / instrument track";
        if (arr == nullptr || arr->isEmpty()) return "no notes given";
        struct N { int p; double b, l; int v; };
        std::vector<N> list;
        for (auto& v : *arr)
        {
            N n { 60, 0, 1, 100 };
            if (auto* a = v.getArray())
            {
                if (a->size() < 2) continue;
                n.p = (int) (*a)[0]; n.b = (double) (*a)[1]; if (a->size() > 2) n.l = (double) (*a)[2]; if (a->size() > 3) n.v = (int) (*a)[3];
            }
            else if (v.isObject())
            {
                n.p = (int) v.getProperty ("p", 60); n.b = (double) v.getProperty ("b", 0.0); n.l = (double) v.getProperty ("l", 1.0); n.v = (int) v.getProperty ("v", 100);
            }
            else continue;
            if (n.p < 0 || n.p > 127 || n.b < 0 || n.l <= 0) continue;
            n.v = jlimit (1, 127, n.v);
            list.push_back (n);
        }
        if (list.empty()) return "no usable notes (pitch 0-127, start beat >= 0, length > 0)";
        double b0 = list.front().b, b1 = list.front().b + list.front().l;
        for (auto& n : list) { b0 = jmin (b0, n.b); b1 = jmax (b1, n.b + n.l); }
        auto& ts = e.tempoSequence;
        const int beatsPerBar = ts.getTimeSigAt (te::TimePosition()).numerator.get();
        b0 = std::floor (b0 / beatsPerBar) * beatsPerBar;                    // the clip starts on a bar
        b1 = std::ceil (b1 / beatsPerBar) * beatsPerBar;
        e.getUndoManager().beginNewTransaction ("Max AI: notes on " + t.getName());
        if (replace)
        {
            const bool range = fromBar > 0 || toBar > 0;
            const double r0 = (jmax (1, fromBar) - 1) * (double) beatsPerBar, r1 = toBar > 0 ? toBar * (double) beatsPerBar : 1.0e9;
            int gone = 0, goneClips = 0;
            const auto cutAt = [&] (double beat)                    // (a loop plays its notes again and again: it is cut at the range instead)
            {
                const auto time = ts.toTime (te::BeatPosition::fromBeats (beat));
                const Array<te::Clip*> now (at->getClips());
                for (auto* c : now)
                    if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m->isLooping() && m->getPosition().getStart() < time && time < m->getPosition().getEnd()) at->splitClip (*m, time);
            };
            if (range) { cutAt (r0); if (toBar > 0) cutAt (r1); }
            const Array<te::Clip*> clips (at->getClips());        // (a copy: removing takes the clip out of the track's own list)
            for (auto* c : clips)
                if (auto* m = dynamic_cast<te::MidiClip*> (c))
                {
                    const double a = ts.toBeats (m->getPosition().getStart()).inBeats(), z = ts.toBeats (m->getPosition().getEnd()).inBeats();
                    if (! range || (a >= r0 - 1.0e-6 && z <= r1 + 1.0e-6)) { m->removeFromParent(); ++goneClips; continue; }
                    if (m->isLooping() || z <= r0 || a >= r1) continue;
                    const double off = a - m->getContentBeatAtTime (m->getPosition().getStart()).inBeats();
                    const Array<te::MidiNote*> ns (m->getSequence().getNotes());
                    for (auto* n : ns)
                        if (const double b = off + n->getStartBeat().inBeats(); TrackHelpers::noteHeard (*m, *n) && b >= r0 - 1.0e-6 && b < r1 - 1.0e-6)
                        { m->getSequence().removeNote (*n, &e.getUndoManager()); ++gone; }
                }
            if (removed != nullptr && (gone > 0 || goneClips > 0))
                *removed = "taken out first: " + (goneClips > 0 ? String (goneClips) + " MIDI clip(s)" : String()) + (goneClips > 0 && gone > 0 ? " and " : "") + (gone > 0 ? String (gone) + " notes" : String())
                         + (range ? " of bars " + String (jmax (1, fromBar)) + "-" + (toBar > 0 ? String (toBar) : String ("the end")) + "; the rest of the part stays" : String());
        }
        const auto start = ts.toTime (te::BeatPosition::fromBeats (b0)), end = ts.toTime (te::BeatPosition::fromBeats (b1));
        auto mc = at->insertMIDIClip (t.getName() + " part", { start, end }, nullptr);
        if (mc == nullptr) return "could not make the clip";
        auto& seq = mc->getSequence();
        for (auto& n : list) seq.addNote (n.p, te::BeatPosition::fromBeats (n.b - b0), te::BeatDuration::fromBeats (n.l), n.v, 0, nullptr);
        written = (int) list.size();
        return {};
    }
}
