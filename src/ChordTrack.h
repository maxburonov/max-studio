#pragma once
#include "Tools.h"
#include "ChordAI.h"
#include "ChordPlay.h"
#include "NeuralModels.h"
// included from Arrange.h (needs ArrangeView)

//==============================================================================
// Chords: stored in the edit as MAXCHORDS / CHORD { beat, length, name } and shown
// in a global "Chords" lane under the ruler. They can be typed by hand or read
// from audio (chroma per beat matched against major / minor triads).
namespace Chords
{
    inline const Identifier listID ("MAXCHORDS"), chordID ("CHORD"), beatID ("beat"), lenID ("length"), nameID ("name");

    inline ValueTree list (te::Edit& e, bool create)
    {
        auto v = e.state.getChildWithName (listID);
        if (! v.isValid() && create) { v = ValueTree (listID); e.state.addChild (v, -1, nullptr); }
        return v;
    }

    inline const char* noteNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    inline void add (te::Edit& e, double beat, double length, const String& name)
    {
        ValueTree c (chordID);
        c.setProperty (beatID, beat, nullptr).setProperty (lenID, length, nullptr).setProperty (nameID, name, nullptr);
        list (e, true).addChild (c, -1, &e.getUndoManager());
    }

    inline void clear (te::Edit& e)
    {
        if (auto l = list (e, false); l.isValid()) l.removeAllChildren (&e.getUndoManager());
    }

    // pitch classes of a chord name, root first ("Am", "F#", "G7", "Cmaj7", "Dm7", "Bdim", "Gsus4", "C/E")
    inline Array<int> notesOf (const String& name)
    {
        Array<int> out;
        int r, q, b;
        if (! ChordAI::parseChord (name.toStdString(), r, q, b)) return out;
        for (auto iv : ChordAI::allQualities()[(size_t) q].iv) out.add (r + iv);
        return out;
    }

    // the bass note (pitch class) of a chord name: the slash note, else the root; -1 if not a chord
    inline int bassOf (const String& name)
    {
        int r, q, b;
        if (! ChordAI::parseChord (name.toStdString(), r, q, b)) return -1;
        return b >= 0 ? b : r;
    }

    // MIDI clip on the track from the chord track: pads (3–4 note chords) or a bass line (roots)
    inline int toMidi (te::AudioTrack& t, bool bass)
    {
        auto& edit = t.edit;
        auto l = list (edit, false);
        if (! l.isValid() || l.getNumChildren() == 0) return 0;
        double first = 1.0e9, last = 0;
        for (auto ch : l) { first = jmin (first, (double) ch[beatID]); last = jmax (last, (double) ch[beatID] + (double) ch[lenID]); }
        auto& ts = edit.tempoSequence;
        edit.getUndoManager().beginNewTransaction ("Chords to MIDI");
        auto clip = t.insertMIDIClip ({ ts.toTime (te::BeatPosition::fromBeats (first)), ts.toTime (te::BeatPosition::fromBeats (last)) }, nullptr);
        if (clip == nullptr) return 0;
        clip->setName (bass ? "Bass from chords" : "Chords");
        auto& seq = clip->getSequence();
        int n = 0;
        for (auto ch : l)
        {
            auto notes = notesOf (ch[nameID].toString());
            if (notes.isEmpty()) continue;
            auto start = te::BeatPosition::fromBeats ((double) ch[beatID] - first);
            auto len = te::BeatDuration::fromBeats ((double) ch[lenID]);
            // (2026-12-26, midi-35) C/E: the bass plays the E
            if (bass) { seq.addNote (36 + bassOf (ch[nameID].toString()), start, len, 100, 0, nullptr); ++n; continue; }
            for (auto pcN : notes)
            {
                auto pitch = 60 + ((pcN % 12) + 12) % 12;          // close voicing around middle C
                if (pitch > 67) pitch -= 12;
                seq.addNote (pitch, start, len, 90, 0, nullptr); ++n;
            }
        }
        return n;
    }

    //==============================================================================
    // Reading chords from audio (ChordAI.h). The clips are mixed to one mono signal on the song's timeline
    // (so piano + bass + guitar are heard together, like a person listening), analysed on a background thread
    // against the project's own beats, then written to the chord track.
    struct Source { File file; double start = 0, length = 0, offset = 0, speed = 1; float gain = 1; };
    struct Job
    {
        std::vector<Source> sources;
        std::vector<double> beatTimes;   // time of beat 0, 1, 2 ... (s)
        int beatsPerBar = 4;
        double fromBeat = 0, toBeat = 1.0e9;      // (2026-12-26, midi-20) what the clips cover: only the chords there are replaced
    };

    inline Job prepare (te::Edit& edit, const Array<te::WaveAudioClip*>& clips)
    {
        Job j;
        double end = 0;
        for (auto* c : clips)
        {
            auto pos = c->getPosition();
            Source s;
            s.file = c->getOriginalFile();
            s.start = pos.getStart().inSeconds(); s.length = pos.getLength().inSeconds();
            s.offset = pos.getOffset().inSeconds(); s.speed = Tools::fileRate (*c);
            s.gain = Decibels::decibelsToGain ((float) c->getGainDB());
            if (! s.file.existsAsFile() || s.length <= 0 || c->getIsReversed()) continue;      // (a reversed clip has no chords to read in its file's order)
            end = jmax (end, s.start + s.length);
            if (! c->isLooping()) { j.sources.push_back (s); continue; }
            // (2026-12-24) a looped clip: every round of the loop where it plays
            const double ls = c->getLoopRange().getStart().inSeconds(), ll = c->getLoopRange().getLength().inSeconds();
            if (ll < 0.05) continue;
            for (double at = -std::fmod (s.offset, ll); at < s.length; at += ll)
            {
                Source k = s; const double from = jmax (0.0, at), to = jmin (s.length, at + ll);
                if (to <= from) continue;
                k.start = s.start + from; k.length = to - from; k.offset = ls + (from - at);
                j.sources.push_back (k);
            }
        }
        auto& ts = edit.tempoSequence;
        auto lastBeat = (int) std::ceil (ts.toBeats (te::TimePosition::fromSeconds (end)).inBeats()) + 1;
        for (int b = 0; b <= lastBeat; ++b) j.beatTimes.push_back (ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds());
        j.beatsPerBar = jmax (1, ts.getTimeSigAt (te::TimePosition()).numerator.get());
        double start = 1.0e9;
        for (auto& s : j.sources) start = jmin (start, s.start);
        if (! j.sources.empty())
        {
            j.fromBeat = ts.toBeats (te::TimePosition::fromSeconds (start)).inBeats();
            j.toBeat = ts.toBeats (te::TimePosition::fromSeconds (end)).inBeats();
        }
        return j;
    }

