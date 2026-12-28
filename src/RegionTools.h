#pragma once
// (user 2026-12-22 19:39: "learn how it works, how it selects and so on") Ways to select, trim and move clips that were missing,
// as plain functions on an Edit (Main.cpp puts them in the Edit menu and the action list; the selftest runs them)
#include "Project.h"

namespace RegionTools
{
    using Clips = Array<te::Clip::Ptr>;
    inline Clips all (te::Edit& e) { Clips a; for (auto t : te::getAudioTracks (e)) for (auto c : t->getClips()) a.add (c); return a; }
    inline double s0 (const te::Clip& c) { return c.getPosition().getStart().inSeconds(); }
    inline double s1 (const te::Clip& c) { return c.getPosition().getEnd().inSeconds(); }
    // what a clip plays: its file, or its pattern, or (MIDI) its notes
    inline String contentOf (te::Clip& c)
    {
        if (auto w = dynamic_cast<te::WaveAudioClip*> (&c)) return "f" + w->getOriginalFile().getFullPathName();
        if (c.state.hasProperty (IDs::patternId)) return "p" + c.state.getProperty (IDs::patternId).toString();
        if (auto m = dynamic_cast<te::MidiClip*> (&c)) return "m" + String (UI::treeHash (m->getSequence().state));
        return c.getName();
    }

    enum class Sel { followingOnTrack, insideLocators, outsideLocators, muted, overlapped, sameColour, similar, equal, invert, onTrack };

    // the clips to select; `now` = selected now
    inline Clips pick (te::Edit& e, Sel what, const Clips& now)
    {
        Clips out;
        const auto loop = e.getTransport().getLoopRange();
        const double a = loop.getStart().inSeconds(), b = loop.getEnd().inSeconds(), eps = 1.0e-4;
        const auto every = all (e);
        for (auto& c : every)
        {
            bool in = false;
            switch (what)
            {
                case Sel::followingOnTrack: for (auto& n : now) if (n->getTrack() == c->getTrack() && s0 (*c) >= s0 (*n) - eps) in = true; break;
                case Sel::onTrack:          for (auto& n : now) if (n->getTrack() == c->getTrack()) in = true; break;
                case Sel::insideLocators:   in = b > a && s0 (*c) >= a - eps && s1 (*c) <= b + eps; break;
                case Sel::outsideLocators:  in = now.contains (c) && ! (b > a && s0 (*c) >= a - eps && s1 (*c) <= b + eps); break;     // (what is left out by "Deselect Outside Locators")
                case Sel::muted:            in = c->isMuted(); break;
                case Sel::overlapped:       for (auto& o : every) if (o != c && o->getTrack() == c->getTrack() && s0 (*o) < s1 (*c) - eps && s1 (*o) > s0 (*c) + eps) in = true; break;
                case Sel::sameColour:       for (auto& n : now) if (TrackHelpers::clipColour (*n) == TrackHelpers::clipColour (*c)) in = true; break;
                case Sel::similar:          for (auto& n : now) if (contentOf (*n) == contentOf (*c)) in = true; break;
                case Sel::equal:            for (auto& n : now) if (contentOf (*n) == contentOf (*c) && std::abs ((s1 (*n) - s0 (*n)) - (s1 (*c) - s0 (*c))) < eps
                                                                    && std::abs ((n->getPosition().getOffset() - c->getPosition().getOffset()).inSeconds()) < eps) in = true; break;
                case Sel::invert:           in = ! now.contains (c); break;
            }
            if (in) out.add (c);
        }
        return out;
    }

    enum class Trim { overlaps, fillLocators, cropLocators, startToPrevious, endToNext };
    // returns how many clips changed (the caller begins the undo step)
    inline int trim (te::Edit& e, Trim what, const Clips& clips)
    {
        int n = 0;
        const auto loop = e.getTransport().getLoopRange();
        const double a = loop.getStart().inSeconds(), b = loop.getEnd().inSeconds(), eps = 1.0e-4;
        auto setStart = [&n] (te::Clip& c, double t)
        {
            if (t >= s1 (c) - 0.01) return;        // (2026-12-24) the wanted start is past the clip's end: left alone, not shrunk to 10 ms
            t = jlimit (jmax (0.0, s0 (c) - c.getPosition().getOffset().inSeconds()), s1 (c) - 0.01, t);
            if (std::abs (t - s0 (c)) > 1.0e-6) { c.setStart (te::TimePosition::fromSeconds (t), true, false); ++n; }
        };
        auto setEnd = [&n] (te::Clip& c, double t)
        {
            // audio cannot be longer than its file (a looped clip and MIDI can)
            if (auto w = dynamic_cast<te::WaveAudioClip*> (&c); w != nullptr && ! w->isLooping())
                t = jmin (t, s0 (c) + jmax (0.01, w->getMaximumLength().inSeconds() - c.getPosition().getOffset().inSeconds()));
            if (t <= s0 (c) + 0.01) return;
            t = jmax (t, s0 (c) + 0.01);
            if (std::abs (t - s1 (c)) > 1.0e-6) { c.setEnd (te::TimePosition::fromSeconds (t), true); ++n; }
        };
        for (auto& c : clips)
        {
            auto* t = dynamic_cast<te::ClipTrack*> (c->getTrack());
            if (t == nullptr) continue;
            te::Clip *before = nullptr, *after = nullptr;
            for (auto o : t->getClips())
            {
                if (o == c.get()) continue;
                if (s0 (*o) < s0 (*c) - eps && (before == nullptr || s1 (*o) > s1 (*before))) before = o;
                if (s0 (*o) > s0 (*c) + eps && (after == nullptr || s0 (*o) < s0 (*after))) after = o;
            }
            switch (what)
            {
                case Trim::overlaps:        if (after != nullptr && s1 (*c) > s0 (*after) + eps) setEnd (*c, s0 (*after)); break;
                case Trim::startToPrevious: if (before != nullptr) setStart (*c, s1 (*before)); break;
                case Trim::endToNext:       if (after != nullptr) setEnd (*c, s0 (*after)); break;
                case Trim::fillLocators:    if (b > a) { setStart (*c, a); setEnd (*c, b); } break;
                case Trim::cropLocators:
                    if (b <= a) break;
                    if (s1 (*c) <= a + eps || s0 (*c) >= b - eps) { c->removeFromParent(); ++n; break; }
                    if (s0 (*c) < a) setStart (*c, a);
                    if (s1 (*c) > b) setEnd (*c, b);
                    break;
            }
        }
        return n;
    }

