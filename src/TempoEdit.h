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
// Use:   TempoEdit::change (edit, [&] { ...the tempo / time-signature edit, with the engine's remap OFF... });
#include "Common.h"

namespace TempoEdit
{
    struct Snapshot
    {
        struct ClipKeep { te::Clip::Ptr clip; double startBeat, endBeat, offsetBeats; };
        struct Point { double beat; float value, curve; };
        struct AutoKeep { te::AutomatableParameter::Ptr param; std::vector<Point> points; };
        std::vector<ClipKeep> clips;
        std::vector<AutoKeep> autos;
        double loopStart = 0, loopEnd = 0;
        bool haveLoop = false;
    };

    // follows the bars and beats (true) or keeps its time (false: recorded audio)
    inline bool isMusical (te::Clip& c)
    {
        if (auto* a = dynamic_cast<te::AudioClipBase*> (&c)) return a->getAutoTempo();
        return true;
    }

    inline Array<te::AutomatableParameter*> allParams (te::Edit& e)
    {
        Array<te::AutomatableParameter*> ps;
        for (auto* p : e.getAllAutomatableParams (true)) ps.addIfNotAlreadyThere (p);
        for (auto* t : te::getAllTracks (e))
            for (auto* p : t->getAllAutomatableParams()) ps.addIfNotAlreadyThere (p);
        return ps;
    }

    inline Snapshot take (te::Edit& e)
    {
        Snapshot s;
        auto& ts = e.tempoSequence;
        auto beatOf = [&ts] (te::TimePosition t) { return ts.toBeats (t).inBeats(); };
        for (auto* tr : te::getClipTracks (e))
            for (auto* c : tr->getClips())
                if (isMusical (*c))
                {
                    auto p = c->getPosition();
                    const double sb = beatOf (p.getStart());
                    s.clips.push_back ({ c, sb, beatOf (p.getEnd()), sb - beatOf (p.getStart() - p.getOffset()) });
                }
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

    inline void restore (te::Edit& e, const Snapshot& s)
    {
        auto& ts = e.tempoSequence;
        auto timeOf = [&ts] (double b) { return ts.toTime (te::BeatPosition::fromBeats (b)); };
        auto* um = &e.getUndoManager();
        for (auto& k : s.clips)
        {
            if (k.clip == nullptr || k.clip->getTrack() == nullptr) continue;
            const auto s0 = timeOf (k.startBeat), s1 = timeOf (k.endBeat);
            const auto off = s0 - timeOf (k.startBeat - k.offsetBeats);
            if (s1 > s0) k.clip->setPosition ({ { s0, s1 }, off });
        }
        for (auto& a : s.autos)
        {
            auto& curve = a.param->getCurve();
            curve.clear (um);
            for (auto& p : a.points) curve.addPoint (timeOf (p.beat), p.value, p.curve, um);
        }
        if (s.haveLoop) e.getTransport().setLoopRange ({ timeOf (s.loopStart), timeOf (s.loopEnd) });
    }

    // the edit runs between the snapshot and the restore; it must not remap the edit itself (remap = false)
    inline std::function<void (te::Edit&)>& afterChange() { static std::function<void (te::Edit&)> f; return f; }     // (the grooves follow the signature)
    inline void change (te::Edit& e, const std::function<void()>& edit)
    {
        auto s = take (e);
        edit();
        restore (e, s);
        if (afterChange()) afterChange() (e);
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
