#pragma once
// included from Arrange.h

//==============================================================================
// Arranger track: song sections (Intro, Verse, Chorus...) above the tracks.
// Drag a section to move everything inside it (all tracks), ⌥-drag copies it,
// right-click: add / rename / duplicate / delete (the song closes up or opens up).
inline bool frozenSaid (te::Track*);           // (Arrange.h)
namespace Arranger
{
    inline const Identifier listID ("MAXARRANGER"), sectionID ("SECTION"), nameID ("name"),
                            startID ("startBeat"), lenID ("lenBeats"), colourID ("colour");

    inline ValueTree list (te::Edit& e, bool create)
    {
        auto l = e.state.getChildWithName (listID);
        if (! l.isValid() && create) { l = ValueTree (listID); e.state.appendChild (l, nullptr); }
        return l;
    }

    inline Colour colourFor (const String& name)
    {
        auto n = name.toLowerCase();
        if (n.contains ("intro"))  return Colour (0xff00a5a0);      // (2026-12-26, design-20: violet belongs to the transport)
        if (n.contains ("verse") || n.contains ("kuplet")) return Colour (0xff4f8dff);
        if (n.contains ("pre"))    return Colour (0xff2db7cc);
        if (n.contains ("chorus") || n.contains ("naqarot") || n.contains ("hook") || n.contains ("drop")) return Colour (0xffff4d8d);
        if (n.contains ("bridge")) return Colour (0xffde00ac);
        if (n.contains ("break"))  return Colour (0xff22d3ee);
        if (n.contains ("outro"))  return Colour (0xffff7a45);
        return P().text3;
    }

    inline void add (te::Edit& e, double startBeat, double lenBeats, const String& name)
    {
        auto l = list (e, true);
        ValueTree s (sectionID);
        s.setProperty (nameID, name, nullptr);
        s.setProperty (startID, startBeat, nullptr);
        s.setProperty (lenID, lenBeats, nullptr);
        // keep them sorted by start
        int idx = 0;
        while (idx < l.getNumChildren() && (double) l.getChild (idx)[startID] < startBeat) ++idx;
        l.addChild (s, idx, &e.getUndoManager());
    }

    inline void sort (te::Edit& e)
    {
        auto l = list (e, false);
        if (! l.isValid()) return;
        struct Cmp { int compareElements (const ValueTree& a, const ValueTree& b) const { return (double) a[startID] < (double) b[startID] ? -1 : ((double) a[startID] > (double) b[startID] ? 1 : 0); } } cmp;
        l.sort (cmp, &e.getUndoManager(), true);
    }

