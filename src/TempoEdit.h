#pragma once
// (2026-11-14, review Q1) ONE rule for every tempo and time-signature edit, wherever it is made (the tempo field, the
// tempo lane - drag, move, add, remove -, the time-signature menus, Tempo Match, "set project tempo from this clip",
// Import from Project):
//   - musical content keeps its bar and beat: MIDI and step clips, audio that follows the tempo, markers, arranger
//     sections, chords, the track automation and the loop range;
//   - recorded audio (not following the tempo) keeps its time - a vocal take stays exactly where it was sung.
// Before, each path did something else: the engine's remap moved recorded audio to keep its bar (a vocal left the
// instrumental), the tempo field moved only MIDI (automation, markers and the loop stayed behind), and moving or
// removing a tempo change or a time signature moved nothing at all.
//   - (2026-12-26, c2-1) a time signature moves only the bar lines: everything keeps its TIME and its speed. The engine's beat is the
//     note under the signature's line (an eighth in 6/8), so with another one there the beat numbers of everything after it are written
//     anew (BeatMap): notes, loops, tempo points, later signatures, keys, sections, chords, swing and Quantize.
// Use:   TempoEdit::change (edit, [&] { ...the tempo / time-signature edit, with the engine's remap OFF... });
#include "Common.h"

namespace TempoEdit
{
    //==============================================================================
    // (2026-12-26, c2-1) old beat -> new beat, the place in quarter notes stays
    struct BeatMap
    {
        struct Sig { double beat; int den; };
        struct Part { double from, to, k; };              // from this old beat on: to + (b - from) * k
        std::vector<Part> parts;
        bool same = true;

        const Part& partAt (double b) const
        {
            size_t i = parts.size() - 1;
            while (i > 0 && parts[i].from > b) --i;
            return parts[i];
        }
        double operator() (double b) const { if (same) return b; auto& p = partAt (b); return p.to + (b - p.from) * p.k; }
        double factorAt (double b) const { return same ? 1.0 : partAt (b + 1.0e-6).k; }        // (of what begins there)
        std::vector<double> cuts (double a, double b) const                                     // where the factor changes inside a .. b
        {
            std::vector<double> out;
            for (size_t i = 1; i < parts.size() && ! same; ++i) if (parts[i].from > a + 1.0e-4 && parts[i].from < b - 1.0e-4) out.push_back (parts[i].from);
            return out;
        }

        static double quarterAt (const std::vector<Sig>& s, double beat)
        {
            double q = 0;
            for (size_t i = 0; i < s.size(); ++i)
            {
                if (i + 1 < s.size() && beat > s[i + 1].beat) { q += (s[i + 1].beat - s[i].beat) * 4.0 / s[i].den; continue; }
                return q + (beat - s[i].beat) * 4.0 / s[i].den;
            }
            return beat;
        }
        // (2026-12-26, app3-13) and back: the beat at so many quarter notes
        static double beatAt (const std::vector<Sig>& s, double quarter)
        {
            double q = 0;
            for (size_t i = 0; i < s.size(); ++i)
            {
                const double beat = s[i].beat + (quarter - q) * s[i].den / 4.0;
                if (i + 1 >= s.size() || beat <= s[i + 1].beat) return beat;
                q += (s[i + 1].beat - s[i].beat) * 4.0 / s[i].den;
            }
            return quarter;
        }
        // (both begin at beat 0)
        static BeatMap between (const std::vector<Sig>& was, const std::vector<Sig>& now)
        {
            BeatMap m;
            struct At { double q, beat; int den; };
            auto list = [] (const std::vector<Sig>& s) { std::vector<At> l; double q = 0; for (size_t i = 0; i < s.size(); ++i) { if (i > 0) q += (s[i].beat - s[i - 1].beat) * 4.0 / s[i - 1].den; l.push_back ({ q, s[i].beat, s[i].den }); } return l; };
            const auto a = list (was), b = list (now);
            if (a.empty() || b.empty()) { m.parts.push_back ({ 0, 0, 1 }); return m; }
            std::vector<double> qs; for (auto& x : a) qs.push_back (x.q); for (auto& x : b) qs.push_back (x.q);
            std::sort (qs.begin(), qs.end());
            auto in = [] (const std::vector<At>& l, double q) -> const At& { size_t i = l.size() - 1; while (i > 0 && l[i].q > q + 1.0e-9) --i; return l[i]; };
            double last = -1;
            for (auto q : qs)
            {
                if (last >= 0 && q - last < 1.0e-9) continue;
                last = q;
                auto &x = in (a, q), &y = in (b, q);
                const Part p { x.beat + (q - x.q) * x.den / 4.0, y.beat + (q - y.q) * y.den / 4.0, (double) y.den / x.den };
                if (! m.parts.empty() && m.parts.back().k == p.k) continue;
                m.parts.push_back (p);
                if (p.k != 1.0) m.same = false;
            }
            return m;
        }
        static std::vector<Sig> sigsOf (const ValueTree& tempoSequence)
        {
            std::vector<Sig> out;
            for (auto c : tempoSequence)
                if (c.hasType (te::IDs::TIMESIG)) out.push_back ({ out.empty() ? 0.0 : (double) c[te::IDs::startBeat], jmax (1, (int) c.getProperty (te::IDs::denominator, 4)) });
            if (out.empty()) out.push_back ({ 0.0, 4 });
            return out;
        }
    };

