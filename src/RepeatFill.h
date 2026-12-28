#pragma once
#include "Arranger.h"
#include "RegionTools.h"

//==============================================================================
// (2026-12-26, ideas-B 2) Repeat to Fill: the selected clips, taken as one block, again and again up to the end of the arranger section
// they stand in; without a section up to the end of the cycle. The block is as long as Duplicate (Cmd+D) takes it: whole bars. The last
// copies are cut at the end, a track stops before a clip that is there already.
namespace RepeatFill
{
    constexpr int mostCopies = 4000;

    inline double blockBeats (te::TempoSequence& ts, double from, double to)
    {
        const auto bar = Tools::barAtBeat (ts, from);
        const double bpb = jmax (0.25, bar.end - bar.start), len = to - from;
        if (len < bpb - 1.0e-6) for (double f : { 0.25, 0.5 }) if (len <= bpb * f + 1.0e-6) return bpb * f;
        return jmax (1.0, std::ceil (len / bpb - 1.0e-6)) * bpb;
    }

    struct Result { Array<te::Clip::Ptr> made; int cut = 0; StringArray stopped; String error, end; };

    // the caller began the undo step (nothing is changed when `error` is set)
    inline Result run (te::Edit& e, const Array<te::Clip::Ptr>& clips, std::function<void()> begin)
    {
        Result r;
        auto& ts = e.tempoSequence;
        auto beat = [&ts] (double sec) { return ts.toBeats (te::TimePosition::fromSeconds (sec)).inBeats(); };
        auto secs = [&ts] (double b) { return ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds(); };
        using RegionTools::s0; using RegionTools::s1;
        const double eps = 1.0e-4;
        double from = 1.0e12, to = 0;
        for (auto& c : clips) { from = jmin (from, beat (s0 (*c))); to = jmax (to, beat (s1 (*c))); }
        if (clips.isEmpty()) { r.error = "Select the clips to repeat first"; return r; }
        const auto goal = Arranger::fillTarget (e, from);
        if (goal.end <= 0) { r.error = "Repeat to Fill needs a section or a cycle around the clips"; return r; }
        r.end = goal.name;
        const double step = blockBeats (ts, from, to);
        if (secs (from + step) >= goal.end - 0.005) { r.error = "The clips fill " + goal.name + " already"; return r; }

        // each track up to its own first clip that is not part of the block
        std::map<te::Track*, double> room;
        for (auto& c : clips)
        {
            auto* t = dynamic_cast<te::ClipTrack*> (c->getTrack());
            if (t == nullptr || room.count (t) != 0) continue;
            double first = 1.0e12, end = goal.end;
            for (auto& o : clips) if (o->getTrack() == t) first = jmin (first, secs (beat (s0 (*o)) + step));
            for (auto* o : t->getClips()) if (! clips.contains (te::Clip::Ptr (o)) && s1 (*o) > first + eps && s0 (*o) < end - eps) end = jmin (end, jmax (first, s0 (*o)));
            if (end < goal.end - eps) r.stopped.add (t->getName());
            room[t] = end;
        }
        struct Copy { te::Clip::Ptr of; double start, end, most; };       // most: the copy may not sound past here
        std::vector<Copy> plan;
        for (int k = 1; secs (from + k * step) < goal.end - 0.005; ++k)
        {
            for (auto& c : clips)
            {
                auto it = room.find (c->getTrack());
                if (it == room.end()) continue;
                const double at = secs (beat (s0 (*c)) + k * step), end = secs (beat (s1 (*c)) + k * step);
                if (at >= it->second - 0.005) continue;
                plan.push_back ({ c, at, jmin (end, it->second), it->second });
            }
            if ((int) plan.size() > mostCopies) { r.error = "More than " + String (mostCopies) + " copies: glue the selected clips first"; return r; }
        }
        if (plan.empty()) { r.error = "No room: other clips begin right after the selected ones"; r.stopped.clear(); return r; }

        begin();
        for (auto& c : clips) TrackHelpers::captureARAForCopy (*c);      // (a copy keeps the Melodyne edits)
        for (auto& p : plan)
        {
            auto copy = te::duplicateClip (*p.of);
            if (copy == nullptr) continue;
            TempoEdit::moveTo (*copy, te::TimePosition::fromSeconds (p.start));
            // cut at the end; also where a faster tempo leaves an audio clip less room than its original had
            if (s1 (*copy) > p.end + 0.001) { if (p.end >= p.most - eps) ++r.cut; copy->setEnd (te::TimePosition::fromSeconds (p.end), true); }
            r.made.add (copy);
        }
        for (auto& c : clips) TrackHelpers::clearARACapture (*c);
        return r;
    }

    inline String text (const Result& r)
    {
        if (r.error.isNotEmpty()) return r.error;
        String s = String (r.made.size()) + (r.made.size() == 1 ? " copy" : " copies");
        if (! r.stopped.isEmpty()) return s + ", stopped before other clips on " + r.stopped.joinIntoString (", ");
        return s + " to the end of " + r.end + (r.cut > 0 ? ", the last cut there" : "");
    }
}