    //==============================================================================
    // material in a time range on every clip track
    inline double toSec (te::Edit& e, double beat) { return e.tempoSequence.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); }

    inline void splitAll (te::Edit& e, double sec)
    {
        auto t = te::TimePosition::fromSeconds (sec);
        for (auto ct : te::getClipTracks (e))
        {
            if (ct->isMarkerTrack()) continue;                 // (2026-12-24) a marker is a clip one bar long: it was cut in two
            Array<te::Clip::Ptr> across;                       // all of them: of two layered clips only the first was cut
            for (auto c : ct->getClips())
                if (c->getPosition().time.contains (t) && std::abs (c->getPosition().getStart().inSeconds() - sec) > 1.0e-6) across.add (c);
            for (auto& c : across) ct->splitClip (*c, t);
        }
    }

    inline double toBeat (te::Edit& e, double sec) { return e.tempoSequence.toBeats (te::TimePosition::fromSeconds (sec)).inBeats(); }

    // clips move in beats (a section is a number of bars, so a tempo change after it keeps the music on the grid);
    // rel is the clip's start in beats from the section start
    struct Piece { te::ClipTrack::Ptr track; ValueTree state; double rel; };
    // automation of every parameter moves with the material
    struct AutoPoint { te::AutomatableParameter::Ptr param; double rel; float value, curve; };

    inline std::vector<te::AutomatableParameter::Ptr> automated (te::Edit& ed)
    {
        std::vector<te::AutomatableParameter::Ptr> out;
        for (auto ap : ed.getAllAutomatableParams (true))
            if (ap != nullptr && ap->getCurve().getNumPoints() > 0) out.push_back (ap);
        return out;
    }

    // the automation points in [s, e) (seconds), as beats from s; optionally removed
    inline std::vector<AutoPoint> takeAutomation (te::Edit& ed, double s, double e, bool remove)
    {
        std::vector<AutoPoint> out;
        const double sb = toBeat (ed, s);
        for (auto& ap : automated (ed))
        {
            auto& c = ap->getCurve();
            for (int i = 0; i < c.getNumPoints(); ++i)
            {
                const double t = c.getPointTime (i).inSeconds();
                if (t >= s - 1.0e-9 && t < e - 1.0e-9) out.push_back ({ ap, toBeat (ed, t) - sb, c.getPointValue (i), c.getPointCurve (i) });
            }
            if (remove) c.removePointsInRegion ({ te::TimePosition::fromSeconds (std::max (0.0, s - 1.0e-9)), te::TimePosition::fromSeconds (e - 1.0e-9) }, &ed.getUndoManager());
        }
        return out;
    }

    inline void putAutomation (te::Edit& ed, const std::vector<AutoPoint>& pts, double atBeat)
    {
        for (auto& p : pts)
            p.param->getCurve().addPoint (te::TimePosition::fromSeconds (toSec (ed, atBeat + p.rel)), p.value, p.curve, &ed.getUndoManager());
    }

    // copies (and optionally removes) every clip fully inside [s, e) and its automation
    inline std::vector<Piece> take (te::Edit& ed, double s, double e, bool remove)
    {
        splitAll (ed, s); splitAll (ed, e);
        std::vector<Piece> out;
        const double sb = toBeat (ed, s);
        for (auto ct : te::getClipTracks (ed))
        {
            Array<te::Clip*> inside;
            for (auto c : ct->getClips())
            {
                auto cs = c->getPosition().getStart().inSeconds(), ce = c->getPosition().getEnd().inSeconds();
                if (cs >= s - 1.0e-6 && (ct->isMarkerTrack() ? cs < e - 1.0e-6 : ce <= e + 1.0e-6)) inside.add (c);
            }
            for (auto c : inside)
            {
                out.push_back ({ ct, TrackHelpers::copyClipState (*c), toBeat (ed, c->getPosition().getStart().inSeconds()) - sb });
                if (remove) c->removeFromParent();
            }
        }
        return out;
    }

    // shift every clip and automation point at or after `from` (seconds) by `deltaBeats` (after splitting at `from`)
    inline void shiftFrom (te::Edit& ed, double from, double deltaBeats)
    {
        if (std::abs (deltaBeats) < 1.0e-9) return;
        splitAll (ed, from);
        auto moved = [&] (double sec) { return toSec (ed, toBeat (ed, sec) + deltaBeats); };
        for (auto ct : te::getClipTracks (ed))
        {
            Array<te::Clip*> later;
            for (auto c : ct->getClips()) if (c->getPosition().getStart().inSeconds() >= from - 1.0e-6) later.add (c);
            // move from the far end first when opening a gap, from the near end when closing one
            if (deltaBeats > 0) std::reverse (later.begin(), later.end());
            for (auto c : later) TempoEdit::moveTo (*c, te::TimePosition::fromSeconds (moved (c->getPosition().getStart().inSeconds())));
        }
        // automation: take the points after `from` out and put them back moved (no reordering problems)
        for (auto& ap : automated (ed))
        {
            auto& c = ap->getCurve();
            struct P { double t; float v, k; };
            std::vector<P> pts;
            for (int i = 0; i < c.getNumPoints(); ++i)
                if (c.getPointTime (i).inSeconds() >= from - 1.0e-9) pts.push_back ({ c.getPointTime (i).inSeconds(), c.getPointValue (i), c.getPointCurve (i) });
            if (pts.empty()) continue;
            c.removePointsInRegion ({ te::TimePosition::fromSeconds (std::max (0.0, from - 1.0e-9)), te::TimePosition::fromSeconds (pts.back().t + 1.0) }, &ed.getUndoManager());
            for (auto& p : pts) c.addPoint (te::TimePosition::fromSeconds (std::max (0.0, moved (p.t))), p.v, p.k, &ed.getUndoManager());
        }
    }

    inline void put (te::Edit& ed, const std::vector<Piece>& pieces, double atBeat)
    {
        for (auto& p : pieces)
        {
            auto v = p.state.createCopy();
            te::EditItemID::remapIDs (v, nullptr, ed);
            v.setProperty (te::IDs::start, toSec (ed, atBeat + p.rel), nullptr);
            p.track->insertClipWithState (v);
        }
    }

    // sections after a beat move along with the music
    inline void shiftSections (te::Edit& ed, double fromBeat, double deltaBeats, const ValueTree& except = {})
    {
        for (auto s : list (ed, false))
            if (s != except && (double) s[startID] >= fromBeat - 1.0e-6)
                s.setProperty (startID, (double) s[startID] + deltaBeats, &ed.getUndoManager());
    }

    // (2026-12-24) the automation at the joints. Only the points inside a section moved, so the music after a joint played
    // at another section's level. The values around the edges are read before the edit and, where a joint does not have
    // them any more, written there as two points (before / after the joint).
    struct Joint { double beat; double left, right; };     // where it is after the edit; the times (before it) whose values belong left / right of it
    struct JointValue { te::AutomatableParameter::Ptr param; double beat; float left, right; bool hasLeft; };
    inline constexpr double jointGap = 0.0005;             // s
    inline std::vector<JointValue> readJoints (te::Edit& ed, const std::vector<Joint>& joints)
    {
        std::vector<JointValue> out;
        for (auto& ap : automated (ed))
        {
            auto& c = ap->getCurve();
            auto at = [&] (double sec) { return c.getValueAt (te::TimePosition::fromSeconds (std::max (0.0, sec)), ap->getCurrentBaseValue()); };
            for (auto& j : joints) out.push_back ({ ap, j.beat, at (j.left - jointGap), at (j.right + jointGap), j.left > jointGap });
        }
        return out;
    }
    inline void fixJoints (te::Edit& ed, const std::vector<JointValue>& vals)
    {
        auto* um = &ed.getUndoManager();
        for (auto& v : vals)
        {
            auto& c = v.param->getCurve();
            const double t = toSec (ed, v.beat);
            auto now = [&] (double sec) { return c.getValueAt (te::TimePosition::fromSeconds (std::max (0.0, sec)), v.param->getCurrentBaseValue()); };
            const float tol = 0.001f * std::max (1.0e-6f, v.param->getValueRange().getLength());
            const bool l = v.hasLeft && std::abs (now (t - jointGap) - v.left) > tol, r = std::abs (now (t + jointGap) - v.right) > tol;
            if (! l && ! r) continue;
            if (v.hasLeft) c.addPoint (te::TimePosition::fromSeconds (std::max (0.0, t - jointGap)), v.left, 0.0f, um);
            c.addPoint (te::TimePosition::fromSeconds (t), v.right, 0.0f, um);
        }
    }

    // the chord track goes with the music too
    inline std::vector<ValueTree> takeChords (te::Edit& ed, double sb, double eb, bool remove)
    {
        std::vector<ValueTree> out;
        auto l = Chords::list (ed, false);
        for (int i = l.getNumChildren(); --i >= 0;)
        {
            auto c = l.getChild (i);
            const double b = c[Chords::beatID];
            if (b < sb - 1.0e-6 || b >= eb - 1.0e-6) continue;
            auto k = c.createCopy(); k.setProperty (Chords::beatID, b - sb, nullptr);
            k.setProperty (Chords::lenID, std::min ((double) c[Chords::lenID], eb - b), nullptr);
            out.push_back (k);
            if (remove) l.removeChild (i, &ed.getUndoManager());
        }
        return out;
    }
    inline void shiftChords (te::Edit& ed, double fromBeat, double delta)
    {
        for (auto c : Chords::list (ed, false))
            if ((double) c[Chords::beatID] >= fromBeat - 1.0e-6) c.setProperty (Chords::beatID, (double) c[Chords::beatID] + delta, &ed.getUndoManager());
    }
    inline void putChords (te::Edit& ed, const std::vector<ValueTree>& cs, double at)
    {
        if (cs.empty()) return;
        auto l = Chords::list (ed, true);
        for (auto& c : cs) { auto k = c.createCopy(); k.setProperty (Chords::beatID, (double) c[Chords::beatID] + at, nullptr); l.addChild (k, -1, &ed.getUndoManager()); }
        struct Cmp { int compareElements (const ValueTree& a, const ValueTree& b) const { return (double) a[Chords::beatID] < (double) b[Chords::beatID] ? -1 : ((double) a[Chords::beatID] > (double) b[Chords::beatID] ? 1 : 0); } } cmp;
        l.sort (cmp, &ed.getUndoManager(), true);
    }

    // (2026-12-26, ideas-B 2 / 8) how far something is repeated from a beat on: to the end of the section it is in, else of the cycle around it.
    // end (seconds) 0: there is neither
    struct FillTarget { double end = 0; String name; };
    inline FillTarget fillTarget (te::Edit& e, double fromBeat)
    {
        for (auto s : list (e, false))
        {
            const double a = s[startID], b = a + (double) s[lenID];
            if (fromBeat >= a - 0.001 && fromBeat < b - 0.001) return { toSec (e, b), "\"" + s[nameID].toString() + "\"" };
        }
        const auto loop = e.getTransport().getLoopRange();
        const double at = toSec (e, fromBeat);
        if (loop.getLength().inSeconds() > 0.05 && at >= loop.getStart().inSeconds() - 0.001 && at < loop.getEnd().inSeconds() - 0.001) return { loop.getEnd().inSeconds(), "the cycle" };
        return {};
    }

    // (2026-12-26, arrange-15) time cut out of the song, or put into it (Cut Section, Insert Silence, Paste / Duplicate Time): the sections and the
    // chords go with the music. A section over the place gets shorter / longer; a chord over a place where time is put in is cut in two there
    inline void closeTime (te::Edit& ed, double sb, double eb)
    {
        auto* um = &ed.getUndoManager();
        auto close = [&] (ValueTree l, const Identifier& startId, const Identifier& lenId)
        {
            auto moved = [&] (double b) { return b <= sb ? b : b >= eb ? b - (eb - sb) : sb; };
            for (int i = l.getNumChildren(); --i >= 0;)
            {
                auto c = l.getChild (i);
                const double s = c[startId], e = s + (double) c[lenId], ns = moved (s), ne = moved (e);
                if (ne - ns < 1.0e-6 && e - s > 1.0e-6) { l.removeChild (i, um); continue; }
                if (std::abs (ns - s) > 1.0e-9) c.setProperty (startId, ns, um);
                if (std::abs ((ne - ns) - (e - s)) > 1.0e-9) c.setProperty (lenId, ne - ns, um);
            }
        };
        close (list (ed, false), startID, lenID);
        close (Chords::list (ed, false), Chords::beatID, Chords::lenID);
    }
    inline void openTime (te::Edit& ed, double at, double beats)
    {
        auto* um = &ed.getUndoManager();
        for (auto s : list (ed, false))
            if (const double b = s[startID], l = s[lenID]; b < at - 1.0e-6 && b + l > at + 1.0e-6) s.setProperty (lenID, l + beats, um);
        shiftSections (ed, at, beats);
        auto chords = Chords::list (ed, false);
        std::vector<ValueTree> rest;
        for (auto c : chords)
            if (const double b = c[Chords::beatID], l = c[Chords::lenID]; b < at - 1.0e-6 && b + l > at + 1.0e-6)
            {
                auto r = c.createCopy();
                r.setProperty (Chords::beatID, at, nullptr); r.setProperty (Chords::lenID, b + l - at, nullptr);
                rest.push_back (r);
                c.setProperty (Chords::lenID, at - b, um);
            }
        shiftChords (ed, at, beats);
        for (auto& r : rest) r.setProperty (Chords::beatID, 0.0, nullptr);
        putChords (ed, rest, at + beats);
    }
    // (2026-12-26, arrange-27) music put into the middle of a section: the section is in two parts then, one before and one after it (it lay over the new one)
    inline void splitSectionAt (te::Edit& ed, double beat)
    {
        std::vector<ValueTree> over;
        for (auto s : list (ed, false))
            if (const double b = s[startID], l = s[lenID]; b < beat - 1.0e-6 && b + l > beat + 1.0e-6) over.push_back (s);
        for (auto& s : over)
        {
            const double b = s[startID], l = s[lenID];
            s.setProperty (lenID, beat - b, &ed.getUndoManager());
            add (ed, beat, b + l - beat, s[nameID].toString());
        }
    }

    // (2026-12-26, c6-1) a chord held over a section's edge (or over the drop place) is two chords from there on, so each part goes with its music
    inline void splitChordsAt (te::Edit& ed, double beat)
    {
        std::vector<ValueTree> rest;
        for (auto c : Chords::list (ed, false))
            if (const double b = c[Chords::beatID], l = c[Chords::lenID]; b < beat - 1.0e-6 && b + l > beat + 1.0e-6)
            {
                auto k = c.createCopy();
                k.setProperty (Chords::beatID, beat, nullptr); k.setProperty (Chords::lenID, b + l - beat, nullptr);
                rest.push_back (k);
                c.setProperty (Chords::lenID, beat - b, &ed.getUndoManager());
            }
        putChords (ed, rest, 0.0);
    }

    // (2026-12-26, c6-4) time moves on every track: true = a frozen one has music after `fromSec` (it would go on playing the old order), and that was said
    inline bool anyFrozen (te::Edit& ed, double fromSec)
    {
        for (auto ct : te::getClipTracks (ed))
            for (auto c : ct->getClips())
                if (c->getPosition().getEnd().inSeconds() > fromSec + 1.0e-6) { if (frozenSaid (ct)) return true; break; }
        return false;
    }

    inline void deleteSection (te::Edit& ed, ValueTree sec)
    {
        ed.getUndoManager().beginNewTransaction ("Delete section");
        auto sb = (double) sec[startID], lb = (double) sec[lenID];
        auto s = toSec (ed, sb), e = toSec (ed, sb + lb);
        splitChordsAt (ed, sb); splitChordsAt (ed, sb + lb);
        const auto joints = readJoints (ed, { { sb, s, e } });
        take (ed, s, e, true);
        takeAutomation (ed, s, e, true);
        shiftFrom (ed, e, -lb);
        fixJoints (ed, joints);
        takeChords (ed, sb, sb + lb, true); shiftChords (ed, sb + lb, -lb);
        list (ed, false).removeChild (sec, &ed.getUndoManager());
        shiftSections (ed, sb + lb, -lb);
    }

    inline void duplicateSection (te::Edit& ed, ValueTree sec)
    {
        ed.getUndoManager().beginNewTransaction ("Duplicate section");
        auto sb = (double) sec[startID], lb = (double) sec[lenID];
        auto s = toSec (ed, sb), e = toSec (ed, sb + lb);
        splitChordsAt (ed, sb); splitChordsAt (ed, sb + lb);
        const auto joints = readJoints (ed, { { sb + lb, e, s }, { sb + 2.0 * lb, e, e } });
        auto pieces = take (ed, s, e, false);
        auto autos = takeAutomation (ed, s, e, false);
        auto chords = takeChords (ed, sb, sb + lb, false);
        shiftFrom (ed, e, lb);
        shiftChords (ed, sb + lb, lb); putChords (ed, chords, sb + lb);
        splitSectionAt (ed, sb + lb);
        shiftSections (ed, sb + lb, lb);
        put (ed, pieces, sb + lb);
        putAutomation (ed, autos, sb + lb);
        fixJoints (ed, joints);
        add (ed, sb + lb, lb, sec[nameID].toString());
    }

    // move (or copy) a section so that it starts at destBeat (a section boundary)
    inline void moveSection (te::Edit& ed, ValueTree sec, double destBeat, bool copy)
    {
        auto sb = (double) sec[startID], lb = (double) sec[lenID];
        if (! copy && destBeat > sb - 1.0e-6 && destBeat < sb + lb + 1.0e-6) return;   // onto itself
        ed.getUndoManager().beginNewTransaction (copy ? "Copy section" : "Move section");
        auto s = toSec (ed, sb), e = toSec (ed, sb + lb);
        splitChordsAt (ed, sb); splitChordsAt (ed, sb + lb); splitChordsAt (ed, destBeat);
        const double d0 = toSec (ed, destBeat), to = ! copy && destBeat > sb ? destBeat - lb : destBeat;
        std::vector<Joint> js { { to, d0, s }, { to + lb, e, d0 } };
        if (! copy) js.push_back ({ destBeat > sb ? sb : sb + lb, s, e });
        const auto joints = readJoints (ed, js);
        auto pieces = take (ed, s, e, ! copy);
        auto autos = takeAutomation (ed, s, e, ! copy);
        auto chords = takeChords (ed, sb, sb + lb, ! copy);
        auto name = sec[nameID].toString();
        if (! copy)
        {
            // close the gap it leaves
            shiftFrom (ed, e, -lb);
            shiftChords (ed, sb + lb, -lb);
            list (ed, false).removeChild (sec, &ed.getUndoManager());
            shiftSections (ed, sb + lb, -lb);
            if (destBeat > sb) destBeat -= lb;
        }
        // open a gap at the destination and drop it in
        auto d = toSec (ed, destBeat);
        shiftFrom (ed, d, lb);
        shiftChords (ed, destBeat, lb); putChords (ed, chords, destBeat);
        splitSectionAt (ed, destBeat);
        shiftSections (ed, destBeat, lb);
        put (ed, pieces, destBeat);
        putAutomation (ed, autos, destBeat);
        fixJoints (ed, joints);
        add (ed, destBeat, lb, name);
    }

    inline void selectMaterial (Project& project, const ValueTree& sec)
    {
        auto& ed = project.getEdit();
        auto s = toSec (ed, (double) sec[startID]), e = toSec (ed, (double) sec[startID] + (double) sec[lenID]);
        auto& sel = project.getSelection();
        sel.deselectAll();
        for (auto ct : te::getClipTracks (ed))
            for (auto c : ct->getClips())
                if (c->getPosition().getStart().inSeconds() < e - 1.0e-6 && c->getPosition().getEnd().inSeconds() > s + 1.0e-6)
                    sel.addToSelection (c);
    }
}