    // what a clip holds in beats, written anew. at: a beat of its content -> the new one; k: the factor of lengths; curve: a beat of its
    // take volume / pan / pitch lines; played: note start and length as they sound (when Quantize or swing cannot go with it)
    inline const Identifier beatScaleID ("maxBeatScale");      // engine beats in a quarter note of a clip or pattern that is written again by the app (none = 1)
    using BeatFn = std::function<double (double)>;
    inline void mapContent (ValueTree clip, double k, const BeatFn& at, const BeatFn& curve, UndoManager* um,
                            const std::function<std::pair<double, double> (double, double)>& played = {})
    {
        auto set = [um] (ValueTree v, const Identifier& id, double x) { if ((double) v[id] != x) v.setProperty (id, x, um); };
        auto scale = [&] (ValueTree v, const Identifier& id, double f) { if (v.hasProperty (id) && (double) v[id] != 0.0) set (v, id, (double) v[id] * f); };
        auto sequence = [&] (ValueTree s)
        {
            for (auto n : s)
            {
                if (n.hasType (te::IDs::CONTROL)) { set (n, te::IDs::b, jmax (0.0, at ((double) n[te::IDs::b]))); continue; }
                if (n.hasType (te::IDs::SYSEX))   { set (n, te::IDs::time, jmax (0.0, at ((double) n[te::IDs::time]))); continue; }
                if (! n.hasType (te::IDs::NOTE)) continue;
                std::pair<double, double> note { (double) n[te::IDs::b], (double) n[te::IDs::l] };
                if (played) note = played (note.first, note.second);
                const double b = at (note.first), e = at (note.first + note.second);
                for (auto x : n) if (x.hasProperty (te::IDs::b)) set (x, te::IDs::b, at (note.first + (double) x[te::IDs::b]) - b);      // (expression inside a note)
                set (n, te::IDs::b, jmax (0.0, b));
                if (k != 1.0 && clip.hasProperty (IDs::patternId)) n.setProperty (beatScaleID, (double) n.getProperty (beatScaleID, 1.0) * k, um);      // (PatternModel::mendScale)
                if (note.second > 0.0) set (n, te::IDs::l, jmax (1.0e-6, e - b));
            }
        };
        for (auto c : clip)
        {
            if (c.hasType (te::IDs::SEQUENCE)) sequence (c);
            else if (c.hasType (te::IDs::TAKES)) { for (auto t : c) if (t.hasType (te::IDs::SEQUENCE)) sequence (t); }
            else if (c.hasType (te::IDs::COMPS) && clip.hasType (te::IDs::MIDICLIP)) { for (auto t : c) for (auto x : t) scale (x, te::IDs::endTime, k); }
            else if (c.hasType (te::IDs::LOOPINFO)) { if (const int d = c[te::IDs::denominator]; d > 0 && k != 1.0) c.setProperty (te::IDs::denominator, jmax (1, roundToInt (d * k)), um); }
            else if (c.hasType (te::IDs::AUTOMATIONCURVES))
                for (auto m : c) for (auto cv : m) if (cv.hasType (te::IDs::AUTOMATIONCURVE))
                    for (auto p : cv) if (p.hasProperty (te::IDs::t)) set (p, te::IDs::t, curve ((double) p[te::IDs::t]));
        }
        for (auto& id : { te::IDs::loopStartBeats, te::IDs::loopLengthBeats }) scale (clip, id, k);
        if (clip.hasType (te::IDs::MIDICLIP)) scale (clip, te::IDs::originalLength, k);
        if (k != 1.0 && (clip.hasProperty (IDs::patternId) || clip.hasProperty ("maxChordPlayer"))) clip.setProperty (beatScaleID, (double) clip.getProperty (beatScaleID, 1.0) * k, um);
    }