    // (2026-12-26, app-2-12) how long two clips that follow each other are crossfaded (both fades are about as long as the overlap); 0: they are not
    inline double crossfaded (te::Clip& l, te::Clip& r)
    {
        auto *a = dynamic_cast<te::AudioClipBase*> (&l), *b = dynamic_cast<te::AudioClipBase*> (&r);
        const double lap = s1 (l) - s0 (r);
        if (a == nullptr || b == nullptr || lap <= 1.0e-4 || s0 (r) <= s0 (l) || s1 (r) <= s1 (l)) return 0.0;
        return jmin (a->getFadeOut().inSeconds(), b->getFadeIn().inSeconds()) >= lap * 0.5 ? lap : 0.0;
    }

    enum class Move { toPlayhead, shuffleLeft, shuffleRight, toTrack };
    inline int move (te::Edit& e, Move what, const Clips& clips, te::Track* target = nullptr)
    {
        if (clips.isEmpty()) return 0;
        int n = 0;
        auto put = [&n] (te::Clip& c, double t) { t = jmax (0.0, t); if (std::abs (t - s0 (c)) > 1.0e-6) { TempoEdit::moveTo (c, te::TimePosition::fromSeconds (t)); ++n; } };
        if (what == Move::toPlayhead)                          // the first one to the playhead, the others keep their distances
        {
            double first = 1.0e12; for (auto& c : clips) first = jmin (first, s0 (*c));
            const double d = e.getTransport().getPosition().inSeconds() - first;
            for (auto& c : clips) put (*c, s0 (*c) + d);
        }
        if (what == Move::toTrack)
            if (auto* ct = dynamic_cast<te::ClipTrack*> (target))
                for (auto& c : clips) if (c->getTrack() != target && c->moveTo (*ct)) ++n;
        if (what == Move::shuffleLeft || what == Move::shuffleRight)
        {
            // one behind another without a gap, track by track; left: up against what stands before, right: against what stands after
            std::map<te::Track*, std::vector<te::Clip::Ptr>> byTrack;
            for (auto& c : clips) byTrack[c->getTrack()].push_back (c);
            for (auto& [t, cs] : byTrack)
            {
                auto* ct = dynamic_cast<te::ClipTrack*> (t);
                if (ct == nullptr) continue;
                std::sort (cs.begin(), cs.end(), [] (auto& x, auto& y) { return s0 (*x) < s0 (*y); });
                auto chosen = [&cs] (te::Clip* o) { for (auto& c : cs) if (c.get() == o) return true; return false; };
                if (what == Move::shuffleLeft)
                {
                    double at = -1.0;
                    for (auto o : ct->getClips()) if (! chosen (o) && s0 (*o) <= s0 (*cs.front())) at = jmax (at, s1 (*o) - crossfaded (*o, *cs.front()));
                    if (at < 0) at = s0 (*cs.front());          // nothing before: the first one stays, the others close up to it
                    for (size_t i = 0; i < cs.size(); ++i) { const double next = s1 (*cs[i]) - s0 (*cs[i]) - (i + 1 < cs.size() ? crossfaded (*cs[i], *cs[i + 1]) : 0.0); put (*cs[i], at); at += next; }
                }
                else
                {
                    double at = 1.0e12;
                    for (auto o : ct->getClips()) if (! chosen (o) && s1 (*o) >= s1 (*cs.back())) at = jmin (at, s0 (*o) + crossfaded (*cs.back(), *o));
                    if (at > 1.0e11) at = s1 (*cs.back());
                    for (size_t i = cs.size(); i-- > 0;) { const double len = s1 (*cs[i]) - s0 (*cs[i]), lap = i > 0 ? crossfaded (*cs[i - 1], *cs[i]) : 0.0; put (*cs[i], at - len); at += lap - len; }
                }
            }
        }
        return n;
    }
}