//==============================================================================
class ArrangerLane : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    ArrangerLane (Project& p, ArrangeView& v) : project (p), view (v) {}

    void visibilityChanged() override { if (isVisible()) startTimerHz (15); else stopTimer(); }
    void timerCallback() override
    {
        auto l = Arranger::list (project.getEdit(), false);
        auto key = String (view.startSec) + "|" + String (view.pxPerSec) + "|" + String (UI::treeHash (l));
        if (key != lastKey) { lastKey = key; repaint(); }
    }

    std::function<void (const String&)> onStatus;

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto& ed = project.getEdit();
        GlobalLook::lane (g, *this, project, view);
        auto l = Arranger::list (ed, false);
        if (! l.isValid() || l.getNumChildren() == 0)
        {
            // (2026-11-14, review DS10) a short, quiet empty-state hint (it goes with the first section); the rest is in
            // the lane's tooltip
            GlobalLook::hint (g, *this, "Right-click to add a section");
            return;
        }
        for (auto s : l)
        {
            auto r = rectFor (s);
            if (r.getRight() < 0 || r.getX() > getWidth()) continue;
            auto name = s[Arranger::nameID].toString();
            auto col = Arranger::colourFor (name);
            bool sel = s == selected;
            g.setColour (col.withAlpha (dragging && s == selected ? 0.25f : (sel ? 0.75f : 0.55f)));
            g.fillRoundedRectangle (r, 4.0f);
            g.setColour (col.brighter (0.3f)); g.drawRoundedRectangle (UI::crisp (r), 4.0f, sel ? 1.6f : 1.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (name, r.reduced (6.0f, 0.0f), Justification::centredLeft, true);
        }
        if (dragging && dropBeat >= 0)
        {
            auto x = (float) view.secToX (Arranger::toSec (ed, dropBeat));
            g.setColour (c.accent); g.fillRect (x - 1.0f, 0.0f, 3.0f, (float) getHeight());
            if (auto sec = selected; sec.isValid())
            {
                auto w = (float) (view.secToX (Arranger::toSec (ed, dropBeat + (double) sec[Arranger::lenID])) - x);
                g.setColour (c.accent.withAlpha (0.25f)); g.fillRoundedRectangle (x, 3.0f, w, (float) getHeight() - 6.0f, 4.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                g.drawText ((copyDrag ? "Copy: " : "Move: ") + sec[Arranger::nameID].toString(), Rectangle<float> (x + 6, 0, jmax (60.0f, w), (float) getHeight()), Justification::centredLeft, true);
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        selected = sectionAt (e.x);
        dragging = false; dropBeat = -1;
        edge = 0;
        if (e.mods.isPopupMenu()) { showMenu (e.x); return; }
        HeldDrag::begin (*this, [this]              // (2026-12-26, control-11) Esc: the section stays
        {
            if (edge != 0 && resized_) project.getEdit().getUndoManager().undoCurrentTransactionOnly();
            selected = {}; edge = 0; dragging = false; dropBeat = -1; repaint();
        });
        resized_ = false;
        if (auto [s, side] = edgeAt (e.x); side != 0)       // (2026-12-26, arrange-40)
        {
            selected = s; edge = side;
            project.getEdit().getUndoManager().beginNewTransaction ("Section length");
            repaint();
            return;
        }
        if (! selected.isValid())
            project.getEdit().getTransport().setPosition (view.playheadAt (project.getEdit(), e.x, e.mods));
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (! selected.isValid() || e.getDistanceFromDragStart() < 6) return;
        if (edge != 0) { resized_ = true; resizeTo (e.x); return; }
        dragging = true;
        copyDrag = e.mods.isAltDown();
        dropBeat = boundaryNear (e.x);
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        HeldDrag::end();
        const double from = selected.isValid() ? (double) selected[Arranger::startID] : 0.0;
        if (dragging && selected.isValid() && dropBeat >= 0 && ! blocked (e.mods.isAltDown() ? dropBeat : jmin (from, dropBeat)))
        {
            Arranger::moveSection (project.getEdit(), selected, dropBeat, e.mods.isAltDown());
            if (onStatus) onStatus (String (e.mods.isAltDown() ? "Copied" : "Moved") + " the section with everything in it");
            selected = {};
        }
        dragging = false; dropBeat = -1; edge = 0;
        repaint();
    }

    void mouseMove (const MouseEvent& e) override { setMouseCursor (edgeAt (e.x).second != 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor); }

    // (2026-12-26, arrange-40) an end of a section dragged: its length to the nearest bar, up to the next section (the music stays)
    int edge = 0;                                          // -1 the start, 1 the end is held
    bool resized_ = false;                                 // (it has changed since the press)
    std::pair<ValueTree, int> edgeAt (int x) const
    {
        for (auto s : Arranger::list (project.getEdit(), false))
        {
            const auto r = rectFor (s);
            if (r.getWidth() < 24.0f || (float) x < r.getX() - 1.0f || (float) x > r.getRight() + 1.0f) continue;
            if ((float) x > r.getRight() - 6.0f) return { s, 1 };
            if ((float) x < r.getX() + 6.0f) return { s, -1 };
        }
        return { {}, 0 };
    }
    void resizeTo (int x)
    {
        auto& ed = project.getEdit();
        double b = ArrangeView::nearestLine (ed.tempoSequence, beatAt (x), 4.0);
        const double s = selected[Arranger::startID], e = s + (double) selected[Arranger::lenID];
        for (auto o : Arranger::list (ed, false))
        {
            if (o == selected) continue;
            const double os = o[Arranger::startID], oe = os + (double) o[Arranger::lenID];
            if (edge > 0 && os >= e - 1.0e-6) b = jmin (b, os);
            if (edge < 0 && oe <= s + 1.0e-6) b = jmax (b, oe);
        }
        auto* um = &ed.getUndoManager();
        if (edge > 0 && b > s + 0.5) selected.setProperty (Arranger::lenID, b - s, um);
        if (edge < 0 && b < e - 0.5) { selected.setProperty (Arranger::startID, b, um); selected.setProperty (Arranger::lenID, e - b, um); }
        repaint();
    }

    // (2026-12-26, c6-4 / c6-7) not under a recording, and not while a track with music after this beat is frozen
    bool blocked (double fromBeat)
    {
        auto& ed = project.getEdit();
        if (ed.getTransport().isRecording()) { if (onStatus) onStatus ("Stop the recording first"); return true; }
        return Arranger::anyFrozen (ed, Arranger::toSec (ed, fromBeat));
    }

    void addAt (double sec) { selected = {}; showMenu ((int) view.secToX (sec)); }     // the + beside the lane's name

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto s = sectionAt (e.x);
        if (s.isValid()) rename (s);
        else { const double b = barStart (beatAt (e.x)); addAtBeat (b, barsLong (b, 8), "Verse"); }
    }

private:
    Project& project;
    ArrangeView& view;
    ValueTree selected;
    bool dragging = false, copyDrag = false;
    double dropBeat = -1;
    String lastKey;

    // (2026-12-26, arrange-40) the bars the song really has there (they were counted by the first time signature)
    double beatsPerBar (double at) const { const auto b = ArrangeView::barOf (project.getEdit().tempoSequence, at); return b.end - b.start; }
    double barStart (double at) const { return ArrangeView::barOf (project.getEdit().tempoSequence, at).start; }
    double barsLong (double start, int bars) const
    {
        double b = start;
        for (int i = 0; i < bars; ++i) b = ArrangeView::barOf (project.getEdit().tempoSequence, b).end;
        return b - start;
    }
    double beatAt (int x) const { return project.getEdit().tempoSequence.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x)))).inBeats(); }

    Rectangle<float> rectFor (const ValueTree& s) const
    {
        auto& ed = project.getEdit();
        auto b = (double) s[Arranger::startID], len = (double) s[Arranger::lenID];
        auto x1 = (float) view.secToX (Arranger::toSec (ed, b)), x2 = (float) view.secToX (Arranger::toSec (ed, b + len));
        return { x1 + 1.0f, 3.0f, jmax (2.0f, x2 - x1 - 2.0f), (float) getHeight() - 6.0f };
    }

    ValueTree sectionAt (int x) const
    {
        for (auto s : Arranger::list (project.getEdit(), false))
            if (rectFor (s).getHorizontalRange().contains ((float) x)) return s;
        return {};
    }

    // drop targets: section boundaries, else the nearest bar line
    double boundaryNear (int x) const
    {
        auto b = beatAt (x);
        const double line = ArrangeView::nearestLine (project.getEdit().tempoSequence, b, 4.0);
        double best = line, bestDist = 1.0e9;
        for (auto s : Arranger::list (project.getEdit(), false))
            for (auto edge : { (double) s[Arranger::startID], (double) s[Arranger::startID] + (double) s[Arranger::lenID] })
                if (std::abs (edge - b) < bestDist) { bestDist = std::abs (edge - b); best = edge; }
        if (bestDist > 2.0 * beatsPerBar (b)) best = line;
        return jmax (0.0, best);
    }

    void addAtBeat (double startBeat, double lenBeats, const String& name)
    {
        auto& ed = project.getEdit();
        // (2026-12-26, ui-25) sections do not lie over each other: it ends where the next one begins, and one that is running there ends
        // where it begins
        ValueTree running;
        for (auto s : Arranger::list (ed, false))
        {
            const double a = s[Arranger::startID], b = a + (double) s[Arranger::lenID];
            if (std::abs (a - startBeat) < 0.01) { if (onStatus) onStatus ("A section begins here already: " + s[Arranger::nameID].toString()); return; }
            if (a > startBeat) lenBeats = jmin (lenBeats, a - startBeat);
            else if (b > startBeat + 0.01) running = s;
        }
        ed.getUndoManager().beginNewTransaction ("Add section");
        if (running.isValid()) running.setProperty (Arranger::lenID, startBeat - (double) running[Arranger::startID], &ed.getUndoManager());
        Arranger::add (ed, startBeat, lenBeats, name);
        repaint();
    }

    void rename (ValueTree s)
    {
        auto* w = new AlertWindow ("Section", "Name of the section", MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", s[Arranger::nameID].toString());
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w, s] (int r) mutable
        {
            auto n = w->getTextEditorContents ("name").trim();
            if (r == 1 && n.isNotEmpty()) s.setProperty (Arranger::nameID, n, &project.getEdit().getUndoManager());
            repaint();
        }), true);
    }

    void showMenu (int x)
    {
        auto& ed = project.getEdit();
        auto s = sectionAt (x);
        PopupMenu m;
        const char* names[] = { "Intro", "Verse", "Pre-Chorus", "Chorus", "Bridge", "Break", "Drop", "Outro" };
        auto& tr = ed.getTransport();
        auto cyc = tr.getLoopRange();
        auto cs = ed.tempoSequence.toBeats (cyc.getStart()).inBeats(), ce = ed.tempoSequence.toBeats (cyc.getEnd()).inBeats();
        PopupMenu fromCycle, atPlay;
        const double play = barStart (ed.tempoSequence.toBeats (tr.getPosition()).inBeats());
        for (auto n : names)
        {
            fromCycle.addItem (n, ce > cs, false, [this, cs, ce, n] { addAtBeat (cs, ce - cs, n); });
            PopupMenu len;
            for (int bars : { 4, 8, 16 })
                len.addItem (String (bars) + " bars", [this, play, bars, n] { addAtBeat (play, barsLong (play, bars), n); });
            atPlay.addSubMenu (n, len);
        }
        m.addSubMenu ("Add Section from the Cycle", fromCycle, ce > cs);
        m.addSubMenu ("Add Section at the Playhead", atPlay);
        if (s.isValid())
        {
            m.addSeparator();
            m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this, s] { rename (s); });
            m.addItem ("Select Everything in It", [this, s] { Arranger::selectMaterial (project, s); });
            m.addItem ("Set the Cycle to It", [this, s]
            {
                auto& e2 = project.getEdit();
                auto a = Arranger::toSec (e2, (double) s[Arranger::startID]), b = Arranger::toSec (e2, (double) s[Arranger::startID] + (double) s[Arranger::lenID]);
                e2.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) });
                e2.getTransport().looping = true;
            });
            m.addItem ("Duplicate (the song gets longer)", [this, s] { if (blocked ((double) s[Arranger::startID] + (double) s[Arranger::lenID])) return; Arranger::duplicateSection (project.getEdit(), s); if (onStatus) onStatus ("Section duplicated"); repaint(); });
            m.addItem ("Delete with Its Music (the song closes up)", [this, s] { if (blocked ((double) s[Arranger::startID])) return; Arranger::deleteSection (project.getEdit(), s); if (onStatus) onStatus ("Section deleted"); repaint(); });
            m.addItem ("Remove the Marker Only", [this, s] { auto& e2 = project.getEdit(); Arranger::list (e2, false).removeChild (s, &e2.getUndoManager()); repaint(); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
};