    // a clip's Quantize ("1/4 beat") for beats k times as many; empty = the engine has no such one
    inline double quantBeats (const String& type)
    {
        if (type == "(none)" || type.isEmpty()) return 0.0;
        const auto n = type.upToFirstOccurrenceOf (" ", false, false);
        return n.containsChar ('/') ? n.upToFirstOccurrenceOf ("/", false, false).getDoubleValue() / jmax (1.0, n.fromFirstOccurrenceOf ("/", false, false).getDoubleValue()) : n.getDoubleValue();
    }
    inline String quantFor (double beats)
    {
        for (auto* t : { "1/64 beat", "1/32 beat", "1/24 beat", "1/16 beat", "1/12 beat", "1/9 beat", "1/8 beat", "1/6 beat", "1/4 beat", "1/3 beat", "1/2 beat",
                         "2/3 beat", "1 beat", "4/3 beat", "2 beats", "4 beats" })
            if (std::abs (quantBeats (t) - beats) < 1.0e-9) return t;
        return {};
    }

    inline void mapQuantize (ValueTree clip, double k, UndoManager* um = nullptr)          // (no um: of a clip that is not in the song yet)
    {
        auto q = clip.getChildWithName (te::IDs::QUANTISATION);
        if (const double grid = quantBeats (q[te::IDs::type].toString()); grid > 0.0 && k != 1.0)
            if (const auto to = quantFor (grid * k); to.isNotEmpty()) q.setProperty (te::IDs::type, to, um);
    }

    // (2026-12-26, c2-1) the engine took a clip's offset for quarter notes and used it as beats: in 6/8 a clip trimmed at its left played another
    // part of its content than the one shown. That is right now; a project from before is changed on opening so that it sounds as it did
    inline const Identifier offsetsID ("maxBeatOffsets");
    inline void keepOldOffsets (ValueTree root, const ValueTree& tempoSequence)
    {
        std::vector<te::tempo::TempoChange> tempos; std::vector<te::tempo::TimeSigChange> sigs;
        bool plain = true;
        for (auto c : tempoSequence)
        {
            const auto at = te::BeatPosition::fromBeats ((double) c[te::IDs::startBeat]);
            if (c.hasType (te::IDs::TEMPO)) tempos.push_back ({ tempos.empty() ? te::BeatPosition() : at, jmax (1.0, (double) c.getProperty (te::IDs::bpm, 120.0)), (float) c[te::IDs::curve] });
            if (c.hasType (te::IDs::TIMESIG))
            {
                sigs.push_back ({ sigs.empty() ? te::BeatPosition() : at, jmax (1, (int) c.getProperty (te::IDs::numerator, 4)), jmax (1, (int) c.getProperty (te::IDs::denominator, 4)), false });
                plain = plain && sigs.back().denominator == 4;
            }
        }
        if (plain || tempos.empty() || sigs.empty()) return;
        const te::tempo::Sequence seq (tempos, sigs, te::tempo::LengthOfOneBeat::dependsOnTimeSignature);
        std::function<void (ValueTree)> walk = [&] (ValueTree v)
        {
            for (auto c : v)
            {
                if (te::Clip::isClipState (c))
                {
                    const double off = c[te::IDs::offset];
                    const bool musical = c.hasType (te::IDs::MIDICLIP) || (c.hasType (te::IDs::AUDIOCLIP) && (bool) c[te::IDs::autoTempo]);
                    if (off == 0.0 || ! musical) continue;
                    const int den = seq.getTimeSignatureAt (te::TimePosition::fromSeconds ((double) c[te::IDs::start])).denominator;
                    if (den != 4) c.setProperty (te::IDs::offset, off * 4.0 / jmax (1, den), nullptr);
                }
                else if (te::TrackList::isTrack (c)) walk (c);
            }
        };
        walk (root);
    }
    inline void keepOldOffsets (ValueTree edit)
    {
        if (! edit.isValid() || edit.hasProperty (offsetsID)) return;
        keepOldOffsets (edit, edit.getChildWithName (te::IDs::TEMPOSEQUENCE));
        edit.setProperty (offsetsID, 1, nullptr);
    }