    // the clips mixed on the song's timeline at a rate, mono (R == nullptr) or stereo; t0 = the time of sample 0
    inline bool renderMix (const Job& j, double rate, std::vector<float>& L, std::vector<float>* R, double& t0)
    {
        t0 = 1.0e9; double t1 = 0;
        for (auto& s : j.sources) { t0 = jmin (t0, s.start); t1 = jmax (t1, s.start + s.length); }
        if (j.sources.empty() || t1 <= t0) return false;
        const auto len = (size_t) ((t1 - t0) * rate) + 1;
        L.assign (len, 0.0f); if (R != nullptr) R->assign (len, 0.0f);
        AudioFormatManager fm; fm.registerBasicFormats();
        for (auto& s : j.sources)
        {
            std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (s.file));
            if (reader == nullptr) continue;
            const double sr = reader->sampleRate, step = sr * s.speed / rate;   // source samples per output sample
            const int64 src0 = (int64) (s.offset * s.speed * sr);
            const int64 srcN = jmin ((int64) (s.length * s.speed * sr) + 2, reader->lengthInSamples - src0);
            if (srcN <= 2) continue;
            const int chans = (int) jmax (1u, reader->numChannels);
            AudioBuffer<float> buf (chans, 65536);
            const size_t out0 = (size_t) ((s.start - t0) * rate);
            for (int64 blk = 0; blk < srcN; blk += 65536 - 2)
            {
                auto n = (int) std::min<int64> (65536, srcN - blk);
                reader->read (&buf, 0, n, src0 + blk, true, true);
                // output samples whose source position falls in [blk, blk + n - 1)
                auto o0 = (size_t) std::ceil (blk / step), o1 = (size_t) std::ceil ((blk + n - 1) / step);
                for (size_t o = o0; o < o1 && out0 + o < len; ++o)
                {
                    auto pos = o * step - (double) blk;
                    auto i = (int) pos; auto fr = (float) (pos - i);
                    auto at = [&] (int ch) { auto* d = buf.getReadPointer (ch); return d[i] + fr * (d[jmin (i + 1, n - 1)] - d[i]); };
                    if (R == nullptr)
                    {
                        float v = 0;
                        for (int ch = 0; ch < chans; ++ch) v += at (ch);
                        L[out0 + o] += v * s.gain / (float) chans;
                    }
                    else
                    {
                        L[out0 + o] += at (0) * s.gain;
                        (*R)[out0 + o] += at (jmin (1, chans - 1)) * s.gain;
                    }
                }
            }
        }
        return true;
    }

    // how loud the vocals stay when the chords are read from a stem split: the singer often carries the third
    // (B vs Bm), so the vocals are only turned down (tuned on 3 songs vs Logic: 76.2% -> 78.8% root + maj/min)
    inline constexpr float vocalsInChordMix = 0.5f;

    // runs anywhere (no edit access). With the Stem Splitter's model downloaded (NeuralModels.h) the vocals are split off and turned
    // down first; the key still comes from the full mix. progress: 0..1
    inline ChordAI::Analysis analyse (const Job& j, std::function<void (float)> progress = {})
    {
        constexpr double rate = 22050.0;
        double t0 = 0;
        if (NeuralModels::available() && NeuralModels::haveVocalSplit())
        {
            std::vector<float> L, R, vL, vR, iL, iR;
            if (renderMix (j, 44100.0, L, &R, t0)
                && NeuralModels::split (L, R, vL, vR, iL, iR, [&] (float p) { if (progress) progress (p * 0.9f); return true; }))
            {
                // 44.1 -> 22.05 kHz (pairs averaged: the chroma only looks below 2.2 kHz)
                auto down = [] (const std::vector<float>& a, const std::vector<float>& b, const std::vector<float>* c, const std::vector<float>* d, float w)
                {
                    std::vector<float> o (a.size() / 2);
                    for (size_t k = 0; k < o.size(); ++k)
                    {
                        auto i = 2 * k;
                        float v = a[i] + a[i + 1] + b[i] + b[i + 1];
                        if (c != nullptr) v += w * ((*c)[i] + (*c)[i + 1] + (*d)[i] + (*d)[i + 1]);
                        o[k] = v * 0.25f;
                    }
                    return o;
                };
                auto full = down (L, R, nullptr, nullptr, 0);
                ChordAI::Analyser keyPass (j.beatTimes, j.beatsPerBar);
                keyPass.add (full.data(), full.size(), rate, t0);
                auto keyed = keyPass.finish();
                full = {}; L = {}; R = {};
                auto mix = down (iL, iR, &vL, &vR, vocalsInChordMix);
                ChordAI::Analyser an (j.beatTimes, j.beatsPerBar);
                an.forceKeyRoot = keyed.keyRoot; an.forceKeyMinor = keyed.keyMinor;
                an.add (mix.data(), mix.size(), rate, t0);
                auto out = an.finish();
                if (progress) progress (1.0f);
                return out;
            }
        }
        std::vector<float> mix;
        if (! renderMix (j, rate, mix, nullptr, t0)) return {};
        ChordAI::Analyser an (j.beatTimes, j.beatsPerBar);
        an.add (mix.data(), mix.size(), rate, t0);
        return an.finish();
    }

    inline const Identifier confID ("conf");
    inline String keyOf (const ChordAI::Analysis& a) { return a.keyRoot < 0 ? String() : String (ChordAI::pcNames[a.keyRoot]) + (a.keyMinor ? "m" : ""); }

    // (2026-12-26, midi-20) room for new chords between two beats: what was there goes, a chord over the edge is cut there
    inline void clearRange (te::Edit& e, double from, double to)
    {
        auto l = list (e, false);
        if (! l.isValid()) return;
        auto* um = &e.getUndoManager();
        for (int i = l.getNumChildren(); --i >= 0;)
        {
            auto ch = l.getChild (i);
            const double b = ch[beatID], end = b + (double) ch[lenID];
            if (end <= from + 1.0e-6 || b >= to - 1.0e-6) continue;
            if (end > to + 0.24)
            {
                auto rest = ch.createCopy();
                rest.setProperty (beatID, to, nullptr).setProperty (lenID, end - to, nullptr);
                l.addChild (rest, -1, um);
            }
            if (b < from - 0.24) ch.setProperty (lenID, from - b, um);
            else l.removeChild (i, um);
        }
    }

    // writes the result into the chord track (one undo step); returns the number of chords. Nothing found: nothing is changed.
    // Only the chords in from .. to are replaced (they were all deleted), and a key that is set stays
    inline int apply (te::Edit& edit, const ChordAI::Analysis& a, double from = 0.0, double to = 1.0e9)
    {
        if (a.chords.empty()) return 0;
        auto& um = edit.getUndoManager();
        um.beginNewTransaction ("Detect chords");
        clearRange (edit, from, to);
        int n = 0;
        for (auto c : a.chords)
        {
            const double end = jmin (to, c.startBeat + c.lengthBeats);
            c.startBeat = jmax (from, c.startBeat); c.lengthBeats = end - c.startBeat;
            if (c.lengthBeats < 0.24) continue;
            ValueTree v (chordID);
            v.setProperty (beatID, c.startBeat, nullptr).setProperty (lenID, c.lengthBeats, nullptr)
             .setProperty (nameID, String (c.name), nullptr).setProperty (confID, (double) c.confidence, nullptr);
            list (edit, true).addChild (v, -1, &um);
            ++n;
        }
        if (a.keyRoot >= 0 && ! edit.state.hasProperty ("maxKey")) edit.state.setProperty ("maxKey", keyOf (a), &um);
        return n;
    }

    // (2026-12-26, ideas-B 8) a whole progression typed as one line: "G#m E B F#" = one chord a bar; "G#m / E" (with spaces) and
    // "G#m E | B F#" share a bar. "C/E" is a chord over a bass note as before
    struct Line { std::vector<StringArray> bars; StringArray wrong; int most = 0; bool several() const { return bars.size() > 1 || most > 1; } };
    inline Line parseLine (const String& text)
    {
        Line l;
        auto t = text.replace (String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), "-").replaceCharacters (",;\t\n", "    ").replace ("|", " | ").replace (String (juce::CharPointer_UTF8 ("\xe2\x99\xaf")), "#").replace (String (juce::CharPointer_UTF8 ("\xe2\x99\xad")), "b");
        const bool lines = t.trim().containsChar ('|');
        bool join = false, open = false;
        for (auto& w : StringArray::fromTokens (t, " ", {}))
        {
            if (w.isEmpty() || w == "-") continue;
            if (w == "|") { open = false; continue; }
            if (w == "/") { join = true; continue; }
            int r, q, b; bool known = true;
            if (! ChordAI::parseChord (w.toStdString(), r, q, b, &known) || ! known) { l.wrong.addIfNotAlreadyThere (w); join = false; continue; }
            if (l.bars.empty() || ! (join || (lines && open))) l.bars.push_back ({});
            l.bars.back().add (ChordAI::chordNameAs (w.toStdString(), r, q, b));
            l.most = jmax (l.most, l.bars.back().size());
            join = false; open = true;
        }
        return l;
    }

    // the line from the bar of `beat` on, again and again up to `end` (0: once); what stood there goes. Returns the number of chords; -1: a bar has too
    // few beats for its chords, nothing was changed. `to`: where it ends. The caller begins the undo step
    inline int writeLine (te::Edit& e, const Line& l, double beat, double end, double& to)
    {
        if (l.bars.empty()) return 0;
        auto& ts = e.tempoSequence;
        struct Put { double at, len; String name; };
        std::vector<Put> puts;
        auto bar = Tools::barAtBeat (ts, beat);
        const double from = bar.start;
        for (size_t i = 0; puts.size() < 20000; ++i)
        {
            if (end > 0 ? bar.start >= end - 1.0e-6 : i >= l.bars.size()) break;
            const auto& names = l.bars[i % l.bars.size()];
            const int beats = roundToInt (bar.end - bar.start), n = names.size();
            if (n > beats) return -1;
            // on whole beats: two in 4/4 = 2 + 2, three = 2 + 1 + 1
            for (int k = 0; k < n; ++k)
            {
                const double a = bar.start + (k * beats + n - 1) / n, b = k + 1 < n ? bar.start + ((k + 1) * beats + n - 1) / n : bar.end;
                if (end <= 0 || a < end - 1.0e-6) puts.push_back ({ a, (end > 0 ? jmin (b, end) : b) - a, names[k] });
            }
            to = end > 0 ? jmin (bar.end, end) : bar.end;
            bar = Tools::barAtBeat (ts, bar.end);
        }
        if (puts.empty()) return 0;
        clearRange (e, from, to);
        for (auto& p : puts) add (e, p.at, p.len, p.name);
        return (int) puts.size();
    }

    // synchronous version (tests)
    inline int detect (te::Edit& edit, const Array<te::WaveAudioClip*>& clips) { const auto j = prepare (edit, clips); return apply (edit, analyse (j), j.fromBeat, j.toBeat); }

}