    //==============================================================================
    struct Snapshot
    {
        // offsetBeats: from the song's beats; ownOffset: what the engine plays from (the offset at the tempo of the clip's start); fixed: recorded audio
        struct ClipKeep { te::Clip::Ptr clip; double startBeat, endBeat, offsetBeats, ownOffset; bool moved = false, fixed = false; };
        struct Point { double beat; float value, curve; };
        struct AutoKeep { te::AutomatableParameter::Ptr param; std::vector<Point> points; };
        std::vector<ClipKeep> clips;
        std::vector<AutoKeep> autos;
        double loopStart = 0, loopEnd = 0;
        bool haveLoop = false;
        struct Event { ValueTree tree; double beat, bpm, curve; };      // a tempo point, a signature or a key
        std::vector<Event> tempos, sigs, keys;
        std::vector<BeatMap::Sig> beats;
        int denAt (double b) const { int d = 4; for (auto& x : beats) if (x.beat <= b + 1.0e-6) d = x.den; return d; }
    };

    // follows the bars and beats (true) or keeps its time (false: recorded audio)
    inline bool isMusical (te::Clip& c)
    {
        if (auto* a = dynamic_cast<te::AudioClipBase*> (&c)) return a->getAutoTempo();
        return true;
    }

    // (2026-12-26, app10-2) a clip moved in time: where the beat is another note (from a 6/8 part into a 4/4 part) it goes on as fast as before.
    // Every move of a clip goes through this
    inline void moveTo (te::Clip& c, te::TimePosition to)
    {
        auto den = [&c] { return jmax (1, c.edit.tempoSequence.getTimeSigAt (c.getPosition().getStart() + te::TimeDuration::fromSeconds (1.0e-6)).denominator.get()); };
        const int was = den();
        c.setStart (to, false, true);
        const double k = (double) den() / was;
        if (k == 1.0 || ! isMusical (c)) return;
        const auto scaled = [k] (double x) { return x * k; };
        mapContent (c.state, k, scaled, scaled, &c.edit.getUndoManager());
        mapQuantize (c.state, k, &c.edit.getUndoManager());
    }

    inline Array<te::AutomatableParameter*> allParams (te::Edit& e)
    {
        Array<te::AutomatableParameter*> ps;
        for (auto* p : e.getAllAutomatableParams (true)) ps.addIfNotAlreadyThere (p);
        for (auto* t : te::getAllTracks (e))
            for (auto* p : t->getAllAutomatableParams()) ps.addIfNotAlreadyThere (p);
        return ps;
    }

    inline std::vector<BeatMap::Sig> sigsNow (te::Edit& e)
    {
        std::vector<BeatMap::Sig> out;
        const bool byNote = e.engine.getEngineBehaviour().lengthOfOneBeatDependsOnTimeSignature();
        for (auto* t : e.tempoSequence.getTimeSigs()) out.push_back ({ t->startBeatNumber.get().inBeats(), byNote ? jmax (1, t->denominator.get()) : 4 });
        return out;
    }

    inline Snapshot take (te::Edit& e)
    {
        Snapshot s;
        auto& ts = e.tempoSequence;
        auto beatOf = [&ts] (te::TimePosition t) { return ts.toBeats (t).inBeats(); };
        for (auto* tr : te::getClipTracks (e))
            for (auto* c : tr->getClips())
                {
                    auto p = c->getPosition();
                    const double sb = beatOf (p.getStart());
                    s.clips.push_back ({ c, sb, beatOf (p.getEnd()), sb - beatOf (p.getStart() - p.getOffset()), c->getOffsetInBeats().inBeats(), false, ! isMusical (*c) });
                }
        for (auto* t : ts.getTempos())   s.tempos.push_back ({ t->state, t->startBeatNumber.get().inBeats(), t->getBpm(), (double) t->getCurve() });
        for (auto* t : ts.getTimeSigs()) s.sigs.push_back ({ t->state, t->startBeatNumber.get().inBeats(), 0.0, 0.0 });
        for (auto* t : e.pitchSequence.getPitches()) s.keys.push_back ({ t->state, t->startBeat.get().inBeats(), 0.0, 0.0 });
        s.beats = sigsNow (e);
        for (auto* ap : allParams (e))
        {
            if (ap == nullptr) continue;
            auto& curve = ap->getCurve();
            const int n = curve.getNumPoints();
            if (n == 0 || curve.getPoint (0).time.isBeats()) continue;    // a curve kept in beats needs nothing
            Snapshot::AutoKeep k { ap, {} };
            for (int i = 0; i < n; ++i)
                k.points.push_back ({ beatOf (curve.getPointTime (i)), curve.getPointValue (i), curve.getPointCurve (i) });
            s.autos.push_back (std::move (k));
        }
        auto loop = e.getTransport().getLoopRange();
        if (! loop.isEmpty()) { s.haveLoop = true; s.loopStart = beatOf (loop.getStart()); s.loopEnd = beatOf (loop.getEnd()); }
        return s;
    }

    // (2026-12-26, c2-11) the cycle is not in the engine's undo history: it goes back with the step that moved it (not when it was set anew since)
    struct LoopAction : public UndoableAction
    {
        LoopAction (te::Edit& ed, te::TimeRange a, te::TimeRange b) : edit (ed), from (a), to (b) {}
        bool perform() override { edit.getTransport().setLoopRange (to); return true; }
        bool undo() override
        {
            const auto now = edit.getTransport().getLoopRange();
            if (std::abs ((now.getStart() - to.getStart()).inSeconds()) < 1.0e-6 && std::abs ((now.getEnd() - to.getEnd()).inSeconds()) < 1.0e-6) edit.getTransport().setLoopRange (from);
            return true;
        }
        int getSizeInUnits() override { return 1; }
        te::Edit& edit;
        const te::TimeRange from, to;
    };

    inline std::function<void (te::Edit&)>& afterChange() { static std::function<void (te::Edit&)> f; return f; }     // (the grooves follow the signature)
    inline std::function<int (te::Edit&, const String&)>& grooveSteps() { static std::function<int (te::Edit&, const String&)> f; return f; }      // (a groove's notes per beat in the signature now; 0 = it does not follow)
    // the grooves are not in the undo history either: they are fitted again when the step is undone or done again
    struct FitAction : public UndoableAction
    {
        explicit FitAction (te::Edit& e) : edit (e) {}
        static void later (const te::SafeSelectable<te::Edit>& e) { MessageManager::callAsync ([e] { if (auto* x = e.get()) if (afterChange()) afterChange() (*x); }); }
        bool perform() override { later (edit); return true; }
        bool undo() override    { later (edit); return true; }
        int getSizeInUnits() override { return 1; }
        te::SafeSelectable<te::Edit> edit;
    };