//==============================================================================
// Chord players (ChordPlay.h): Bass / Piano / Pluck / Arp tracks whose MIDI is written from the chord track.
// The clip remembers how it was made (role, style or the user's pattern), so when the chords change
// (typed, detected, transposed, moved) every player is rewritten in the same undo step.
namespace Players
{
    inline const Identifier playerID ("maxChordPlayer"), patternID ("MAXPATTERN"), noteID ("N");

    inline std::vector<ChordPlay::Span> spans (te::Edit& e)
    {
        std::vector<ChordPlay::Span> out;
        for (auto ch : Chords::list (e, false))
        {
            ChordPlay::Span s;
            if (! ChordAI::parseChord (ch[Chords::nameID].toString().toStdString(), s.root, s.quality, s.bass)) continue;
            s.start = (double) ch[Chords::beatID]; s.length = (double) ch[Chords::lenID];
            out.push_back (s);
        }
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.start < b.start; });
        return out;
    }

    inline ChordPlay::Role roleOf (int r) { return (ChordPlay::Role) jlimit (0, 3, r); }

    // a 4OSC sound for the role (the user can swap it for any plugin)
    inline void setupSynth (te::Plugin& p, ChordPlay::Role r)
    {
        auto& s = p.state;
        auto set = [&] (const char* id, var v) { s.setProperty (id, v, nullptr); };
        set ("voiceMode", 2);
        switch (r)
        {
            case ChordPlay::Role::bass:
                set ("waveShape1", 3); set ("waveShape2", 5); set ("tune2", -12); set ("level2", -9);
                set ("filterType", 1); set ("filterFreq", 62.0f); set ("filterResonance", 18.0f); set ("filterAmount", 0.35f);
                set ("filterAttack", 0.0f); set ("filterDecay", 0.22f); set ("filterSustain", 15.0f);
                set ("ampAttack", 0.003f); set ("ampDecay", 0.4f); set ("ampSustain", 70.0f); set ("ampRelease", 0.07f);
                break;
            case ChordPlay::Role::piano:
                set ("waveShape1", 2); set ("waveShape2", 1); set ("tune2", 12); set ("level2", -14);
                set ("filterType", 1); set ("filterFreq", 96.0f); set ("filterAmount", 0.2f); set ("filterDecay", 0.9f); set ("filterSustain", 30.0f);
                set ("ampAttack", 0.002f); set ("ampDecay", 1.4f); set ("ampSustain", 22.0f); set ("ampRelease", 0.35f);
                set ("reverbOn", true); set ("reverbMix", 0.16f); set ("reverbSize", 0.45f);
                break;
            case ChordPlay::Role::pluck:
                set ("waveShape1", 3); set ("voices1", 3); set ("detune1", 0.12f); set ("spread1", 60.0f);
                set ("filterType", 1); set ("filterFreq", 68.0f); set ("filterResonance", 12.0f); set ("filterAmount", 0.45f);
                set ("filterAttack", 0.0f); set ("filterDecay", 0.18f); set ("filterSustain", 0.0f);
                set ("ampAttack", 0.001f); set ("ampDecay", 0.32f); set ("ampSustain", 0.0f); set ("ampRelease", 0.22f);
                set ("reverbOn", true); set ("reverbMix", 0.2f); set ("delayOn", true); set ("delayMix", 0.12f);
                break;
            case ChordPlay::Role::arp:
                set ("waveShape1", 5); set ("pulseWidth1", 0.3f);
                set ("filterType", 1); set ("filterFreq", 82.0f); set ("filterAmount", 0.3f); set ("filterDecay", 0.12f); set ("filterSustain", 10.0f);
                set ("ampAttack", 0.001f); set ("ampDecay", 0.2f); set ("ampSustain", 10.0f); set ("ampRelease", 0.14f);
                set ("delayOn", true); set ("delayMix", 0.18f);
                break;
        }
        set ("masterLevel", r == ChordPlay::Role::bass ? -4.0f : -8.0f);
    }

    inline ChordPlay::Style styleFor (te::MidiClip& c)
    {
        auto code = (int) c.state.getProperty (playerID, -1);
        auto role = roleOf (code / 100);
        auto pat = c.state.getChildWithName (patternID);
        if (pat.isValid())
        {
            std::vector<ChordPlay::Note> notes;
            for (auto n : pat) notes.push_back ({ (double) n["b"], (double) n["l"], (int) n["p"], (int) n["v"] });
            return ChordPlay::fromPattern (role, notes, (double) pat["length"], false);
        }
        auto list = ChordPlay::styles (role);
        return list[(size_t) jlimit (0, (int) list.size() - 1, code % 100)];
    }

    // (2026-12-26, midi-25) does the clip still cover all the chords it was written for? Then it follows when they grow; a clip that was
    // split, trimmed or copied keeps its place. A clip from before that day has no note of it: the only one of its kind on its track does
    inline const Identifier spanID ("maxPlayerSpan");
    inline bool coversAll (te::MidiClip& c)
    {
        if (const auto s = c.state[spanID].toString(); s.isNotEmpty())
            return std::abs (c.getStartBeat().inBeats() - s.upToFirstOccurrenceOf ("|", false, false).getDoubleValue()) < 0.01
                && std::abs (c.getEndBeat().inBeats() - s.fromFirstOccurrenceOf ("|", false, false).getDoubleValue()) < 0.01 && ! c.isLooping();
        if (auto* t = dynamic_cast<te::ClipTrack*> (c.getTrack()))
            for (auto* o : t->getClips()) if (o != &c && o->state[playerID] == c.state[playerID] && o->state.hasProperty (playerID)) return false;
        return ! c.isLooping();
    }

    // (re)writes a player clip from the chord track: the chords from the clip's start to its end (whole = all of them)
    inline int write (te::MidiClip& c, bool whole)
    {
        auto& e = c.edit;
        auto ch = spans (e);
        if (ch.empty()) return 0;
        auto& ts = e.tempoSequence;
        const double first = ch.front().start, last = ch.back().start + ch.back().length;
        auto* um = &e.getUndoManager();
        if (whole)
        {
            c.setPosition ({ { ts.toTime (te::BeatPosition::fromBeats (first)), ts.toTime (te::BeatPosition::fromBeats (last)) }, {} });
            c.state.setProperty (spanID, String (first, 6) + "|" + String (last, 6), um);
        }
        // where the clip's own beat 0 is in the song, and the part of it that is heard (of a looped clip: the loop)
        const double ls = c.isLooping() ? c.getLoopStartBeats().inBeats() : 0.0;
        const double content = c.getContentStartBeat().inBeats() - ls;
        const double from = c.isLooping() ? content + ls : c.getStartBeat().inBeats(), to = c.isLooping() ? from + c.getLoopLengthBeats().inBeats() : c.getEndBeat().inBeats();
        auto& seq = c.getSequence();
        seq.clear (um);
        ChordPlay::Options o; o.humanise = 0.5f; o.seed = (unsigned) c.itemID.getRawID();
        int written = 0;
        // (2026-12-26, c2-1) the styles are written in quarter notes: made in 4/4, the beat is an eighth now
        const double scale = jmax (0.01, (double) c.state.getProperty ("maxBeatScale", 1.0));
        for (auto& s : ch) { s.start /= scale; s.length /= scale; }
        // (2026-12-26, app3-10) the bar lines too: a pattern of four beats ran across the bars of 3/4 and 5/4
        std::vector<double> bars;
        for (auto& bar : Tools::barsBetween (ts, first, jmin (last, to))) { if (bars.empty()) bars.push_back (bar.start / scale); bars.push_back (bar.end / scale); }
        // (played from the first chord on, so a part keeps the pattern's place in the bar)
        for (auto& n : ChordPlay::play (styleFor (c), ch, first / scale, jmin (last, to) / scale, o, bars))
        {
            n.beat *= scale; n.length *= scale;
            if (! whole && n.beat < from - 0.02) continue;
            seq.addNote (n.pitch, te::BeatPosition::fromBeats (jmax (0.0, n.beat - content)), te::BeatDuration::fromBeats (jmax (0.05, n.length)), n.velocity, 0, um);
            ++written;
        }
        return written;
    }

    // every player in the song follows the chord track again (call inside the chord edit's undo step)
    inline int refreshAll (te::Edit& e)
    {
        // (which ones follow the whole song is asked before the first is written: writing moves clips)
        std::vector<std::pair<te::MidiClip*, bool>> all;
        if (spans (e).empty()) return 0;                // (app3-20: nothing to play, they keep what they have)
        for (auto t : te::getAudioTracks (e))
            for (auto clip : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (clip); mc != nullptr && mc->state.hasProperty (playerID)) all.push_back ({ mc, coversAll (*mc) });
        for (auto& p : all) write (*p.first, p.second);
        return (int) all.size();
    }

    // (2026-12-26, app3-20) no chord is left, but there are players: what to say about them (empty = nothing)
    inline String leftAlone (te::Edit& e)
    {
        if (! spans (e).empty()) return {};
        int n = 0;
        for (auto t : te::getAudioTracks (e)) for (auto c : t->getClips()) if (c->state.hasProperty (playerID)) ++n;
        return n == 0 ? String() : "No chords any more: " + String (n) + (n == 1 ? " player keeps its notes" : " players keep their notes") + " until there is a chord again";
    }

    // a new track playing the chords: role + style (pattern = a user's notes written over `refChord`)
    inline String create (te::Edit& e, ChordPlay::Role role, int style, const std::vector<ChordPlay::Note>* pattern = nullptr, double patternLen = 4)
    {
        if (spans (e).empty()) return "The chord track is empty: detect or type chords first";
        auto& um = e.getUndoManager();
        um.beginNewTransaction ("Add chord player");
        auto t = e.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (e), nullptr);
        if (t == nullptr) return "Could not add a track";
        String styleName = pattern != nullptr ? String ("my pattern") : String (ChordPlay::styles (role)[(size_t) style].name);
        t->setName (String (ChordPlay::roleName (role)) + " (chords)");
        auto cat = role == ChordPlay::Role::bass ? "bass" : role == ChordPlay::Role::piano ? "keys" : "synth";
        t->setColour (TrackPalette::forNewInstrument (t->getName(), 0));
        t->state.setProperty (IDs::trackIcon, cat, nullptr);
        if (auto p = e.getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
        {
            setupSynth (*p, role);
            t->pluginList.insertPlugin (p, 0, nullptr);
        }
        auto& ts = e.tempoSequence;
        auto clip = t->insertMIDIClip (String (ChordPlay::roleName (role)) + ": " + styleName, { ts.toTime (te::BeatPosition()), ts.toTime (te::BeatPosition::fromBeats (4)) }, nullptr);
        if (clip == nullptr) return "Could not add a clip";
        clip->setColour (TrackHelpers::colourOf (*t));
        clip->state.setProperty (playerID, (int) role * 100 + style, &um);
        // (2026-12-26, app3) the styles count in quarter notes; the beat is an eighth in 6/8: made there they played twice as fast
        if (const double k = Tools::beatsPerQuarter (ts, ts.toTime (te::BeatPosition::fromBeats (spans (e).front().start + 1.0e-6))); k != 1.0) clip->state.setProperty ("maxBeatScale", k, &um);
        if (pattern != nullptr)
        {
            ValueTree pat (patternID);
            pat.setProperty ("length", patternLen, nullptr);
            for (auto& n : *pattern)
            {
                ValueTree v (noteID);
                v.setProperty ("b", n.beat, nullptr).setProperty ("l", n.length, nullptr).setProperty ("p", n.pitch, nullptr).setProperty ("v", n.velocity, nullptr);
                pat.addChild (v, -1, nullptr);
            }
            clip->state.addChild (pat, -1, &um);
        }
        auto n = write (*clip, true);
        return String (ChordPlay::roleName (role)) + " (" + styleName + "): " + String (n) + " notes following " + String ((int) spans (e).size()) + " chords";
    }

    // the user's MIDI clip as a pattern: written over the chord the chord track has at the clip (or over C)
    inline String createFromClip (te::MidiClip& src, ChordPlay::Role role)
    {
        auto& e = src.edit;
        auto& ts = e.tempoSequence;
        auto startBeat = ts.toBeats (src.getPosition().getStart()).inBeats();
        int refRoot = 0;
        for (auto& s : spans (e)) if (s.start <= startBeat + 1.0e-6 && startBeat < s.start + s.length) refRoot = s.root;
        std::vector<ChordPlay::Note> notes;
        auto len = src.getLengthInBeats().inBeats();
        const double per = Tools::beatsPerQuarter (ts, src.getPosition().getStart());            // (app3: a pattern is kept in quarter notes)
        // (2026-12-26, app3-19) every pass of a loop, and no muted note
        for (auto n : (src.isLooping() ? src.getSequenceLooped() : src.getSequence()).getNotes())
        {
            if (n->isMute()) continue;
            auto b = n->getStartBeat().inBeats() - (src.getStartBeat() - src.getContentStartBeat()).inBeats();      // (a clip trimmed on the left)
            if (b < -1.0e-6 || b >= len - 1.0e-6) continue;
            b = jmax (0.0, b);
            notes.push_back ({ b / per, n->getLengthBeats().inBeats() / per, n->getNoteNumber() - refRoot, n->getVelocity() });
        }
        if (notes.empty()) return "The selected MIDI clip has no notes";
        // a pattern is one bar or more: round its length to whole beats
        return create (e, role, 0, &notes, jmax (1.0, std::round (len)) / per);
    }
}