    // the tempo points, signatures and keys that were there before the edit keep their place in quarter notes; what the edit has put in or moved itself
    // stands in the new beats already
    inline BeatMap mapSequence (te::Edit& e, const Snapshot& s)
    {
        auto& ts = e.tempoSequence;
        const auto old = [] (const std::vector<Snapshot::Event>& l, const ValueTree& v, double beat)
        { for (auto& x : l) if (x.tree == v) return std::abs (x.beat - beat) < 1.0e-9; return false; };
        const bool byNote = e.engine.getEngineBehaviour().lengthOfOneBeatDependsOnTimeSignature();
        std::vector<BeatMap::Sig> now;
        double q = 0;
        const auto sigs = ts.getTimeSigs();
        for (int i = 0; i < sigs.size(); ++i)
        {
            auto* t = sigs[i];
            double b = t->startBeatNumber.get().inBeats();
            const int den = byNote ? jmax (1, t->denominator.get()) : 4;
            if (i > 0)
            {
                const auto prev = now.back();
                if (old (s.sigs, t->state, b))
                {
                    // (never less than one beat after the one before it: the engine would move it when the project is opened)
                    const double to = jmax (prev.beat + 1.0, prev.beat + (BeatMap::quarterAt (s.beats, b) - q) * prev.den / 4.0);
                    if (std::abs (to - b) > 1.0e-9) t->startBeatNumber = te::BeatPosition::fromBeats (to);
                    b = to;
                }
                q += (b - prev.beat) * 4.0 / prev.den;
            }
            now.push_back ({ b, den });
        }
        const auto map = BeatMap::between (s.beats, now);
        if (map.same) return map;
        const auto tempos = ts.getTempos();
        for (int i = 0; i < tempos.size(); ++i)
        {
            auto* t = tempos[i];
            const double b = t->startBeatNumber.get().inBeats();
            if (! old (s.tempos, t->state, b)) continue;
            // a ramp is made of steps, 4 in a beat: from now on so many in a quarter note, or what comes after it would move by some ms
            if (auto* next = tempos[i + 1]; next != nullptr && std::abs (t->getCurve()) < 1.0f && ! t->state.hasProperty ("maxRampSteps"))
                if (const double end = next->startBeatNumber.get().inBeats(); map.factorAt (b) != 1.0 || ! map.cuts (b, end).empty())
                    t->state.setProperty ("maxRampSteps", (double) s.denAt (b), &e.getUndoManager());
        }
        for (auto* t : tempos)
            if (const double b = t->startBeatNumber.get().inBeats(); old (s.tempos, t->state, b) && std::abs (map (b) - b) > 1.0e-9) t->startBeatNumber = te::BeatPosition::fromBeats (map (b));
        const auto keys = e.pitchSequence.getPitches();
        for (auto* t : keys)
            if (const double b = t->startBeat.get().inBeats(); old (s.keys, t->state, b) && std::abs (map (b) - b) > 1.0e-9) t->startBeat = te::BeatPosition::fromBeats (map (b));
        return map;
    }

    // a looped clip, and audio that follows the tempo, has one speed: over the place where the beat becomes another note it is cut in two there
    inline void cutAtChanges (Snapshot& s, const BeatMap& map)
    {
        for (size_t i = 0; i < s.clips.size(); ++i)
        {
            const auto keep = s.clips[i];
            const auto cuts = map.cuts (keep.startBeat, keep.endBeat);
            auto* c = keep.clip.get();
            auto* audio = dynamic_cast<te::AudioClipBase*> (c);
            if (cuts.empty() || c == nullptr || keep.fixed || c->getClipTrack() == nullptr || (audio == nullptr && ! c->isLooping()) || (audio != nullptr && audio->isUsingARA())) continue;
            const auto pos = c->getPosition();
            // (a place inside the clip as it lies now; both parts are put right in restore)
            const auto mid = pos.getStart() + pos.getLength() * jlimit (0.001, 0.999, (cuts[0] - keep.startBeat) / (keep.endBeat - keep.startBeat));
            const double loop = c->isLooping() ? c->getLoopLengthBeats().inBeats() : 0.0;
            if (auto* second = c->getClipTrack()->splitClip (*c, mid))
            {
                double own = keep.ownOffset + cuts[0] - keep.startBeat;
                if (loop > 1.0e-6) { own = std::fmod (own, loop); if (loop - own < 1.0e-6) own = 0.0; }
                s.clips[i].endBeat = cuts[0]; s.clips[i].moved = true;
                s.clips.push_back ({ second, cuts[0], keep.endBeat, own, own, true, false });
            }
        }
    }

    inline void mapClips (te::Edit& e, const Snapshot& s, const BeatMap& map)
    {
        auto* um = &e.getUndoManager();
        for (auto& keep : s.clips)
        {
            auto* c = keep.clip.get();
            if (c == nullptr || c->getTrack() == nullptr) continue;
            const double k = map.factorAt (keep.startBeat), content = keep.startBeat - keep.ownOffset, shift = map (keep.startBeat) - keep.startBeat * k;
            const bool one = map.cuts (keep.startBeat, keep.endBeat).empty() || c->isLooping();
            // (what lies before the clip's start goes by the speed of its start)
            const BeatFn at = [&, k, one] (double b)
            {
                if (one || content + b <= keep.startBeat) return b * k;
                return keep.ownOffset * k + map (content + b) - map (keep.startBeat);
            };
            const double lineStart = keep.startBeat - keep.offsetBeats;
            const bool oneLine = c->isLooping() || map.cuts (lineStart, keep.endBeat).empty();
            const BeatFn curve = [&, k, oneLine] (double b) { return oneLine ? b * k : map (lineStart + b) - map (lineStart); };

            std::function<std::pair<double, double> (double, double)> played;
            if (auto* m = dynamic_cast<te::MidiClip*> (c))
            {
                auto& quant = m->getQuantisation();
                const auto type = quant.getType (false);
                const double grid = quantBeats (type);
                auto* groove = m->getGrooveTemplate().isNotEmpty() ? e.engine.getGrooveTemplateManager().getTemplateByName (m->getGrooveTemplate()) : nullptr;
                if (groove != nullptr && groove->isEmpty()) groove = nullptr;
                auto whole = [] (double x) { return std::abs (x - std::round (x)) < 1.0e-6; };
                const auto newType = grid > 0 ? quantFor (grid * k) : String();
                bool bake = grid > 0 && (! one || newType.isEmpty() || ! whole (shift / (grid * k)));
                if (groove != nullptr)
                {
                    const int was = groove->getNotesPerBeat(), fitted = grooveSteps() ? grooveSteps() (e, m->getGrooveTemplate()) : 0, now = fitted > 0 ? fitted : was;
                    bake = bake || ! one || std::abs (now * k - was) > 1.0e-9 || ! whole (shift * now / jmax (1, groove->getNumberOfNotes()));
                }
                if (bake)
                    // Quantize and swing count from the song's start in one kind of beat: here they cannot say the same any more, so the notes are written as they sound
                    played = [&, groove, content] (double b, double l)
                    {
                        const auto g = [&] (double x) { return groove != nullptr ? groove->beatsTimeToGroovyTime (te::BeatPosition::fromBeats (x), m->getGrooveStrength()).inBeats() : x; };
                        const double on = quant.roundBeatToNearest (te::BeatPosition::fromBeats (content + b)).inBeats();
                        const double a = g (on), z = g (on + l);
                        return std::pair<double, double> { a - content, jmax (0.001, z - a) };
                    };
                mapContent (c->state, k, at, curve, um, played);
                if (bake)
                {
                    if (grid > 0) quant.setType ("(none)");
                    if (groove != nullptr) { m->setGrooveTemplate ({}); m->state.setProperty ("maxOwnGroove", true, um); }
                }
                else if (grid > 0 && newType != type) quant.setType (newType);
            }
            else mapContent (c->state, k, at, curve, um);
            if (const auto span = c->state["maxPlayerSpan"].toString(); span.isNotEmpty())
                c->state.setProperty ("maxPlayerSpan", String (map (span.upToFirstOccurrenceOf ("|", false, false).getDoubleValue()), 6) + "|" + String (map (span.fromFirstOccurrenceOf ("|", false, false).getDoubleValue()), 6), um);
        }
    }

    // the sections, the chords and the Step Rack's patterns
    inline void mapLists (te::Edit& e, const BeatMap& map)
    {
        auto* um = &e.getUndoManager();
        auto spans = [&] (const char* list, const char* start, const char* length)
        {
            for (auto c : e.state.getChildWithName (list))
            {
                const double b = c[start], to = map (b), len = map (b + (double) c[length]) - to;
                if (std::abs (to - b) > 1.0e-9) c.setProperty (start, to, um);
                if (std::abs (len - (double) c[length]) > 1.0e-9) c.setProperty (length, len, um);
            }
        };
        spans ("MAXARRANGER", "startBeat", "lenBeats");
        spans ("MAXCHORDS", "beat", "length");
        if (const double k = map.factorAt (0.0); k != 1.0)
            for (auto p : e.state.getChildWithName (IDs::MAXSTUDIO).getChildWithName (IDs::PATTERNS))
                p.setProperty (beatScaleID, (double) p.getProperty (beatScaleID, 1.0) * k, um);
    }