//==============================================================================
class ChordLane : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    ChordLane (Project& p, ArrangeView& v) : project (p), view (v) { setRepaintsOnMouseActivity (true); }
    void addMenu() { showMenu (-1); }          // the + beside the lane's name

    void visibilityChanged() override { if (isVisible()) startTimerHz (15); else stopTimer(); }
    void timerCallback() override
    {
        // follows zoom / scroll and undo
        auto key = String (view.startSec) + "|" + String (view.pxPerSec) + "|" + String (UI::treeHash (Chords::list (project.getEdit(), false)));
        if (key != lastKey) { lastKey = key; repaint(); }
    }

    std::function<void()> onDetect;   // asks the main window to read chords from the selection
    std::function<void (const String&)> onStatus;   // a line for the status bar
    void status (const String& s) { if (onStatus) onStatus (s); repaint(); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        GlobalLook::lane (g, *this, project, view);
        auto l = Chords::list (edit, false);
        if (! l.isValid() || l.getNumChildren() == 0)
        {
            GlobalLook::hint (g, *this, String (CharPointer_UTF8 ("Right-click to detect chords \xc2\xb7 double-click to type one")));
            return;
        }
        int keyRoot = -1;
        {
            int kq = 0, kb = -1, kr = -1;
            if (ChordAI::parseChord (edit.state.getProperty ("maxKey").toString().toStdString(), kr, kq, kb)) keyRoot = kr;
        }
        int i = 0;
        for (auto ch : l)
        {
            auto b = (double) ch[Chords::beatID], len = (double) ch[Chords::lenID];
            auto x1 = (float) view.secToX (ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds());
            auto x2 = (float) view.secToX (ts.toTime (te::BeatPosition::fromBeats (b + len)).inSeconds());
            if (x2 < 0 || x1 > getWidth()) { ++i; continue; }
            auto r = Rectangle<float> (x1 + 1.0f, 3.0f, jmax (2.0f, x2 - x1 - 2.0f), (float) getHeight() - 6.0f);
            auto name = ch[Chords::nameID].toString();
            int root = -1, q = 0, bass = -1;
            ChordAI::parseChord (name.toStdString(), root, q, bass);
            // (2026-12-26, design-20) one blue-grey, the key's own chord brighter: violet belongs to the transport
            const auto col = root >= 0 && root == keyRoot ? Colour (0xffa9c0dc) : Colour (0xff6d86a6);
            const float conf = ch.hasProperty (Chords::confID) ? (float) (double) ch[Chords::confID] : 1.0f;
            const bool unsure = conf < 0.55f;
            g.setColour (col.withAlpha ((i == selected ? 0.55f : 0.32f) * (unsure ? 0.55f : 1.0f)));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (col.withAlpha (unsure ? 0.6f : 1.0f));
            if (unsure)
            {
                Path p; p.addRoundedRectangle (r, 3.0f);
                const float dash[] = { 3.0f, 2.0f };
                PathStrokeType (1.0f).createDashedStroke (p, p, dash, 2);
                g.fillPath (p);
            }
            else g.drawRoundedRectangle (UI::crisp (r, 1.0f), 3.0f, 1.0f);
            g.setColour (c.text.withAlpha (unsure ? 0.7f : 1.0f)); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (name + (unsure ? " ?" : ""), r.reduced (5.0f, 0.0f), Justification::centredLeft, true);
            ++i;
        }
        if (dragIdx >= 0) { g.setColour (c.text.withAlpha (0.8f)); g.fillRect ((float) dragX - 0.5f, 0.0f, 1.0f, (float) getHeight()); }
    }

    // the edge between two chords (or a chord's end) near x: index of the chord that ends there
    int edgeAt (int x) const
    {
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        auto l = Chords::list (edit, false);
        for (int i = 0; i < l.getNumChildren(); ++i)
        {
            auto ch = l.getChild (i);
            auto endX = view.secToX (ts.toTime (te::BeatPosition::fromBeats ((double) ch[Chords::beatID] + (double) ch[Chords::lenID])).inSeconds());
            if (std::abs (endX - x) <= 4) return i;
        }
        return -1;
    }

    void mouseMove (const MouseEvent& e) override { setMouseCursor (edgeAt (e.x) >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor); }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragIdx < 0 || (! dragStarted && ! reallyDragged (e))) return;       // (2026-12-26, control-13)
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        auto l = Chords::list (edit, false);
        auto ch = l.getChild (dragIdx);
        if (! ch.isValid()) return;
        // (2026-12-26, user) on whole beats, Shift = off the grid, as everywhere
        auto beat = ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x)))).inBeats();
        const bool free = e.mods.isShiftDown();
        if (! free) beat = std::round (beat);
        const double start = (double) ch[Chords::beatID];
        auto next = nextOf (dragIdx);
        const double nextEnd0 = next.isValid() ? (double) next[Chords::beatID] + (double) next[Chords::lenID] : 1.0e9;
        const double least = free ? start + 0.125 : std::floor (start + 1.0e-6) + 1.0, most = free ? nextEnd0 - 0.125 : std::ceil (nextEnd0 - 1.0e-6) - 1.0;
        if (most < least) return;             // (no whole beat between the two: Shift)
        beat = jlimit (least, most, beat);
        auto& um = edit.getUndoManager();
        if (! dragStarted)
        {
            um.beginNewTransaction ("Move chord change"); dragStarted = true;
            nextStart = next.isValid() ? (double) next[Chords::beatID] : 0.0;
            nextTouched = next.isValid() && std::abs (nextStart - start - (double) ch[Chords::lenID]) < 1.0e-6;
        }
        ch.setProperty (Chords::lenID, beat - start, &um);
        // the neighbour follows the edge when the two touched; else (2026-12-26, midi-34) it is pushed, never covered
        if (next.isValid())
            if (const double at = nextTouched ? beat : jmax (nextStart, beat); std::abs (at - (double) next[Chords::beatID]) > 1.0e-6)
            {
                auto nextEnd = (double) next[Chords::beatID] + (double) next[Chords::lenID];
                next.setProperty (Chords::beatID, at, &um).setProperty (Chords::lenID, nextEnd - at, &um);
            }
        dragX = (int) view.secToX (ts.toTime (te::BeatPosition::fromBeats (beat)).inSeconds());
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        HeldDrag::end();
        if (dragIdx >= 0 && dragStarted) Players::refreshAll (project.getEdit());
        dragIdx = -1; dragStarted = false; repaint();
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& edit = project.getEdit();
        auto idx = chordAt (e.x);
        selected = idx;
        if (e.mods.isPopupMenu()) { showMenu (idx); return; }
        if (auto edge = edgeAt (e.x); edge >= 0)
        {
            dragIdx = edge; dragStarted = false; dragX = e.x;
            HeldDrag::begin (*this, [this] { if (dragStarted) project.getEdit().getUndoManager().undoCurrentTransactionOnly(); dragIdx = -1; dragStarted = false; repaint(); });       // (control-11)
            return;
        }
        if (idx >= 0 && e.mods.isAltDown())
        {
            edit.getUndoManager().beginNewTransaction ("Delete chord");
            Chords::list (edit, false).removeChild (idx, &edit.getUndoManager());
            Players::refreshAll (edit);
            if (const auto s = Players::leftAlone (edit); s.isNotEmpty()) status (s);
            selected = -1;
        }
        else
            edit.getTransport().setPosition (view.playheadAt (project.getEdit(), e.x, e.mods));
        repaint();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto idx = chordAt (e.x);
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        auto beat = std::floor (ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x)))).inBeats());
        auto current = idx >= 0 ? Chords::list (edit, false).getChild (idx)[Chords::nameID].toString() : String();
        askChord (idx, beat, current, {});
    }

    // where a repeated progression ends: the arranger section at a beat, else the cycle (its name and its last beat; 0: neither). Set by the arrange
    std::function<std::pair<String, double> (double beat)> fillEnd;

    // error: what was wrong with the line typed before (it is still there to be mended)
    void askChord (int idx, double beat, const String& current, const String& error)
    {
        const auto fill = fillEnd ? fillEnd (beat) : std::pair<String, double>();
        auto* w = new AlertWindow ("Chord", (error.isNotEmpty() ? error + "\n\n" : String()) + "Type a chord name (e.g. Am, F#m7, G7, Cmaj7, Bdim7, Dsus4, Fadd9, C/E)\n"
                                            "or a whole progression, one chord a bar: G#m E B F#  (two in a bar: G#m / E)"
                                            + (fill.second > 0 ? "\nRepeat to Fill: up to the end of " + fill.first : String()), MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", current);
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        if (fill.second > 0) w->addButton ("Repeat to Fill", 2);
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w, idx, beat, end = fill.second, endName = fill.first] (int r)
        {
            auto& ed = project.getEdit();
            const auto typed = w->getTextEditorContents ("name").trim();
            auto name = typed.removeCharacters (" ");
            int rt, q, b;
            // (2026-12-26, ideas-B 8) several names, or one that is repeated; "C maj7" is one name with a space in it
            if (r > 0 && name.isNotEmpty())
            {
                auto line = Chords::parseLine (typed);
                bool one = true;
                if (! line.wrong.isEmpty() && ChordAI::parseChord (name.toStdString(), rt, q, b, &one) && one) line = Chords::parseLine (name);
                const bool split = typed.containsAnyOf (" ,;|\t");
                if (! line.wrong.isEmpty() && (split || r == 2))
                {
                    askChord (idx, beat, typed, "\"" + line.wrong.joinIntoString ("\", \"") + "\"" + (line.wrong.size() > 1 ? " are not chord names" : " is not a chord name") + ". Nothing was written.");
                    return;
                }
                if (line.several() || (r == 2 && ! line.bars.empty())) { writeProgression (line, beat, r == 2 ? end : 0.0, typed, endName); return; }
                if (line.bars.empty() && split) return;                 // (only signs)
            }
            if (r == 1 && name.isNotEmpty())
            {
                bool known = true;
                if (! ChordAI::parseChord (name.toStdString(), rt, q, b, &known) || ! known)      // (2026-12-26, midi-21: C13 became C without a word)
                {
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Chord", "\"" + name + "\" is not a chord name. Examples: C, Am, F#m7, Bb, G7, Cmaj7, Bdim, Bm7b5, Caug, C6, Cadd9, C9, Dsus4, G7sus4, E5, C/E");
                    return;
                }
                name = ChordAI::chordNameAs (name.toStdString(), rt, q, b);          // written the standard way
                auto& um = ed.getUndoManager();
                um.beginNewTransaction ("Chord " + name);
                if (idx >= 0) Chords::list (ed, false).getChild (idx).setProperty (Chords::nameID, name, &um).setProperty (Chords::confID, 1.0, &um);
                else
                {
                    // to the end of the bar (2026-12-26, midi-6: of the time signature's), or to the next chord (midi-34)
                    double end = Tools::barAtBeat (ed.tempoSequence, beat).end;
                    for (auto other : Chords::list (ed, false)) if (const double o = other[Chords::beatID]; o > beat + 1.0e-6) end = jmin (end, o);
                    // (a chord that ends inside this beat: from its end)
                    double from = beat;
                    for (auto other : Chords::list (ed, false)) if (const double o = (double) other[Chords::beatID] + (double) other[Chords::lenID]; (double) other[Chords::beatID] <= beat && o > from && o < beat + 1.0) from = o;
                    Chords::add (ed, from, jmax (0.25, end - from), name);
                }
                Players::refreshAll (ed);
                repaint();
            }
        }), true);
    }

    void writeProgression (const Chords::Line& line, double beat, double end, const String& typed, const String& endName)
    {
        auto& ed = project.getEdit();
        ed.getUndoManager().beginNewTransaction ("Chords " + typed.substring (0, 40));
        double to = 0;
        const int n = Chords::writeLine (ed, line, beat, end, to);
        if (n < 0) { askChord (-1, beat, typed, "There are more chords in one bar than it has beats. Nothing was written."); return; }
        const int players = Players::refreshAll (ed);
        selected = -1;
        auto& ts = ed.tempoSequence;
        const int first = Tools::barAtBeat (ts, beat).number, last = Tools::barAtBeat (ts, jmax (0.0, to - 0.01)).number;
        status (String (n) + (n == 1 ? " chord, " : " chords, ") + (first == last ? "bar " + String (first) : "bars " + String (first) + " - " + String (last))
                + (end > 0 ? ", to the end of " + endName : String()) + (players > 0 ? "; " + String (players) + (players == 1 ? " player follows" : " players follow") : String()));
    }