    // everything back onto its bar and beat (all = false: only the clips that were cut; nothing else has moved)
    inline void restore (te::Edit& e, const Snapshot& s, const BeatMap* map = nullptr, bool all = true)
    {
        auto& ts = e.tempoSequence;
        const bool scaled = map != nullptr && ! map->same;
        auto timeOf = [&] (double b) { return ts.toTime (te::BeatPosition::fromBeats (scaled ? (*map) (b) : b)); };
        auto* um = &e.getUndoManager();
        for (auto& k : s.clips)
        {
            if (k.fixed || k.clip == nullptr || k.clip->getTrack() == nullptr || ! (all || k.moved)) continue;
            const auto s0 = timeOf (k.startBeat), s1 = timeOf (k.endBeat);
            const auto off = scaled ? te::TimeDuration::fromSeconds (k.ownOffset * map->factorAt (k.startBeat) / jmax (1.0e-6, ts.getBeatsPerSecondAt (s0)))
                                    : s0 - timeOf (k.startBeat - k.offsetBeats);
            if (s1 > s0) k.clip->setPosition ({ { s0, s1 }, off });
        }
        if (! all) return;
        for (auto& a : s.autos)
        {
            auto& curve = a.param->getCurve();
            curve.clear (um);
            for (auto& p : a.points) curve.addPoint (timeOf (p.beat), p.value, p.curve, um);
        }
        if (s.haveLoop)
        {
            const te::TimeRange to { timeOf (s.loopStart), timeOf (s.loopEnd) }, now = e.getTransport().getLoopRange();
            if (std::abs ((now.getStart() - to.getStart()).inSeconds()) > 1.0e-9 || std::abs ((now.getEnd() - to.getEnd()).inSeconds()) > 1.0e-9) um->perform (new LoopAction (e, now, to));
        }
    }

    // (2026-12-26, app-1-16) not under a take: the song's time changes and the rest of it no longer fits. true = refused (and said)
    inline std::function<void()>& refused() { static std::function<void()> f; return f; }       // (set by the main window: the status line)
    inline bool lockedByTake (te::Edit& e)
    {
        if (! e.getTransport().isRecording()) return false;
        if (refused()) refused()();
        return true;
    }

    // the edit runs between the snapshot and the restore; it must not remap the edit itself (remap = false)
    inline void change (te::Edit& e, const std::function<void()>& edit)
    {
        if (lockedByTake (e)) return;
        auto s = take (e);
        edit();
        bool tempoMoved = e.tempoSequence.getNumTempos() != (int) s.tempos.size();
        for (int i = 0; i < e.tempoSequence.getNumTempos() && ! tempoMoved; ++i)
        {
            auto* t = e.tempoSequence.getTempo (i); auto& was = s.tempos[(size_t) i];
            tempoMoved = t->state != was.tree || t->startBeatNumber.get().inBeats() != was.beat || t->getBpm() != was.bpm || (double) t->getCurve() != was.curve;
        }
        const auto map = mapSequence (e, s);
        if (! map.same)
        {
            cutAtChanges (s, map);
            mapClips (e, s, map);
            mapLists (e, map);
        }
        // (only the signature was changed: every time stays the number it is)
        restore (e, s, &map, tempoMoved);
        if (afterChange()) afterChange() (e);
        if (! map.same) e.getUndoManager().perform (new FitAction (e));
    }

    // (2026-12-26, code-12) the engine's own limits, for every tempo field and lane (400 was taken and became 300)
    inline constexpr double minBpm = te::TempoSetting::minBPM, maxBpm = te::TempoSetting::maxBPM;

    // the bpm of a tempo point WITHOUT the engine's remap (for use inside change())
    inline void rawBpm (te::TempoSetting& t, double bpm) { t.set (t.getStartBeat(), jlimit (minBpm, maxBpm, bpm), t.getCurve(), false); }

    // the tempo of one tempo point, by the rule above
    inline void setBpm (te::Edit& e, te::TempoSetting& t, double bpm)
    {
        change (e, [&] { t.set (t.getStartBeat(), jlimit (minBpm, maxBpm, bpm), t.getCurve(), false); });
    }
}