private:
    Project& project;
    ArrangeView& view;
    int selected = -1, dragIdx = -1, dragX = 0;
    bool dragStarted = false, nextTouched = false;
    double nextStart = 0;           // (the chord after the dragged edge: where it began, and whether the two touched)
    String lastKey;

    ValueTree nextOf (int idx) const
    {
        auto l = Chords::list (project.getEdit(), false);
        auto end = (double) l.getChild (idx)[Chords::beatID] + (double) l.getChild (idx)[Chords::lenID];
        ValueTree best;
        for (auto ch : l)
            if ((double) ch[Chords::beatID] >= end - 1.0e-6 && (! best.isValid() || (double) ch[Chords::beatID] < (double) best[Chords::beatID])) best = ch;
        return best;
    }

    int chordAt (int x) const
    {
        auto& edit = project.getEdit();
        auto beat = edit.tempoSequence.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x)))).inBeats();
        auto l = Chords::list (edit, false);
        for (int i = 0; i < l.getNumChildren(); ++i)
        {
            auto ch = l.getChild (i);
            auto b = (double) ch[Chords::beatID];
            if (beat >= b && beat < b + (double) ch[Chords::lenID]) return i;
        }
        return -1;
    }

    void showMenu (int idx)
    {
        PopupMenu m;
        m.addItem ("Detect Chords from the Selected Audio Clips (or the selected track)", [this] { if (onDetect) onDetect(); });
        auto hasChords = Chords::list (project.getEdit(), false).getNumChildren() > 0;
        auto target = project.selectedAudioTrack();
        // players: a new track (4OSC sound) playing the chords in a style; rewritten whenever the chords change
        PopupMenu players;
        for (auto role : { ChordPlay::Role::bass, ChordPlay::Role::piano, ChordPlay::Role::pluck, ChordPlay::Role::arp })
        {
            PopupMenu sub;
            auto list = ChordPlay::styles (role);
            for (int k = 0; k < (int) list.size(); ++k)
                sub.addItem (list[(size_t) k].name, hasChords, false, [this, role, k] { status (Players::create (project.getEdit(), role, k)); });
            players.addSubMenu (ChordPlay::roleName (role), sub, hasChords);
        }
        m.addSubMenu ("Add a Player (follows the chords)", players, hasChords);
        // the selected MIDI clip as the pattern: its rhythm and shape, played over every chord
        te::MidiClip* patClip = nullptr;
        for (auto c : project.getSelection().getItemsOfType<te::MidiClip>()) { patClip = c; break; }
        PopupMenu pat;
        for (auto role : { ChordPlay::Role::bass, ChordPlay::Role::piano, ChordPlay::Role::pluck, ChordPlay::Role::arp })
            pat.addItem (ChordPlay::roleName (role), hasChords && patClip != nullptr, false, [this, role]
            {
                for (auto c : project.getSelection().getItemsOfType<te::MidiClip>()) { status (Players::createFromClip (*c, role)); break; }
            });
        m.addSubMenu ("Selected MIDI Clip as a Pattern for", pat, hasChords && patClip != nullptr);
        m.addItem ("Update Players to the Chords", hasChords, false, [this]
        {
            auto& ed = project.getEdit();
            ed.getUndoManager().beginNewTransaction ("Update players");
            status (String (Players::refreshAll (ed)) + " player clip(s) rewritten");
        });
        m.addSeparator();
        if (target != nullptr && ! TrackHelpers::isInstrumentTrack (*target)) target = nullptr;       // (2026-12-26, midi-35: a MIDI clip on an audio track is silent)
        m.addItem ("Chords to MIDI clip on the selected instrument track", hasChords && target != nullptr, false, [this] { if (auto t = project.selectedAudioTrack()) Chords::toMidi (*t, false); });
        m.addItem ("Bass line to MIDI clip on the selected instrument track", hasChords && target != nullptr, false, [this] { if (auto t = project.selectedAudioTrack()) Chords::toMidi (*t, true); });
        m.addSeparator();
        if (idx >= 0)
        {
            m.addItem ("Delete This Chord", [this, idx]
            {
                auto& ed = project.getEdit();
                ed.getUndoManager().beginNewTransaction ("Delete chord");
                Chords::list (ed, false).removeChild (idx, &ed.getUndoManager());
                Players::refreshAll (ed);
                if (const auto s = Players::leftAlone (ed); s.isNotEmpty()) status (s);
                selected = -1; repaint();
            });
            PopupMenu tr;
            for (int st : { -2, -1, 1, 2 })
                tr.addItem ((st > 0 ? "+" : "") + String (st) + " semitone" + (std::abs (st) > 1 ? "s" : ""), [this, st] { transposeAll (st); });
            m.addSubMenu ("Transpose All Chords", tr);
        }
        m.addItem ("Clear Chord Track", [this] { project.getEdit().getUndoManager().beginNewTransaction ("Clear chords"); Chords::clear (project.getEdit()); selected = -1; repaint();
            if (const auto s = Players::leftAlone (project.getEdit()); s.isNotEmpty()) status (s); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void transposeAll (int st)
    {
        auto& ed = project.getEdit();
        auto& um = ed.getUndoManager();
        um.beginNewTransaction ("Transpose chords");
        for (auto ch : Chords::list (ed, false))
        {
            int r, q, b;
            if (! ChordAI::parseChord (ch[Chords::nameID].toString().toStdString(), r, q, b)) continue;
            ch.setProperty (Chords::nameID, String (ChordAI::chordName ((r + st + 12) % 12, q, b >= 0 ? (b + st + 12) % 12 : -1)), &um);
        }
        Players::refreshAll (ed);
        repaint();
    }
};
