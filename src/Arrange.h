#pragma once
#include "Project.h"
#include "PeakFiles.h"
#include "MouseActions.h"
#include "MidiImport.h"
#include "SongFolder.h"

//==============================================================================
// View state for the arrange window (time <-> pixels, track heights)
struct ArrangeView : public ChangeBroadcaster
{
    double startSec = 0.0;
    double pxPerSec = 40.0;
    float waveScale = 1.0f;          // waveform zoom (display only, the sound does not change)
    void setWaveScale (float s) { waveScale = jlimit (0.25f, 16.0f, s); sendChangeMessage(); }
    int scrollY = 0;
    int defaultTrackH = 62;
    std::map<te::EditItemID, int> heights;
    std::set<te::EditItemID> collapsed;
    bool snap = true;
    double gridBeats = 1.0;        // 1 beat by default; 4 = 1 bar
    bool autoScroll = true;
    // Scroll in Play (as in Logic): while playing the playhead stays put and the song glides under it, every frame
    bool scrollInPlay = Settings::get().getBoolValue ("view.scrollInPlay", false);

    // marquee (time-range) selection across one or more tracks
    double marqueeStart = -1, marqueeEnd = -1;
    std::set<te::EditItemID> marqueeTracks;
    bool hasMarquee() const { return marqueeEnd > marqueeStart && ! marqueeTracks.empty(); }
    void clearMarquee()     { marqueeStart = marqueeEnd = -1; marqueeTracks.clear(); marqueeAuto = false; }

    double xToSec (double x) const          { return startSec + x / pxPerSec; }
    double secToX (double s) const          { return (s - startSec) * pxPerSec; }
    // the whole pixel a time stands on: the grid, the ruler and both ends of every clip use this one, so they meet exactly
    int pixelX (double s) const             { return (int) std::floor (jlimit (-1.0e9, 1.0e9, secToX (s)) + 0.501); }
    // track height without its automation lane
    int baseHeightOf (te::Track& t) const
    {
        auto it = heights.find (t.itemID);
        return it != heights.end() ? it->second : defaultTrackH;
    }
    // (user 2026-12-26 10:54) a bus folder has its automation line too: its own fader, pan and effects
    static bool canAutomate (te::Track& t)
    {
        if (auto* f = dynamic_cast<te::FolderTrack*> (&t)) return f->getVolumePlugin() != nullptr || f->getVCAPlugin() != nullptr;
        return dynamic_cast<te::AudioTrack*> (&t) != nullptr;
    }
    static int automationHeight (te::Track& t) { return canAutomate (t) && (bool) t.state.getProperty ("maxAutoShown", false) ? 74 : 0; }
    int heightOf (te::Track& t) const { return baseHeightOf (t) + automationHeight (t); }
    // (2026-12-26, control-10) the vertical zoom: a track made taller by hand stays taller by the same ratio (its height was lost at the first swipe)
    std::map<te::EditItemID, double> ratios;
    void setAllHeights (int h, int most)
    {
        const int was = jmax (1, defaultTrackH);
        defaultTrackH = jlimit (28, most, h);
        for (auto& [id, own] : heights)
        {
            auto r = ratios.find (id);
            if (r == ratios.end() || jlimit (28, most, roundToInt (r->second * was)) != own) r = ratios.insert_or_assign (id, own / (double) was).first;
            own = jlimit (28, most, roundToInt (r->second * defaultTrackH));
        }
    }
    static double zoomSpeed() { const int c = Prefs::choice ("view.zoomSpeed"); return c == 0 ? 1.1 : c == 2 ? 4.0 : 2.2; }
    bool followHeld = false;        // (control-7) set by the arrange: the user looks elsewhere while playing
    uint32 lookedAt = 0;            // when he last scrolled by hand (Scroll in Play waits for the end of the swipe)
    // (review B1, 2026-12-22) the one place the view's numbers are made sane, whoever wrote them: the zoom never 0,
    // negative or not a number (that hung the app), the start never before 0
    void sanitise()
    {
        if (! std::isfinite (pxPerSec)) pxPerSec = 40.0;
        pxPerSec = jlimit (0.05, 20000.0, pxPerSec);
        if (! std::isfinite (startSec) || startSec < 0.0) startSec = 0.0;
        if (! (gridBeats > 0.0) || ! std::isfinite (gridBeats)) gridBeats = 1.0;
    }
    void changed()                          { sanitise(); sendChangeMessage(); UiPulse::poke(); }

    // (2026-12-26, arrange-11) the grid in the bars of the time signature: gridBeats is in 1/4 notes (4 = a bar), the engine's beat is the
    // signature's own note (1/8 in 6/8), and a bar is what the signature says. Every snap goes through these
    struct BarSpan { double start, end; };
    static BarSpan barOf (te::TempoSequence& ts, double beat)
    {
        const auto bb = ts.toBarsAndBeats (ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, beat) + 1.0e-6)));
        auto at = [&] (int bar) { return std::round (ts.toBeats (ts.toTime (te::tempo::BarsAndBeats { bar, te::BeatDuration() })).inBeats() * 1.0e6) / 1.0e6; };
        BarSpan b { at (bb.bars), at (bb.bars + 1) };
        if (b.end <= b.start) b.end = b.start + 1.0;
        return b;
    }
    // one grid step at a place, in the engine's beats
    static double stepAt (te::TempoSequence& ts, double beat, double grid)
    {
        const auto bar = barOf (ts, beat);
        if (grid >= 4.0 - 1.0e-6) return bar.end - bar.start;
        return jmax (1.0 / 256.0, grid * jmax (1, ts.getTimeSigAt (ts.toTime (te::BeatPosition::fromBeats (bar.start + 1.0e-6))).denominator.get()) * 0.25);
    }
    static double nearestLine (te::TempoSequence& ts, double beat, double grid)
    {
        beat = jmax (0.0, beat);
        const auto bar = barOf (ts, beat);
        const double step = stepAt (ts, beat, grid);
        const double line = jmax (bar.start, bar.start + std::round ((beat - bar.start) / step) * step);
        return line >= bar.end || bar.end - beat < std::abs (line - beat) ? bar.end : line;
    }
    double snapBeats (te::TempoSequence& ts, double beat) const { return nearestLine (ts, beat, gridBeats); }
    // (2026-12-26, user) a click or a drag that puts the playhead somewhere (the ruler, the global lanes, the line itself): on the grid when Snap is
    // on; Cmd (or Shift, as everywhere) = exactly under the mouse
    te::TimePosition playheadAt (te::Edit& edit, double x, ModifierKeys mods) const
    {
        const auto t = te::TimePosition::fromSeconds (jmax (0.0, xToSec (x)));
        if (! snap || mods.isCommandDown() || mods.isShiftDown()) return t;
        auto& ts = edit.tempoSequence;
        return ts.toTime (te::BeatPosition::fromBeats (snapBeats (ts, ts.toBeats (t).inBeats())));
    }
    double stepBeats (te::TempoSequence& ts, double beat) const { return stepAt (ts, beat, gridBeats); }

    // (2026-12-26, arrange-35) a drag held at the edge of the lanes scrolls them. A drag counts from the time and the row under the mouse at the
    // press, not from pixels, so it goes on right while the view moves (also with Follow and Scroll in Play)
    double pressSec = 0.0;
    int pressScroll = 0;
    void press (double laneX)     { pressSec = xToSec (laneX); pressScroll = scrollY; }
    double pressX() const         { return secToX (pressSec); }
    int scrolledSincePress() const { return scrollY - pressScroll; }
    std::function<void (Point<int> now, Point<int> down, bool horizontal, bool vertical)> onEdge;       // set by the arrange
    // scrolls when needed; the same event with its places counted in `c` as it lies now
    MouseEvent edgeScrolled (const MouseEvent& e, Component& c, bool horizontal, bool vertical) const
    {
        if (onEdge == nullptr || ! (horizontal || vertical)) return e;
        const auto now = c.localPointToGlobal (e.position), down = c.localPointToGlobal (e.mouseDownPosition);
        onEdge (now.roundToInt(), down.roundToInt(), horizontal, vertical);
        return MouseEvent (e.source, c.getLocalPoint (nullptr, now), e.mods, e.pressure, e.orientation, e.rotation, e.tiltX, e.tiltY, e.eventComponent, e.originalComponent,
                           e.eventTime, c.getLocalPoint (nullptr, down), e.mouseDownTime, e.getNumberOfClicks(), e.mouseWasDraggedSinceMouseDown());
    }

    // (2026-12-26, arrange-38) the range was drawn on an automation line: Delete, Cut, Copy and Paste work on its points, not on the clips
    bool marqueeAuto = false;

    // (2026-12-26, arrange-34) a closed folder stands for the tracks in it
    void addMarqueeTrack (te::Track& t)
    {
        marqueeTracks.insert (t.itemID);
        if (t.isFolderTrack() && collapsed.count (t.itemID) != 0)
            for (auto* s : t.getAllSubTracks (true)) marqueeTracks.insert (s->itemID);
    }
};

// (2026-12-26, arrange-2 / arrange-20) the time range goes, everywhere at once: from the screen and from the project (Render and Play from the
// selection read it there)
inline void dropMarquee (te::Edit& e, ArrangeView& v)
{
    e.state.removeProperty ("maxMarqueeStart", nullptr); e.state.removeProperty ("maxMarqueeEnd", nullptr);
    if (v.marqueeEnd < 0.0 && v.marqueeTracks.empty()) return;
    v.clearMarquee();
    v.sendChangeMessage();       // (the lanes are drawn again)
}

#include "Automation.h"
// the grid of the lanes (below); the global lanes draw the same one, so the bar lines run from the ruler to the last track
inline void paintArrangeGrid (Graphics&, Project&, const ArrangeView&, int width, int height, bool overClips = false);
namespace GlobalLook
{
    // (user 2026-12-22 14:13: "bring this place closer") a lane is the canvas with the grid on it and a dark line under it
    inline void lane (Graphics& g, Component& c, Project& p, const ArrangeView& v)
    {
        g.fillAll (P().lane);
        paintArrangeGrid (g, p, v, c.getWidth(), c.getHeight());
        g.setColour (P().bg0); g.fillRect (0, c.getHeight() - 1, c.getWidth(), 1);
    }
    // what a click does in an empty lane: only while the mouse is on it
    inline void hint (Graphics& g, Component& c, const String& t)
    {
        if (! c.isMouseOver (true)) return;
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (t, c.getLocalBounds().reduced (8, 0), Justification::centredLeft, true);
    }
}
#include "TempoTrack.h"
#include "ChordTrack.h"
#include "Arranger.h"
#include "GlobalTracks.h"
#include "Tools.h"
#include "Warp.h"
#include "TrackIcons.h"
#include "Routing.h"
#include "ChainClipboard.h"
#include "BrowserIndex.h"

// entries the app adds to a clip's right-click menu (it knows things the arrange does not)
namespace ClipMenuExtras { inline std::function<void (PopupMenu&, te::Clip&)> add; }
// a clip dragged onto a global lane (as in other DAWs: the tempo lane reads its tempo, the chord lane its chords ...):
// `laneAt` - the lane under a screen point (-1: none; the arrange shows it lit), `dropped` - released there
namespace GlobalDrop
{
    inline std::function<int (Point<int>)> laneAt;
    inline std::function<void (int lane, te::Clip&, double seconds)> dropped;
    inline std::function<void (int lane)> hover;
}

// (2026-12-26, ui-17) a frozen track plays its render: what is put on it would not be heard. True = it is frozen, and that was said
// (c2-6) the rule and its words in one place; empty = it is not frozen
inline String frozenText (te::Track* t)
{
    return t != nullptr && t->isFrozen (te::Track::anyFreeze) ? "The track is frozen: unfreeze it to edit (" + t->getName() + ")" : String();
}
inline bool frozenSaid (te::Track* t)
{
    const auto why = frozenText (t);
    if (why.isNotEmpty() && TrackHelpers::armStatus) TrackHelpers::armStatus (why);
    return why.isNotEmpty();
}

//==============================================================================
// Visible track list helper (folders + children, collapsed folders hide children)
inline Array<te::Track*> visibleTracks (te::Edit& edit, const ArrangeView& view)
{
    Array<te::Track*> out;
    std::function<void (te::Track&)> add = [&] (te::Track& t)
    {
        if (dynamic_cast<te::AudioTrack*> (&t) == nullptr && dynamic_cast<te::FolderTrack*> (&t) == nullptr)
            return;
        if (! TrackVis::inArrange (t)) return;          // (302) hidden in the Track Manager (a folder with what is in it)
        out.add (&t);
        if (auto f = dynamic_cast<te::FolderTrack*> (&t))
            if (view.collapsed.count (f->itemID) == 0)
                for (auto c : f->getAllSubTracks (false))
                    add (*c);
    };
    for (auto t : te::getTopLevelTracks (edit))
        add (*t);
    return out;
}

//==============================================================================
// Selecting as in the Mac Finder (290, user 2026-11-11 02:01) - clips (items) and tracks:
//   click            only this; it becomes the anchor
//   Cmd + click      this in / out, the rest stays; it becomes the anchor
//   Shift + click    the anchor .. this (tracks: in the list; clips: every clip on the tracks from the anchor's to this
//                    one's, in the time from the earlier start to the later end), plus what Cmd + click had kept
//   arrows           the next item (clips: Left / Right on the track, Up / Down the nearest in time on the track above /
//                    below; tracks: Up / Down), only it
//   Shift + arrows   the cursor moves on, the selection is the anchor .. the cursor again (so it grows, and shrinks
//                    when going back towards the anchor)
namespace FinderSel
{
    inline Array<te::Clip*> clipsOn (te::Track* t)
    {
        Array<te::Clip*> out;
        if (auto* ct = dynamic_cast<te::ClipTrack*> (t)) for (auto c : ct->getClips()) out.add (c);
        std::sort (out.begin(), out.end(), [] (te::Clip* a, te::Clip* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        return out;
    }
    inline te::Clip* clipById (te::Edit& e, te::EditItemID id) { return id.isValid() ? te::findClipForID (e, id) : nullptr; }
    inline te::Track* trackById (te::Edit& e, te::EditItemID id) { return id.isValid() ? te::findTrackForID (e, id) : nullptr; }

    // every clip in the rectangle of the two: the tracks between theirs (as shown), the time from the earlier start to the later end
    inline Array<te::Clip*> clipRange (te::Edit& e, const ArrangeView& view, te::Clip& a, te::Clip& b)
    {
        Array<te::Clip*> out;
        auto vis = visibleTracks (e, view);
        int ia = vis.indexOf (a.getTrack()), ib = vis.indexOf (b.getTrack());
        if (ia < 0 || ib < 0) { out.add (&a); out.addIfNotAlreadyThere (&b); return out; }
        if (ia > ib) std::swap (ia, ib);
        const auto t0 = jmin (a.getPosition().getStart(), b.getPosition().getStart());
        const auto t1 = jmax (a.getPosition().getEnd(), b.getPosition().getEnd());
        for (int i = ia; i <= ib; ++i)
            for (auto c : clipsOn (vis[i]))
                if (c->getPosition().getStart() < t1 && c->getPosition().getEnd() > t0) out.add (c);
        return out;
    }

    inline void applyClips (Project& p, const ArrangeView& view)
    {
        auto& e = p.getEdit();
        auto* a = clipById (e, p.clipAnchor);
        auto* c = clipById (e, p.clipCursor);
        Array<te::Clip*> want;
        for (auto& id : p.clipBase) if (auto* x = clipById (e, id)) want.addIfNotAlreadyThere (x);
        if (a != nullptr && c != nullptr) for (auto* x : clipRange (e, view, *a, *c)) want.addIfNotAlreadyThere (x);
        else if (a != nullptr) want.addIfNotAlreadyThere (a);
        auto& sel = p.getSelection();
        sel.deselectAll();
        for (auto* x : want) sel.addToSelection (x);
    }

    inline void setClipAnchor (Project& p, te::Clip& c, bool keepOthers)
    {
        p.clipAnchor = p.clipCursor = c.itemID;
        p.clipBase.clear();
        if (keepOthers)
            for (auto x : p.getSelection().getItemsOfType<te::Clip>()) if (x != &c) p.clipBase.push_back (x->itemID);
    }

    // a click on a clip (mods of the press); returns false when the press should not change the selection here
    // (a press on an already selected clip without modifiers keeps the group for dragging)
    inline void clickClip (Project& p, const ArrangeView& view, te::Clip& c, const ModifierKeys& m)
    {
        auto& sel = p.getSelection();
        if (m.isShiftDown() && clipById (p.getEdit(), p.clipAnchor) != nullptr)
        {
            p.clipCursor = c.itemID;
            applyClips (p, view);
        }
        else if (m.isCommandDown())
        {
            // in now; one that was in goes out on the release when it was not dragged (so a Cmd + drag moves the group)
            if (! sel.isSelected (&c)) sel.addToSelection (&c);
            setClipAnchor (p, c, true);
        }
        else
        {
            if (! sel.isSelected (&c)) sel.selectOnly (&c);
            setClipAnchor (p, c, false);
            // (a press on a clip of a group keeps the group, for dragging it; the base is the rest of the group)
            for (auto x : sel.getItemsOfType<te::Clip>()) if (x != &c) p.clipBase.push_back (x->itemID);
        }
    }

    // the clip next to c: dx -1 / +1 along its track, dy -1 / +1 the nearest in time on the next track with clips
    inline te::Clip* neighbour (te::Edit& e, const ArrangeView& view, te::Clip& c, int dx, int dy)
    {
        if (dx != 0)
        {
            auto list = clipsOn (c.getTrack());
            const int i = list.indexOf (&c) + dx;
            return isPositiveAndBelow (i, list.size()) ? list[i] : nullptr;
        }
        auto vis = visibleTracks (e, view);
        const double mid = (c.getPosition().getStart().inSeconds() + c.getPosition().getEnd().inSeconds()) * 0.5;
        for (int i = vis.indexOf (c.getTrack()) + dy; isPositiveAndBelow (i, vis.size()); i += dy)
        {
            te::Clip* best = nullptr; double bestD = 1e18;
            for (auto x : clipsOn (vis[i]))
            {
                const double cs = x->getPosition().getStart().inSeconds(), ce = x->getPosition().getEnd().inSeconds();
                const double d = mid < cs ? cs - mid : (mid > ce ? mid - ce : 0.0);
                if (d < bestD) { bestD = d; best = x; }
            }
            if (best != nullptr) return best;
        }
        return nullptr;
    }

    // an arrow with clips selected; returns the clip moved to (nullptr: nothing there)
    inline te::Clip* stepClips (Project& p, const ArrangeView& view, int dx, int dy, bool extend)
    {
        auto& e = p.getEdit();
        auto& sel = p.getSelection();
        auto selected = sel.getItemsOfType<te::Clip>();
        auto* cur = clipById (e, p.clipCursor);
        if (cur == nullptr || ! sel.isSelected (cur))
        {
            // the cursor is gone: the edge of the selection in that direction (as the Finder does)
            cur = nullptr;
            for (auto x : selected)
                if (cur == nullptr || (dx > 0 || dy > 0 ? x->getPosition().getStart() > cur->getPosition().getStart()
                                                         : x->getPosition().getStart() < cur->getPosition().getStart())) cur = x;
            if (cur == nullptr) return nullptr;
            if (! extend || clipById (e, p.clipAnchor) == nullptr) setClipAnchor (p, *cur, false);
        }
        auto* next = neighbour (e, view, *cur, dx, dy);
        if (next == nullptr) return nullptr;
        if (extend)
        {
            if (clipById (e, p.clipAnchor) == nullptr) setClipAnchor (p, *cur, false);
            p.clipCursor = next->itemID;
            applyClips (p, view);
        }
        else
        {
            sel.selectOnly (next);
            setClipAnchor (p, *next, false);
        }
        return next;
    }

    //==========================================================================
    inline void applyTracks (Project& p, const ArrangeView& view)
    {
        auto& e = p.getEdit();
        auto vis = visibleTracks (e, view);
        auto* a = trackById (e, p.trackAnchor);
        auto* c = trackById (e, p.trackCursor);
        Array<te::Track*> want;
        for (auto& id : p.trackBase) if (auto* x = trackById (e, id)) want.addIfNotAlreadyThere (x);
        int ia = vis.indexOf (a), ic = vis.indexOf (c);
        if (ia >= 0 && ic >= 0) for (int i = jmin (ia, ic); i <= jmax (ia, ic); ++i) want.addIfNotAlreadyThere (vis[i]);
        else if (a != nullptr) want.addIfNotAlreadyThere (a);
        auto& sel = p.getSelection();
        sel.deselectAll();
        for (auto* x : want) sel.addToSelection (x);
    }

    inline void setTrackAnchor (Project& p, te::Track& t, bool keepOthers)
    {
        p.trackAnchor = p.trackCursor = t.itemID;
        p.trackBase.clear();
        if (keepOthers)
            for (auto x : p.getSelection().getItemsOfType<te::Track>()) if (x != &t) p.trackBase.push_back (x->itemID);
    }

    // a click on a track header
    inline void clickTrack (Project& p, const ArrangeView& view, te::Track& t, const ModifierKeys& m)
    {
        auto& sel = p.getSelection();
        if (m.isShiftDown() && trackById (p.getEdit(), p.trackAnchor) != nullptr)
        {
            p.trackCursor = t.itemID;
            applyTracks (p, view);
        }
        else if (m.isCommandDown())
        {
            // the selected track (the inspector's) counts as selected even when only it was clicked before
            if (p.selectedTrack != nullptr && ! sel.isSelected (p.selectedTrack.get()) && p.selectedTrack.get() != &t) sel.addToSelection (p.selectedTrack.get());
            if (sel.isSelected (&t)) sel.deselect (&t); else sel.addToSelection (&t);
            setTrackAnchor (p, t, true);
            // (2026-12-26, ui-5) taken out: one that is still selected leads (Shift+Delete deleted the track just taken out)
            if (! sel.isSelected (&t))
                if (auto rest = sel.getItemsOfType<te::Track>(); ! rest.isEmpty()) { p.selectTrack (rest.getLast()); return; }
        }
        // (2026-12-26, arrange-8) a press on one of several selected tracks keeps them, for dragging them together (the release makes it the only one)
        else if (sel.isSelected (&t) && sel.getItemsOfType<te::Track>().size() > 1) setTrackAnchor (p, t, true);
        else
        {
            sel.selectOnly (&t);
            setTrackAnchor (p, t, false);
        }
        p.selectTrack (&t);
    }

    // (2026-12-26, arrange-9) the tracks a command on `t` works on: the selected ones when it is one of them (in the arrange's order), else only it.
    // topOnly: without those that sit in a folder that is in the list too
    inline Array<te::Track::Ptr> tracksFor (Project& p, te::Track& t, bool topOnly = false)
    {
        Array<te::Track::Ptr> out;
        auto& sel = p.getSelection();
        if (sel.isSelected (&t))
            for (auto x : te::getAllTracks (p.getEdit()))
                if (sel.isSelected (x) && (x->isAudioTrack() || x->isFolderTrack())) out.add (x);
        if (out.isEmpty()) out.add (&t);
        if (topOnly)
            for (int i = out.size(); --i >= 0;)
                for (auto* f = out[i]->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
                    if (out.contains (te::Track::Ptr (f))) { out.remove (i); break; }
        return out;
    }
    // Up / Down on the tracks; returns the track moved to
    inline te::Track* stepTracks (Project& p, const ArrangeView& view, int dy, bool extend)
    {
        auto& e = p.getEdit();
        auto vis = visibleTracks (e, view);
        if (vis.isEmpty()) return nullptr;
        auto& sel = p.getSelection();
        auto* cur = trackById (e, p.trackCursor);
        if (cur == nullptr || vis.indexOf (cur) < 0 || (! sel.isSelected (cur) && cur != p.selectedTrack.get())) cur = p.selectedTrack.get();
        if (! extend)
        {
            // several selected: from the edge in that direction (the Finder)
            int edge = -1;
            for (auto x : sel.getItemsOfType<te::Track>()) { const int i = vis.indexOf (x); if (i >= 0) edge = edge < 0 ? i : (dy > 0 ? jmax (edge, i) : jmin (edge, i)); }
            if (edge >= 0) cur = vis[edge];
        }
        int i = vis.indexOf (cur);
        i = i < 0 ? 0 : jlimit (0, vis.size() - 1, i + dy);
        auto* next = vis[i];
        if (extend)
        {
            if (trackById (e, p.trackAnchor) == nullptr || vis.indexOf (trackById (e, p.trackAnchor)) < 0)
                if (cur != nullptr) setTrackAnchor (p, *cur, false);
            p.trackCursor = next->itemID;
            applyTracks (p, view);
        }
        else
        {
            sel.selectOnly (next);
            setTrackAnchor (p, *next, false);
        }
        p.selectTrack (next);
        return next;
    }

    //==========================================================================
    // (2026-12-26, commands-8) what a track command works on (M, S, Delete, Duplicate, the header's menu): every selected
    // track when the one clicked / chosen is one of them, else only that one; nothing while the master strip is chosen
    inline Array<te::Track::Ptr> chosenTracks (Project& p, te::Track* clicked = nullptr)
    {
        Array<te::Track::Ptr> out;
        if (! p.hasEdit()) return out;
        auto* lead = clicked != nullptr ? clicked : p.masterSelected ? nullptr : p.selectedTrack.get();
        if (lead == nullptr || ! lead->state.getParent().isValid()) return out;
        if (p.getSelection().isSelected (lead))
            for (auto* t : te::getAllTracks (p.getEdit()))
                if ((t->isAudioTrack() || t->isFolderTrack()) && p.getSelection().isSelected (t)) out.add (t);
        if (out.isEmpty()) out.add (lead);
        return out;
    }
    // ... without the tracks inside a folder that is in the list too (they go with it)
    inline Array<te::Track::Ptr> withoutInner (const Array<te::Track::Ptr>& list)
    {
        Array<te::Track::Ptr> out;
        for (auto& t : list)
        {
            bool inner = false;
            for (auto* f = t->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
                for (auto& o : list) inner = inner || o.get() == f;
            if (! inner) out.add (t);
        }
        return out;
    }
    inline int deleteTracks (Project& p, const Array<te::Track::Ptr>& chosen)
    {
        if (! p.hasEdit()) return 0;
        auto& e = p.getEdit();
        Array<te::Track::Ptr> list;
        for (auto& t : withoutInner (chosen)) if (&t->edit == &e && t->state.getParent().isValid()) list.add (t);
        if (list.isEmpty()) return 0;
        e.getUndoManager().beginNewTransaction (list.size() > 1 ? "Delete tracks" : "Delete track");
        p.getSelection().deselectAll();
        p.selectTrack (nullptr);
        for (auto& t : list) e.deleteTrack (t.get());
        return list.size();
    }
    inline int duplicateTracks (Project& p, const Array<te::Track::Ptr>& chosen)
    {
        if (! p.hasEdit()) return 0;
        auto& e = p.getEdit();
        const auto list = withoutInner (chosen);
        if (list.isEmpty()) return 0;
        e.getUndoManager().beginNewTransaction (list.size() > 1 ? "Duplicate tracks" : "Duplicate track");
        Array<te::Track::Ptr> made;
        std::map<te::EditItemID, te::EditItemID> ids;          // (2026-12-26, code-1: a Step Rack track's copy plays the patterns too)
        std::function<void (const ValueTree&, const ValueTree&)> pair = [&] (const ValueTree& a, const ValueTree& b)
        {
            ids[te::EditItemID::fromVar (a[te::IDs::id])] = te::EditItemID::fromVar (b[te::IDs::id]);
            Array<ValueTree> as, bs;
            for (auto x : a) if (te::TrackList::isTrack (x)) as.add (x);
            for (auto x : b) if (te::TrackList::isTrack (x)) bs.add (x);
            for (int i = 0; i < jmin (as.size(), bs.size()); ++i) pair (as[i], bs[i]);
        };
        for (auto& t : list)
        {
            auto clips = TrackHelpers::clipsInside (*t);       // (2026-12-26, arrange-1: the Melodyne edits go along)
            for (auto& c : clips) TrackHelpers::captureARAForCopy (*c);
            if (auto c = e.copyTrack (t, te::TrackInsertPoint (*t, false))) { made.add (c); pair (t->state, c->state); }
            for (auto& c : clips) TrackHelpers::clearARACapture (*c);
        }
        if (made.isEmpty()) return 0;
        p.getPatterns().copyChannels (ids, &e.getUndoManager());
        auto& sel = p.getSelection();                        // the copies are selected (a second press goes on from them)
        sel.deselectAll();
        for (auto& c : made) sel.addToSelection (c.get());
        setTrackAnchor (p, *made.getLast(), true);
        p.selectTrack (made.getLast().get());
        return made.size();
    }

    // (2026-12-26, ideas-A 3) Next Double: a track like this one without its clips - "Lead Dbl 1", "Lead Dbl 2" ... - ready to record, the
    // tracks on the same input disarmed; the doubles go left and right by turns (Settings > Mixing > New tracks). Returns the status line
    inline bool canDouble (te::Track* t)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (t);
        return at != nullptr && ! TrackHelpers::isInstrumentTrack (*at) && at->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() == nullptr;
    }
    inline String nextDouble (Project& p, te::Track* t)
    {
        if (! p.hasEdit() || ! canDouble (t)) return "Next Double: choose the audio track with the lead first";
        auto& e = p.getEdit();
        if (e.getTransport().isRecording()) return "Stop the recording first";
        te::AudioTrack::Ptr lead (dynamic_cast<te::AudioTrack*> (t));
        if (const auto why = frozenText (lead.get()); why.isNotEmpty()) return why;
        auto numberIn = [] (const String& name, String& base)              // "Lead Dbl 2" -> "Lead", 2
        {
            const int i = name.lastIndexOf (" Dbl ");
            const auto n = i > 0 ? name.substring (i + 5) : String();
            const bool is = n.isNotEmpty() && n.containsOnly ("0123456789");
            base = is ? name.substring (0, i) : name;
            return is ? n.getIntValue() : 0;
        };
        String base; numberIn (lead->getName(), base);
        int n = 1;
        te::Track::Ptr after (lead.get());                                 // under the last double there is
        for (auto* x : te::getAudioTracks (e))
        {
            String b; const int k = numberIn (x->getName(), b);
            if (k == 0 || ! b.equalsIgnoreCase (base)) continue;
            n = jmax (n, k + 1);
            if (x->state.getParent() == lead->state.getParent() && x->state.getParent().indexOf (x->state) > after->state.getParent().indexOf (after->state)) after = x;
        }
        auto& um = e.getUndoManager();
        um.beginNewTransaction ("Next Double");
        te::Track::Ptr made = e.copyTrack (lead, te::TrackInsertPoint (*after, false));
        auto* copy = dynamic_cast<te::AudioTrack*> (made.get());
        if (copy == nullptr) return "Next Double: the track could not be made";
        for (auto& c : TrackHelpers::clipsInside (*copy)) c->removeFromParent();
        copy->setName (base + " Dbl " + String (n));
        copy->setMute (false);
        copy->state.removeProperty (RecSafe::id, &um);
        const int pan = roundToInt (Prefs::number ("mix.doublePan"));
        if (auto* vp = copy->getVolumePlugin())
        {
            vp->panParam->getCurve().clear (&um);                          // (the lead's pan moves are its own)
            vp->setPan ((n % 2 == 1 ? -1.0f : 1.0f) * (float) pan / 100.0f);
        }
        // the lead's input; what is armed on it is not recorded again
        StringArray from;
        for (auto in : e.getAllInputDevices())
            if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice && te::isOnTargetTrack (*in, *lead, 0))
            {
                for (auto id : in->getTargets()) in->setRecordingEnabled (id, false);
                [[maybe_unused]] auto res = in->setTarget (copy->itemID, false, &um, 0);
                in->setRecordingEnabled (copy->itemID, true);
                from.add (in->getInputDevice().getName());
            }
        if (from.isEmpty() && TrackHelpers::giveInputForArm (*copy))
            for (auto in : e.getAllInputDevices())
                if (te::isOnTargetTrack (*in, *copy, 0))
                {
                    for (auto id : in->getTargets()) if (id != copy->itemID) in->setRecordingEnabled (id, false);
                    in->setRecordingEnabled (copy->itemID, true);
                    from.add (in->getInputDevice().getName());
                }
        p.getSelection().selectOnly (copy);
        setTrackAnchor (p, *copy, false);
        p.selectTrack (copy);
        const int plugs = (int) TrackHelpers::fxSlots (copy->pluginList).size();
        return copy->getName() + (from.isEmpty() ? String (": no audio input to record from") : ": armed (" + from.joinIntoString (", ") + ")")
             + ", pan " + (pan == 0 ? String ("centre") : String (pan) + (n % 2 == 1 ? " % left" : " % right"))
             + ", " + String (plugs) + (plugs == 1 ? " plug-in" : " plug-ins") + " more to run";
    }
}

inline int depthOf (te::Track& t)
{
    int d = 0;
    for (auto p = t.getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) ++d;
    return d;
}

//==============================================================================
class Ruler : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    Ruler (Project& p, ArrangeView& v) : project (p), view (v) { startTimerHz (30); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.ruler);
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;

        // the cycle strip (top of the ruler): drag to draw a cycle, drag it to move, drag its ends,
        // click it to switch the cycle on / off
        auto& tr = edit.getTransport();
        auto strip = getLocalBounds().toFloat().removeFromTop ((float) stripH);
        g.setColour (c.bg0.withAlpha (0.55f)); g.fillRect (strip);
        if (hoverStrip && ! hasLoop())
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText ("drag here to draw a cycle", strip.reduced (8, 0), Justification::centredLeft);
        }
        if (hasLoop())
        {
            auto loop = tr.getLoopRange();
            auto lx1 = (float) view.secToX (loop.getStart().inSeconds());
            auto lx2 = (float) view.secToX (loop.getEnd().inSeconds());
            auto band = Rectangle<float> (lx1, strip.getY() + 1.5f, jmax (2.0f, lx2 - lx1), strip.getHeight() - 3.0f);
            auto on = tr.looping.get();
            auto col = cycleColour();
            if (on)
            {
                
                g.setColour (col);
            }
            else g.setColour (c.bg4);
            g.fillRoundedRectangle (band, 4.0f);
            // grips at the ends
            auto ink = on ? (col.getPerceivedBrightness() > 0.6f ? Colour (0xff181818) : Colours::white) : c.text3;
            g.setColour (ink.withAlpha (0.7f));
            for (auto x : { band.getX() + 4.0f, band.getRight() - 6.0f })
                if (band.getWidth() > 18.0f) { g.fillRect (x, band.getY() + 3.0f, 1.0f, band.getHeight() - 6.0f); g.fillRect (x + 2.0f, band.getY() + 3.0f, 1.0f, band.getHeight() - 6.0f); }
            if (band.getWidth() > 70.0f)
            {
                g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                auto& ts2 = edit.tempoSequence;
                auto bars = std::round ((ts2.toBeats (loop.getEnd()).inBeats() - ts2.toBeats (loop.getStart()).inBeats()) / jmax (1, ts2.getTimeSigAt (loop.getStart()).numerator.get()) * 1000.0) / 1000.0;
                g.drawText (on ? "Cycle, " + (bars == std::floor (bars) ? UI::whole (bars) : String (bars, 2)) + (bars == 1.0 ? " bar" : " bars") : String ("Cycle off"), band.reduced (10, 0), Justification::centred);
            }
        }

        // bars
        auto endSec = view.xToSec (getWidth());
        auto startBar = jmax (0, ts.toBarsAndBeats (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).bars);
        // the ticks never closer than ~6 px and the numbers ~44 px apart, at any zoom (1, 2, 4, 8 ... bars)
        const double barPx = view.pxPerSec * 60.0 / jmax (1.0, ts.getTempoAt (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).getBpm())
                             * jmax (1, ts.getTimeSigAt (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).numerator.get());
        int tickBars = 1, stepBars = 1;
        while (barPx * tickBars < 6.0 && tickBars < 4096) tickBars *= 2;
        while (barPx * stepBars < 72.0 && stepBars < 8192) stepBars *= 2;   // (room for the time under the number: 0:07.500)
        startBar -= startBar % tickBars;
        g.setFont (FontOptions (UI::fs (10.0f)));
        for (int bar = startBar; ; bar += tickBars)
        {
            auto t = ts.toTime (te::tempo::BarsAndBeats { bar, {} }).inSeconds();
            if (t > endSec) break;
            auto x = (float) view.pixelX (t);
            bool labelled = bar % stepBars == 0;
            g.setColour (c.line2);
            g.fillRect (x, labelled ? (float) stripH : (float) getHeight() - 4.0f, 1.0f, (float) getHeight());      // (the short ticks stay under the times)
            // the beats, short
            if (tickBars == 1)
                if (const int bpb = jmax (1, ts.getTimeSigAt (te::TimePosition::fromSeconds (t)).numerator.get()); barPx / bpb >= 7.0)
                    for (int b = 1; b < bpb; ++b)
                        g.fillRect ((float) view.pixelX (ts.toTime (te::tempo::BarsAndBeats { bar, te::BeatDuration::fromBeats (b) }).inSeconds()), (float) getHeight() - 2.0f, 1.0f, 2.0f);
            if (labelled)
            {
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                // (the playhead standing on this bar: its handle would cover the first digits)
                const float ph = (float) view.secToX (edit.getTransport().getPosition().inSeconds());
                const int tx = (int) x + (ph > x - 5.0f && ph < x + 9.0f ? jmax (5, (int) (ph - x) + 11) : 5);
                g.drawText (String (bar + 1), tx, stripH + 1, 60, 13, Justification::centredLeft);
                // the real time of this bar (tempo changes included): m:ss.mmm, or h:mm:ss.mmm after an hour
                const auto ms = (juce::int64) std::llround (jmax (0.0, t) * 1000.0);
                const auto h = ms / 3600000, mi = (ms / 60000) % 60, sc = (ms / 1000) % 60, mm = ms % 1000;
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (9.5f)));
                g.drawText (h > 0 ? String::formatted ("%d:%02d:%02d.%03d", (int) h, (int) mi, (int) sc, (int) mm) : String::formatted ("%d:%02d.%03d", (int) mi, (int) sc, (int) mm),
                            tx, stripH + 12, 72, 11, Justification::centredLeft);
                g.setFont (FontOptions (UI::fs (10.0f)));
            }
        }

        // markers (in the ruler only while the global Markers lane is hidden)
        const bool markerLane = Settings::get().getBoolValue ("global.open", true) && Settings::get().getBoolValue ("global.markers", true);
        for (auto m : edit.getMarkerManager().getMarkers())
        {
            if (markerLane) break;
            auto x = (float) view.secToX (m->getPosition().getStart().inSeconds());
            g.setColour (c.accent2);
            Path p; p.addTriangle (x - 4, 18, x + 4, 18, x, 24);
            g.fillPath (p);
            g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText (m->getName(), (int) x + 6, 13, 120, 12, Justification::centredLeft);
        }

        PlayheadLook::handle (g, (float) view.secToX (tr.getPosition().inSeconds()) + 0.5f, (float) getHeight());
    }

    static constexpr int stripH = 14;

    // the cycle colour: the theme's accent (saturated, never yellow / amber - user, 2026-11-07)
    static Colour cycleColour() { return P().mode; }

    bool hasLoop() const
    {
        auto l = project.getEdit().getTransport().getLoopRange();
        return l.getLength().inSeconds() > 0.01;
    }

    enum class LoopDrag { none, draw, move, start, end };

    LoopDrag zoneAt (int x) const
    {
        if (! hasLoop()) return LoopDrag::draw;
        auto l = project.getEdit().getTransport().getLoopRange();
        auto x1 = view.secToX (l.getStart().inSeconds()), x2 = view.secToX (l.getEnd().inSeconds());
        if (std::abs (x - x1) <= 6) return LoopDrag::start;
        if (std::abs (x - x2) <= 6) return LoopDrag::end;
        if (x > x1 && x < x2) return LoopDrag::move;
        return LoopDrag::draw;
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto inStrip = e.y < stripH;
        if (inStrip != hoverStrip) { hoverStrip = inStrip; repaint(); }
        if (! inStrip) { setMouseCursor (MouseCursor::NormalCursor); return; }
        switch (zoneAt (e.x))
        {
            case LoopDrag::start: case LoopDrag::end: setMouseCursor (MouseCursor::LeftRightResizeCursor); break;
            case LoopDrag::move: setMouseCursor (MouseCursor::DraggingHandCursor); break;
            default: setMouseCursor (MouseCursor::CrosshairCursor);
        }
    }
    void mouseExit (const MouseEvent&) override { if (hoverStrip) { hoverStrip = false; repaint(); } }

    // (307) the user's mouse actions for the ruler
    void mouseDown (const MouseEvent& e0) override
    {
        auto r = MouseActions::resolve ("ruler", e0.mods);
        if (r.special == MouseActions::nothing || r.special == MouseActions::playFromHere)
        {
            ignoreUp = true;                     // no scrub on the drag / release
            if (r.special == MouseActions::playFromHere)
            {
                auto& tr = project.getEdit().getTransport();
                tr.setPosition (view.playheadAt (project.getEdit(), e0.x, e0.mods));
                project.wakeForPlay(); tr.play (false);
            }
            return;
        }
        mouseDownStd (MouseActions::withMods (e0, r.mods));
    }

    std::function<void (const String&)> onStatus;

    void mouseDownStd (const MouseEvent& e)
    {
        auto& tr = project.getEdit().getTransport();
        downSec = snapSec (view.xToSec (e.x));
        view.press (e.x);
        if (e.mods.isPopupMenu())
        {
            // right-click: what can be done at this point of the song
            const double sec = downSec;
            const auto there = view.playheadAt (project.getEdit(), e.x, e.mods);
            PopupMenu m;
            m.addItem ("Move the Playhead Here", [&tr, there] { tr.setPosition (there); });
            m.addItem ("Play from Here", [this, &tr, there] { tr.setPosition (there); project.wakeForPlay(); tr.play (false); });
            m.addSeparator();
            const bool rec = tr.isRecording();      // (2026-12-26, session-3: the cycle stays as it is during a recording)
            m.addItem ("Cycle starts here", ! rec, false, [this, &tr, sec]
            {
                auto l = tr.getLoopRange(); const double e2 = l.getEnd().inSeconds() > sec + 0.05 ? l.getEnd().inSeconds() : sec + 4.0 * 60.0 / project.getEdit().tempoSequence.getBpmAt (te::TimePosition::fromSeconds (sec)) * 4.0;
                tr.setLoopRange ({ te::TimePosition::fromSeconds (sec), te::TimePosition::fromSeconds (e2) }); tr.looping = true; repaint();
            });
            m.addItem ("Cycle ends here", ! rec && hasLoop() &&tr.getLoopRange().getStart().inSeconds() < sec - 0.05, false, [this, &tr, sec]
            {
                tr.setLoopRange ({ tr.getLoopRange().getStart(), te::TimePosition::fromSeconds (sec) }); tr.looping = true; repaint();
            });
            m.addItem ("Cycle on / off", ! rec && hasLoop(), tr.looping.get(), [this, &tr] { tr.looping = ! tr.looping.get(); repaint(); });
            m.addSeparator();
            m.addItem ("Add a Marker Here", [this, sec]
            {
                auto& e2 = project.getEdit();
                e2.getUndoManager().beginNewTransaction ("Add marker");
                auto& mm = e2.getMarkerManager();
                if (auto mk = mm.createMarker (-1, te::TimePosition::fromSeconds (sec), {}, nullptr)) mk->setName ("Marker " + String (mm.getMarkers().size()));
                repaint();
            });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
            loopDrag = LoopDrag::none; ignoreUp = true;
            return;
        }
        ignoreUp = false;
        if (e.y < stripH)
        {
            if (tr.isRecording())       // (2026-12-26, session-3) it stopped the take
            {
                if (onStatus) onStatus ("Stop the recording first, then change the cycle");
                loopDrag = LoopDrag::none; ignoreUp = true;
                return;
            }
            loopDrag = zoneAt (e.x);
            startLoop = tr.getLoopRange();
            project.getEdit().getUndoManager().beginNewTransaction ("Cycle");
            HeldDrag::begin (*this, [this, on = tr.looping.get()]        // (2026-12-26, control-11) Esc: the cycle as it was
            {
                auto& t = project.getEdit().getTransport();
                if (dragged) { t.setLoopRange (startLoop); t.looping = on; }
                loopDrag = LoopDrag::none; dragged = false; ignoreUp = true; repaint();
            });
            return;
        }
        loopDrag = LoopDrag::none;
        tr.setPosition (view.playheadAt (project.getEdit(), e.x, e.mods));
        Playback::scrub (tr, true);
    }

    void mouseDrag (const MouseEvent& e0) override
    {
        if (ignoreUp) return;          // (a right-click menu is open)
        const auto e = view.edgeScrolled (e0, *this, true, false);       // (2026-12-26, arrange-35; control-2: the playhead too)
        auto& tr = project.getEdit().getTransport();
        if (loopDrag == LoopDrag::none) { tr.setPosition (view.playheadAt (project.getEdit(), e.x, MouseActions::resolve ("ruler", e.mods).mods)); return; }
        if (! dragged && ! reallyDragged (e0)) return;
        auto s = snapSec (view.xToSec (e.x));
        auto a = startLoop.getStart().inSeconds(), b = startLoop.getEnd().inSeconds();
        switch (loopDrag)
        {
            case LoopDrag::draw:  a = jmin (s, downSec); b = jmax (s, downSec); break;
            case LoopDrag::start: a = jmin (s, b - 0.05); break;
            case LoopDrag::end:   b = jmax (s, a + 0.05); break;
            case LoopDrag::move:
            {
                auto d = snapSec (startLoop.getStart().inSeconds() + view.xToSec (e.x) - view.pressSec) - a;
                d = jmax (-a, d);
                a += d; b += d;
                break;
            }
            case LoopDrag::none: break;
        }
        if (b - a > 0.01)
        {
            tr.setLoopRange ({ te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) });
            tr.looping = true;
        }
        dragged = true;
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        HeldDrag::end();
        // a click on the cycle = on / off
        if (loopDrag == LoopDrag::move && ! dragged)
        {
            auto& tr = project.getEdit().getTransport();
            tr.looping = ! tr.looping.get();
        }
        loopDrag = LoopDrag::none; dragged = false;
        if (ignoreUp) { ignoreUp = false; return; }
        Playback::scrub (project.getEdit().getTransport(), false);
        repaint();
    }

private:
    Project& project;
    ArrangeView& view;
    LoopDrag loopDrag = LoopDrag::none;
    te::TimeRange startLoop;
    bool dragged = false, hoverStrip = false, ignoreUp = false;
    double downSec = 0;

    double snapSec (double s) const
    {
        auto& ts = project.getEdit().tempoSequence;
        auto beats = ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, s))).inBeats();
        // the cycle follows the grid (at least whole beats); without snap it still lands on beats
        if (const auto mk = ModifierKeys::getCurrentModifiers(); mk.isShiftDown() || mk.isCommandDown()) return jmax (0.0, s);          // Shift or Cmd = free
        const double whole = 4.0 / jmax (1, ts.getTimeSigAt (te::TimePosition::fromSeconds (jmax (0.0, s))).denominator.get());      // (one beat of the signature, as a note)
        beats = ArrangeView::nearestLine (ts, beats, view.snap ? jmax (whole, view.gridBeats) : whole);       // (2026-12-26, arrange-11)
        return ts.toTime (te::BeatPosition::fromBeats (beats)).inSeconds();
    }

    void timerCallback() override
    {
        if (! isShowing()) return;
        auto& tr = project.getEdit().getTransport();
        gate.add (view.startSec).add (view.pxPerSec).add (getWidth()).add (tr.looping.get())
            .add (tr.getLoopRange().getStart().inSeconds()).add (tr.getLoopRange().getEnd().inSeconds())
            .add (std::round (view.secToX (tr.getPosition().inSeconds()))).add (view.snap).add (view.gridBeats)
            .add (view.marqueeStart).add (view.marqueeEnd).add (isMouseOver());
        if (gate.changed (1000.0)) repaint();
    }
    RedrawGate gate;
};

//==============================================================================
//==============================================================================
// Track colour palette: 24 hues x 4 shades (user 2026-12-22, was 16 x 3), Other colour, Random, Remove.
class ColourPalette : public Component
{
public:
    static constexpr int cols = 24, rows = 4, cell = 18, gap = 3;

    std::function<void (std::optional<Colour>)> onPick;   // nullopt = remove colour

    static Colour swatch (int col, int row)
    {
        return TrackPalette::wide (col, row);
    }

    ColourPalette()
    {
        for (auto* b : { &otherB, &randomB, &removeB }) addAndMakeVisible (b);
        otherB.onClick = [this] { pickOther(); };
        randomB.onClick = [this] { pick (swatch (Random::getSystemRandom().nextInt (cols), 1)); };     // a strong one (second row)
        removeB.onClick = [this] { if (onPick) onPick (std::nullopt); close(); };
        setSize (cols * (cell + gap) + gap + 16, rows * (cell + gap) + gap + 16 + 34);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c)
            {
                auto rc = cellRect (c, r).toFloat();
                g.setColour (swatch (c, r)); g.fillRoundedRectangle (rc, 3.0f);
                if (hover == Point<int> (c, r)) { g.setColour (Colours::white); g.drawRoundedRectangle (rc.expanded (1.0f), 3.0f, 1.5f); }
            }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8).removeFromBottom (26);
        otherB.setBounds (r.removeFromLeft (120)); r.removeFromLeft (6);
        randomB.setBounds (r.removeFromLeft (80)); r.removeFromLeft (6);
        removeB.setBounds (r.removeFromLeft (80));
    }

    void mouseMove (const MouseEvent& e) override { hover = cellAt (e.getPosition()); repaint(); }
    void mouseExit (const MouseEvent&) override { hover = { -1, -1 }; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        auto c = cellAt (e.getPosition());
        if (c.x >= 0) pick (swatch (c.x, c.y));
    }

private:
    UI::FlatButton otherB { String (juce::CharPointer_UTF8 ("Other colour\xe2\x80\xa6")) }, randomB { "Random" }, removeB { "Remove" };
    Point<int> hover { -1, -1 };

    Rectangle<int> cellRect (int c, int r) const { return { 8 + gap + c * (cell + gap), 8 + gap + r * (cell + gap), cell, cell }; }
    Point<int> cellAt (Point<int> p) const
    {
        for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) if (cellRect (c, r).contains (p)) return { c, r };
        return { -1, -1 };
    }
    void pick (Colour c) { if (onPick) onPick (c); close(); }
    void close() { if (auto* box = findParentComponentOfClass<CallOutBox>()) box->dismiss(); }

    void pickOther()
    {
        auto* cs = new ColourSelector (ColourSelector::showColourspace | ColourSelector::showSliders);
        cs->setSize (300, 280);
        cs->setCurrentColour (swatch (0, 1), dontSendNotification);      // (2026-12-24: its message recoloured everything before a colour was chosen)
        auto cb = onPick;
        struct L : public ChangeListener
        {
            std::function<void (std::optional<Colour>)> cb;
            void changeListenerCallback (ChangeBroadcaster* b) override { if (auto* c = dynamic_cast<ColourSelector*> (b)) if (cb) cb (c->getCurrentColour()); }
        };
        static L listener;
        listener.cb = cb;
        cs->addChangeListener (&listener);
        CallOutBox::launchAsynchronously (std::unique_ptr<Component> (cs), getScreenBounds(), nullptr);
        close();
    }
};

//==============================================================================
// Track Header Configuration (as in Logic): which buttons and controls every track header shows. Settings > Appearance >
// Track Header, or right-click a track header. One choice for all tracks.
namespace HeaderConfig
{
    struct Item { const char* key; const char* label; bool def; int group; };      // group 0 buttons, 1 controls, 2 other
    inline const std::vector<Item>& items()
    {
        static const std::vector<Item> v {
            { "th.onoff", "On / Off", false, 0 }, { "th.mute", "Mute", true, 0 }, { "th.solo", "Solo", true, 0 }, { "th.phase", "Phase Invert", true, 0 }, { "th.freeze", "Freeze", false, 0 },
            { "th.record", "Record", true, 0 }, { "th.input", "Input Monitoring", false, 0 }, { "th.automation", "Automation", true, 0 },
            { "th.volume", "Volume", true, 1 }, { "th.pan", "Pan", true, 1 },
            { "th.numbers", "Track Numbers", true, 2 }, { "th.colourBar", "Colour Column", false, 2 }, { "th.icons", "Track Icons", true, 2 },
            { "th.instrument", "Instrument Name", true, 2 } };
        return v;
    }
    inline bool on (const char* key) { return Prefs::flag (key); }
    // (asked 30 times a second by every track header: worked out at most every 100 ms, not 1800 times a second)
    inline int64 hash()
    {
        static int64 cached = -1; static double at = -1.0e9;
        const double now = Time::getMillisecondCounterHiRes();
        if (now - at < 100.0 && cached >= 0) return cached;
        int64 h = 0; for (auto& i : items()) h = h * 2 + (on (i.key) ? 1 : 0);
        cached = h; at = now;
        return h;
    }
    inline std::function<void (te::AudioTrack&)>& freezeHook() { static std::function<void (te::AudioTrack&)> f; return f; }   // (set by the main window)

    // the panel (as in Logic): a list in three groups; each row = the button's own coloured badge, a check box, the name
    struct Row : public Component
    {
        String key, label; int index = 0;
        Row (const Item& it, int i) : key (it.key), label (it.label), index (i) { setRepaintsOnMouseActivity (true); }
        void mouseUp (const MouseEvent& e) override { if (e.mouseWasClicked()) { Prefs::S().set (key, ! on (key.toRawUTF8())); repaint(); } }
        void paint (Graphics& g) override
        {
            const bool v = on (key.toRawUTF8());
            auto r = getLocalBounds().toFloat().reduced (8, 3);
            if (isMouseOver()) { g.setColour (Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (3, 1), 6.0f); }
            // the badge: what the button looks like in the header
            auto badge = r.removeFromLeft (24).withSizeKeepingCentre (24, 20);
            drawBadge (g, badge, index);
            r.removeFromLeft (10);
            // the check box
            auto box = r.removeFromLeft (16).withSizeKeepingCentre (16, 16);
            if (v) { g.setColour (P().accent); g.fillRoundedRectangle (box, 4.0f);
                     Path tick; tick.startNewSubPath (box.getX() + 3.8f, box.getCentreY()); tick.lineTo (box.getX() + 6.8f, box.getBottom() - 4.2f); tick.lineTo (box.getRight() - 3.5f, box.getY() + 4.0f);
                     g.setColour (Colours::white); g.strokePath (tick, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded)); }
            else   { g.setColour (Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (box, 4.0f); g.setColour (Colours::white.withAlpha (0.22f)); g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f); }
            r.removeFromLeft (10);
            g.setColour (v ? P().text : P().text2); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (label, r, Justification::centredLeft, true);
        }
        static void drawBadge (Graphics& g, Rectangle<float> b, int i)
        {
            const auto key = String (items()[(size_t) i].key);
            auto chip = [&] (Colour c, const String& letter)
            {
                g.setColour (c); g.fillRoundedRectangle (b, 5.0f);
                g.setColour (c.getPerceivedBrightness() > 0.7f ? Colour (0xff1a1a1a) : Colours::white);
                g.setFont (FontOptions (UI::fs (11.5f), Font::bold)); g.drawText (letter, b, Justification::centred);
            };
            const auto grey = Colour (0xff3a3a3a);
            if (key == "th.onoff")      { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                          Path p; p.addCentredArc (b.getCentreX(), b.getCentreY() + 0.8f, 5.2f, 5.2f, 0.0f, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
                                          p.startNewSubPath (b.getCentreX(), b.getCentreY() - 6.0f); p.lineTo (b.getCentreX(), b.getCentreY() - 0.6f);
                                          g.setColour (Colours::white); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded)); }
            else if (key == "th.mute")       chip (Colour (0xff3a86d8), "M");
            else if (key == "th.solo")       chip (UI::vivid (P().solo), "S");
            else if (key == "th.phase")      chip (Colour (0xff14b8a6), String (juce::CharPointer_UTF8 ("\xc3\x98")));     // (user 2026-12-22)          // (review DS3: no amber)
            else if (key == "th.freeze")     { g.setColour (Colour (0xff3aa0e8)); g.fillRoundedRectangle (b, 5.0f);
                                               Path p; for (int k = 0; k < 3; ++k) { const float a = MathConstants<float>::pi * (float) k / 3.0f;
                                                   p.startNewSubPath (b.getCentreX() - 5.5f * std::cos (a), b.getCentreY() - 5.5f * std::sin (a)); p.lineTo (b.getCentreX() + 5.5f * std::cos (a), b.getCentreY() + 5.5f * std::sin (a)); }
                                               g.setColour (Colours::white); g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded)); }
            else if (key == "th.record")     chip (Colour (0xffd9473f), "R");
            else if (key == "th.input")      chip (Colour (0xffe8782a), "I");
            else if (key == "th.automation") chip (P().neutralOn, "A");   // (2026-12-26, design-16 / 20: as the button now is)
            else if (key == "th.volume")     { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                               g.setColour (Colours::white.withAlpha (0.5f)); g.fillRoundedRectangle (b.getX() + 4, b.getCentreY() - 1, b.getWidth() - 8, 2, 1);
                                               g.setColour (Colours::white); g.fillEllipse (b.getX() + 13, b.getCentreY() - 3.5f, 7, 7); }
            else if (key == "th.pan")        { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                               auto c = b.getCentre(); g.setColour (Colours::white.withAlpha (0.85f)); g.drawEllipse (c.x - 6, c.y - 6, 12, 12, 1.4f);
                                               g.drawLine (c.x, c.y, c.x + 3.5f, c.y - 4.5f, 1.6f); }
            else if (key == "th.numbers")    chip (grey, "1");
            else if (key == "th.colourBar")  { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                               const uint32 cs[] = { 0xffcc2b3b, 0xffcba212, 0xff2bb250, 0xff0997cc };
                                               for (int k = 0; k < 4; ++k) { g.setColour (Colour (cs[k])); g.fillRect (b.getX() + 4 + k * 4.2f, b.getY() + 4, 3.2f, b.getHeight() - 8); } }
            else if (key == "th.icons")      { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                               if (! TrackIcons::all().empty()) TrackIcons::draw (g, TrackIcons::all().front().key, b.reduced (3.0f), Colour (0xff6fb8ff)); }
            else if (key == "th.instrument") { g.setColour (grey); g.fillRoundedRectangle (b, 5.0f);
                                               auto k = b.reduced (5, 5); g.setColour (Colours::white.withAlpha (0.9f)); g.fillRect (k);
                                               g.setColour (Colour (0xff1a1a1a)); for (int j = 1; j < 4; ++j) g.fillRect (k.getX() + k.getWidth() * j / 4.0f - 0.5f, k.getY(), 1.0f, k.getHeight());
                                               for (int j : { 1, 2 }) g.fillRect (k.getX() + k.getWidth() * j / 4.0f - 1.5f, k.getY(), 3.0f, k.getHeight() * 0.55f); }
        }
    };
    struct Panel : public Component, private Timer
    {
        OwnedArray<Row> rows;
        Panel()
        {
            for (int i = 0; i < (int) items().size(); ++i) addAndMakeVisible (rows.add (new Row (items()[(size_t) i], i)));
            setSize (250, 30 * (int) items().size() + 3 * 30 + 12);
            startTimerHz (10);          // (Settings may change the same choices: stay in step)
        }
        void timerCallback() override { for (auto* r : rows) r->repaint(); }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            const char* heads[] = { "Buttons", "Controls", "Other" };
            int y = 8;
            for (int gIdx = 0; gIdx < 3; ++gIdx)
            {
                g.setColour (P().text2); g.drawText (heads[gIdx], 12, y, 200, 22, Justification::centredLeft);
                y += 26;
                for (auto& it : items()) if (it.group == gIdx) y += 30;
                if (gIdx < 2) { g.setColour (P().line); g.fillRect (12, y + 1, getWidth() - 24, 1); }
                y += 4;
            }
        }
        void resized() override
        {
            int y = 8;
            for (int gIdx = 0; gIdx < 3; ++gIdx)
            {
                y += 26;
                for (int i = 0; i < rows.size(); ++i)
                    if (items()[(size_t) i].group == gIdx) { rows[i]->setBounds (0, y, getWidth(), 30); y += 30; }
                y += 4;
            }
        }
    };
    inline void showPanel (Component& near)
    {
        // (the Settings window at Appearance > Track Header, when the app has given it; the small panel otherwise)
        if (Prefs::ctx().trackHeaderPanel) { Prefs::ctx().trackHeaderPanel(); return; }
        CallOutBox::launchAsynchronously (std::make_unique<Panel>(), near.getScreenBounds(), nullptr);
    }
}

// (user 2026-12-22 23:35: "a drag selection leaves some clips unmarked") what a clip / header / lane shows as selected. paint() used to
// note it by itself, also when only a strip of it was drawn (the edge of the selection box, the playhead): the change then looked
// done and the rest kept the old look. Now a part drawn in another state means one full repaint at the next selection message.
struct LitState
{
    bool told = false, known = false, mixed = false;
    void painted (bool now)  { if (! known) { known = true; told = now; } else if (now != told) mixed = true; }
    bool changed (bool want) { const bool c = known && (want != told || mixed); if (known) told = want; mixed = false; return c; }
};

class TrackHeader : public Component, private te::ValueTreeAllEventListener, private AsyncUpdater, private Timer
{
public:
    TrackHeader (Project& p, ArrangeView& v, te::Track::Ptr t) : project (p), view (v), track (t)
    {
        track->state.addListener (this);
        addAndMakeVisible (nameLabel);
        nameLabel.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        nameLabel.setInterceptsMouseClicks (false, false);
        for (auto* b : { &muteB, &soloB, &recB, &onB, &freezeB, &inputB, &phaseB })
        {
            addAndMakeVisible (b);
            b->setClickingTogglesState (false);
        }
        onB.dimWhenOff = true;
        onB.setTooltip ("Track On / Off (off: it does no work at all)");
        muteB.setTooltip ("Mute"); soloB.setTooltip ("Solo  (Option-click: solo safe - other solos never silence this track)"); recB.setTooltip ("Record-arm this track  (Cmd-click: record safe - it cannot be armed)");
        freezeB.setTooltip ("Freeze: render the track to audio (frees the CPU)");
        // (user 2026-12-22) polarity (phase) invert: the track's own level stage (the mixer strip shows the same)
        phaseB.setTooltip ("Polarity (phase) invert");
        phaseB.onClick = [this]
        {
            if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
                if (auto vp = at->getVolumePlugin()) { vp->polarity = ! vp->polarity.get(); phaseB.setToggleState (vp->polarity.get(), dontSendNotification); }
        };
        inputB.setTooltip ("Input monitoring: hear the input while not recording (set for the input: every track on the same input follows)");
        onB.onClick = [this]
        {
            const bool off = ! (bool) track->state.getProperty ("maxTrackOff", false);
            project.getEdit().getUndoManager().beginNewTransaction (off ? "Track Off" : "Track On");      // (2026-12-26, session-33)
            track->state.setProperty ("maxTrackOff", off, &project.getEdit().getUndoManager());
            track->setProcessing (! off);
            project.getEdit().restartPlayback();
            update();
        };
        freezeB.onClick = [this]
        {
            if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
                if (auto& f = HeaderConfig::freezeHook()) { project.selectTrack (at); f (*at); update(); }
        };
        inputB.onClick = [this]
        {
            auto at = dynamic_cast<te::AudioTrack*> (track.get());
            if (at != nullptr && ! TrackHelpers::hasInput (*at) && TrackHelpers::armStatus) TrackHelpers::armStatus ("Choose an input for this track first");     // (2026-12-26, arrange-30)
            if (at != nullptr)
                for (auto in : project.getEdit().getAllInputDevices())
                    if (te::isOnTargetTrack (*in, *at, 0))
                    {
                        auto& dev = in->getInputDevice();
                        dev.setMonitorMode (dev.getMonitorMode() == te::InputDevice::MonitorMode::on ? te::InputDevice::MonitorMode::automatic
                                                                                                    : te::InputDevice::MonitorMode::on);
                    }
            update();
        };
        if ((bool) track->state.getProperty ("maxTrackOff", false)) track->setProcessing (false);
        muteB.onClick = [this] { project.toggleMute (*track); update(); };             // (2026-12-26, mixer-26: every selected track)
        soloB.onClick = [this] { project.clickSolo (*track); update(); repaint(); };
        recB.onClick  = [this] { if (! RecSafe::intercept (*track)) { toggleArm(); project.armLike (*track); } update(); repaint(); };
        addAndMakeVisible (autoB);
        autoB.setClickingTogglesState (false);
        refreshKeyTips();
        autoB.onClick = [this] { Automation::setShown (*track, ! Automation::isShown (*track)); view.changed(); };
        addChildComponent (paramBox);
        addChildComponent (modeB);
        modeB.setTooltip ("Automation mode: Read / Touch / Latch / Write (click to choose)");
        modeB.onClick = [this]
        {
            auto at = track.get();
            if (at == nullptr) return;
            PopupMenu m;
            const te::AutomationMode modes[] = { te::AutomationMode::read, te::AutomationMode::touch, te::AutomationMode::latch, te::AutomationMode::write };
            const char* names[] = { "Read", "Touch", "Latch", "Write" };
            for (int i = 0; i < 4; ++i)
                m.addItem (names[i], true, at->automationMode.get() == modes[i], [this, at, mode = modes[i]]
                {
                    at->automationMode = mode;
                    if (mode != te::AutomationMode::read) project.getEdit().getAutomationRecordManager().setWritingAutomation (true);
                    updateModeButton();
                });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&modeB));
        };
        paramBox.onChange = [this]
        {
            auto idx = paramBox.getSelectedItemIndex();
            if (isPositiveAndBelow (idx, boxKeys.size()))
                for (auto* p : Automation::paramsFor (*track))
                    if (Automation::keyFor (*p) == boxKeys[idx]) { Automation::choose (*track, *p); break; }
        };
        paramBox.before = [this] { refreshParamBox(); };
        addAndMakeVisible (volume);
        volume.getProperties().set ("level", 0.0f);     // the capsule with the live level (see MaxLookAndFeel)
        volume.getProperties().set ("plain", true); pan.getProperties().set ("plain", true);   // Logic's plain grey thumb / knob
        // the wheel scrolls / zooms the tracks (Option + up / down = track height), it never turns these (as in Logic)
        volume.setScrollWheelEnabled (false);
        pan.setScrollWheelEnabled (false);
        volume.mousePlace = "fader"; pan.mousePlace = "pan";
        volume.setSliderStyle (Slider::LinearHorizontal);
        volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (auto vp = at->getVolumePlugin())
            {
                volume.setRange (0, 1, 0);
                volume.setValue (vp->getSliderPos(), dontSendNotification);
                // (2026-12-26, mixer-26: the other selected tracks move by the same dB; arrange-12: the automation knows the fader is held)
                volume.onValueChange = [this, vp] { vp->setSliderPos ((float) volume.getValue()); gang.moved (*track); };
                volume.onDragStart = [this, vp] { project.getEdit().getUndoManager().beginNewTransaction ("Fader"); heldParam.begin (vp->volParam.get()); gang.begin (project, *track); };
                volume.onDragEnd = [this] { gang.end(); heldParam.end(); };
                volume.setDoubleClickReturnValue (true, te::decibelsToVolumeFaderPosition (0.0f));
            }
        // (user, 22:36: "AUTO FX and every bus folder: the volume should work") a folder's fader is its bus level
        if (auto ft = dynamic_cast<te::FolderTrack*> (track.get()))
        {
            te::Track::Ptr keep (ft);
            volume.setRange (0, 1, 0);
            volume.setValue (TrackHelpers::folderSliderPos (*ft), dontSendNotification);
            volume.onValueChange = [this, keep] { if (auto f = dynamic_cast<te::FolderTrack*> (keep.get())) TrackHelpers::setFolderSliderPos (*f, (float) volume.getValue()); gang.moved (*track); };
            // (2026-12-26, app4-7: the automation knows the folder's fader is held)
            volume.onDragStart = [this, keep] { project.getEdit().getUndoManager().beginNewTransaction ("Folder level"); if (auto f = dynamic_cast<te::FolderTrack*> (keep.get())) heldParam.begin (TrackHelpers::folderLevelParam (*f)); gang.begin (project, *track); };
            volume.onDragEnd = [this] { gang.end(); heldParam.end(); };
            volume.setDoubleClickReturnValue (true, te::decibelsToVolumeFaderPosition (0.0f));
            volume.setTooltip ("The folder level (everything in the folder)");
        }
        addAndMakeVisible (pan);
        pan.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        pan.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        pan.setRange (-1.0, 1.0, 0.0);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.setPopupDisplayEnabled (true, false, nullptr);
        pan.textFromValueFunction = [] (double v) { auto p = roundToInt (v * 100.0); return p == 0 ? String ("centre") : (p < 0 ? "L" + String (-p) : "R" + String (p)); };
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (auto vp = at->getVolumePlugin())
            {
                pan.setValue (vp->getPan(), dontSendNotification);
                pan.onValueChange = [this, vp] { vp->setPan ((float) pan.getValue()); };
                pan.onDragStart = [this, vp] { project.getEdit().getUndoManager().beginNewTransaction ("Pan"); heldParam.begin (vp->panParam.get()); };
                pan.onDragEnd = [this] { heldParam.end(); };
            }
        // (2026-12-26, arrange-42) the level in dB while it is dragged
        volume.textFromValueFunction = [] (double v) { return Decibels::toString (te::volumeFaderPositionToDB ((float) v), 1); };
        volume.setPopupDisplayEnabled (true, false, nullptr);
        for (auto* b : { &muteB, &soloB, &recB, &autoB, &onB, &freezeB, &inputB, &phaseB }) b->quiet = true;   // they sit in pill groups (painted by the header)
        configHash = HeaderConfig::hash();
        if (isFolder()) { recB.setVisible (false); autoB.setVisible (ArrangeView::canAutomate (*track)); }
        update();
        attachMeter();
        startTimerHz (30);
    }

    ~TrackHeader() override
    {
        stopTimer();
        // the track's level meter is detached from only when it is still the one this header joined (still in the
        // edit); otherwise its memory may be gone, or it may still hold the client: then the client is left behind
        // (never freed), so nothing ever writes into freed memory either way
        if (measurer != nullptr)
        {
            bool alive = false;
            if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
                if (auto lm = at->getLevelMeterPlugin())
                    alive = &lm->measurer == measurer && te::findTrackForID (track->edit, track->itemID) == track.get();
            if (alive) measurer->removeClient (*meterClient);
            else (void) meterClient.release();
        }
        track->state.removeListener (this);
    }

    te::Track* getTrack() const { return track.get(); }
    std::function<void()> onLayoutChanged;
    static constexpr int numberW = 26;       // the numbered colour column on the left

    bool isFolder() const       { return dynamic_cast<te::FolderTrack*> (track.get()) != nullptr; }

    // lit: the selected track, and every track in a multi-selection (Shift / Cmd + click, Shift + Up / Down)
    bool wantSel() const { return project.selectedTrack.get() == track.get() || (project.hasEdit() && project.getSelection().isSelected (track.get())); }
    LitState lit;                               // (290) a selection change repaints only the headers that differ

    void paint (Graphics& g) override
    {
        auto& c = P();
        bool sel = wantSel();
        lit.painted (sel);
        auto col = TrackHelpers::colourOf (*track);
        volume.getProperties().set ("trackColour", (int64) col.getARGB());
        pan.getProperties().set ("trackColour", (int64) col.getARGB());
        auto indent = depthOf (*track) * 14;
        g.fillAll (sel ? c.headerSel : (isFolder() ? c.bg2 : c.header));
        g.setColour (c.line);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
        // the track's number on a column in its colour (Logic Pro 13)
        const bool colourBar = HeaderConfig::on ("th.colourBar"), numbers = HeaderConfig::on ("th.numbers");
        g.setColour (colourBar ? col : (sel ? c.headerSel : c.header).brighter (0.04f));
        g.fillRect (indent, 0, numberW, getHeight() - 1);
        if (! colourBar)
        {
            // a thin edge in the track's colour, the number in grey beside it
            g.setColour (sel ? c.headerSel : (isFolder() ? c.bg2 : c.header)); g.fillRect (indent, 0, numberW, getHeight() - 1);
            g.setColour (col); g.fillRect (indent, 0, 6, getHeight() - 1);
            g.setColour (Colours::black.withAlpha (0.22f)); g.fillRect (indent + numberW, 0, 1, getHeight() - 1);      // (the number has a column of its own)
        }
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()); at != nullptr && getHeight() >= 22 && numbers)
        {
            g.setColour (! colourBar ? (sel ? c.text : c.text2) : col.getPerceivedBrightness() > 0.72f ? Colour (0xff141414) : Colours::white);
            g.setFont (FontOptions (UI::fs (numberW >= 20 ? 11.5f : 10.0f)));
            g.drawText (String (at->getAudioTrackNumber()), Rectangle<int> (indent + (colourBar ? 0 : 6), 0, numberW - (colourBar ? 0 : 6), colourBar ? jmin (getHeight() - 1, 40) : getHeight() - 1 - ArrangeView::automationHeight (*track)), Justification::centred);      // (design-12: not under the automation row)
        }
        // M S and R A sit in two pill groups (Logic Pro 13: #404040 capsules on the #262626 header)
        auto pill = [&] (Component& a, Component& b)
        {
            if (! a.isVisible()) return;
            auto r = a.getBounds().getUnion (b.isVisible() ? b.getBounds() : a.getBounds()).toFloat();
            if (ThemeManager::get().isLogicTheme()) g.setColour (Colours::black.withAlpha (0.22f));
            else g.setColour (Colour (0xff323232));
            g.fillRoundedRectangle (r, 6.0f);
        };
        // (design/main_window_2026-12-22.png) M S phase and R I A sit in joined groups with a hairline between
        auto group = [&] (std::initializer_list<Component*> bs)
        {
            Component* first = nullptr; Component* last = nullptr;
            for (auto* b : bs) if (b->isVisible()) { if (first == nullptr) first = b; last = b; }
            if (first == nullptr) return;
            pill (*first, *last);
            g.setColour (Colours::black.withAlpha (0.35f));
            for (auto* b : bs) if (b->isVisible() && b != first) g.fillRect ((float) b->getX() - 0.5f, (float) b->getY() + 4.0f, 1.0f, (float) b->getHeight() - 8.0f);
        };
        group ({ &onB }); group ({ &muteB, &soloB, &phaseB }); group ({ &freezeB }); group ({ &recB, &inputB, &autoB });

        // the instrument drawn in lines in the track colour (a soft halo when the icon is big)
        if (HeaderConfig::on ("th.icons"))
        {
            // (2026-12-23, measured: a track colour of brightness 0.68 / saturation 0.85 gives an icon of 0.98 / 0.65) the icon is a
            // clear, lighter tint of the track colour, the clip body is the colour itself
            const float grey = col.getSaturation() < 0.35f ? 1.25f : 1.45f;
            auto ink = Colour::fromHSV (col.getHue(), col.getSaturation() * 0.77f, jmin (sel ? 1.0f : 0.96f, col.getBrightness() * grey), 1.0f);
            TrackIcons::draw (g, TrackIcons::keyFor (*track), iconArea, ink);
        }
        if (auto grp = Groups::groupOf (*track); grp > 0)
        {
            auto badge = Rectangle<float> (getWidth() - 22.0f, (float) getHeight() - 20.0f, 16.0f, 14.0f);
            g.setColour (Groups::colour (grp)); g.fillRoundedRectangle (badge, 3.0f);
            g.setColour (Colours::black); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText (Groups::letter (grp), badge, Justification::centred);
        }

        if (isFolder())
        {
            bool open = view.collapsed.count (track->itemID) == 0;
            Path tri;
            // (in the number's column, so a folder's icon and name stand in line with the tracks')
            const float tx = (float) indent + 12.0f, ty = (float) (getHeight() - ArrangeView::automationHeight (*track)) * 0.5f;
            if (open) tri.addTriangle (tx, ty - 2.5f, tx + 8.0f, ty - 2.5f, tx + 4.0f, ty + 2.5f);
            else      tri.addTriangle (tx + 1.5f, ty - 4.0f, tx + 1.5f, ty + 4.0f, tx + 6.5f, ty);
            g.setColour (c.text2); g.fillPath (tri);
            g.setColour (sel ? c.text2 : c.text3);
            g.setFont (FontOptions (UI::fs (10.0f)));
            auto* ft = dynamic_cast<te::FolderTrack*> (track.get());      // (2026-12-26, app4-14: a plain folder is no bus)
            g.drawText (ft != nullptr && ft->isSubmixFolder() ? String (juce::CharPointer_UTF8 ("Folder \xc2\xb7 bus")) : String ("Folder"), getLocalBounds().withTrimmedRight (8).withHeight (28), Justification::centredRight);
        }
        else if (TrackHelpers::roleOf (*track) == "rackChannel")
        {
            g.setColour (sel ? c.text2 : c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText ("Rack", getLocalBounds().withTrimmedRight (8).withHeight (26), Justification::centredRight);
        }
        else if (auto inst = HeaderConfig::on ("th.instrument") ? TrackHelpers::findInstrument (track.get()) : nullptr)
        {
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (inst->getName(), getLocalBounds().withTrimmedRight (8).withHeight (26), Justification::centredRight, true);
        }
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()); at != nullptr && at->isFrozen (te::Track::anyFreeze))
        {
            // frozen: a cool tint and a FROZEN tag
            g.setColour (Colour (0xff7fc8ff).withAlpha (0.12f)); g.fillRect (getLocalBounds());
            auto tagArea = getLocalBounds().withTrimmedRight (6).withHeight (26).removeFromRight (90);
            g.setColour (project.selectedTrack.get() == track.get() ? c.headerSel : c.header); g.fillRect (tagArea);
            g.setColour (Colour (0xff7fc8ff).withAlpha (0.12f)); g.fillRect (tagArea);
            auto tag = tagArea.removeFromRight (56).withSizeKeepingCentre (54, 14).toFloat();
            g.setColour (Colour (0xff7fc8ff)); g.fillRoundedRectangle (tag, 3.0f);
            g.setColour (Colour (0xff10202c)); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText ("FROZEN", tag, Justification::centred);
        }
    }

    // solo: a solid amber outline; mute dims the whole header (record-armed is the solid red R button itself)
    void paintOverChildren (Graphics& g) override
    {
        if (soloB.isVisible() && soloB.getToggleState())
        {
            g.setColour (P().solo);
            g.drawRoundedRectangle (soloB.getBounds().toFloat().expanded (1.0f), 5.0f, 1.5f);
        }
        if (recB.isVisible() && track != nullptr && RecSafe::is (*track))       // (303) record safe: a dot under the R
        {
            auto b = recB.getBounds().toFloat();
            g.setColour (UI::vivid (P().rec)); g.fillEllipse (b.getCentreX() - 2.0f, b.getBottom() + 1.0f, 4.0f, 4.0f);
        }
        if (soloB.isVisible() && track != nullptr && SoloSafe::is (*track))     // (302) solo safe: a dot under the S
        {
            auto b = soloB.getBounds().toFloat();
            g.setColour (UI::vivid (P().solo)); g.fillEllipse (b.getCentreX() - 2.0f, b.getBottom() + 1.0f, 4.0f, 4.0f);
        }
        if (muteB.getToggleState())
        {
            g.setColour (P().lane.withAlpha (0.35f));
            g.fillRect (getLocalBounds().toFloat());
        }
    }

    void resized() override
    {
        auto indent = depthOf (*track) * 14;
        auto autoH = ArrangeView::automationHeight (*track);
        auto full = getLocalBounds();
        auto autoArea = full.removeFromBottom (autoH);
        paramBox.setVisible (autoH > 0);
        if (autoH == 0) modeB.setVisible (false);
        if (autoH > 0)
        {
            refreshParamBox();
            auto row = autoArea.withTrimmedLeft (indent + numberW + 10).reduced (0, 8).withTrimmedRight (10).withHeight (24);
            modeB.setVisible (true);
            if (modeB.isVisible()) { modeB.setBounds (row.removeFromLeft (52).reduced (0, 2)); row.removeFromLeft (6); updateModeButton(); }
            paramBox.setBounds (row);
        }
        autoB.setToggleState (autoH > 0, dontSendNotification);
        // (measured beside the reference, 2026-12-22 21:39, a 61 point track: icon 28, name and buttons on one left edge at 77,
        // buttons 21 x 20 close under the name, slider 19 high, knob 25)
        auto r = full.withTrimmedLeft (indent + numberW + 10).reduced (0, 6);
        auto small = full.getHeight() < 50;
        // the icon: its own column, centred on the track, growing with the track height
        iconArea = {};
        if (HeaderConfig::on ("th.icons"))
        {
            auto sz = small ? jlimit (14, 28, full.getHeight() - 10) : jlimit (28, 64, roundToInt (full.getHeight() * 0.49f));
            auto col = r.removeFromLeft (sz);
            iconArea = Rectangle<int> (col.getX(), full.getCentreY() - sz / 2, sz, sz).toFloat();
            r.removeFromLeft (small ? 7 : 9);
        }
        if (small) r = r.withSizeKeepingCentre (r.getWidth(), 18);
        nameLabel.setFont (FontOptions (UI::fs (small ? 12.5f : 14.0f)));      // Logic Pro 13: track names in the regular weight
        // (2026-11-26, user) a long name does not get cut at the edge any more: on a tall track it breaks into two lines (the
        // name block grows by one line), and the whole block (name, buttons, volume) sits in the middle of the free height
        // instead of hugging the top with an empty space under it
        int nameH = 18;
        if (! small)
        {
            GlyphArrangement ga;
            ga.addLineOfText (nameLabel.getFont(), nameLabel.getText(), 0.0f, 0.0f);
            const int availW = r.getWidth() - 60 - 4;
            if (ga.getBoundingBox (0, -1, true).getWidth() > (float) availW && r.getHeight() >= 18 + 4 + 20 + 6 + 17 + 4) nameH = 34;
            const int blockH = nameH + 4 + 20;
            if (r.getHeight() > blockH + 2) r.removeFromTop ((r.getHeight() - blockH) / 2);
        }
        auto nameRow = r.removeFromTop (nameH);
        nameLabel.setBorderSize (BorderSize<int> (0, 1, 0, 2));
        nameLabel.setBounds (nameRow.withTrimmedRight (60));
        if (small) { for (auto* b : { &muteB, &soloB, &recB, &autoB, &onB, &freezeB, &inputB, &phaseB }) b->setVisible (false); volume.setVisible (false); pan.setVisible (false); return; }
        using HeaderConfig::on;
        const bool audio = dynamic_cast<te::AudioTrack*> (track.get()) != nullptr && ! isFolder();
        onB.setVisible (on ("th.onoff"));
        muteB.setVisible (on ("th.mute")); soloB.setVisible (on ("th.solo"));
        freezeB.setVisible (audio && on ("th.freeze"));
        phaseB.setVisible (audio && on ("th.phase"));
        recB.setVisible (audio && on ("th.record")); inputB.setVisible (audio && on ("th.input"));
        autoB.setVisible (ArrangeView::canAutomate (*track) && on ("th.automation"));
        volume.setVisible (on ("th.volume"));
        r.removeFromTop (4);
        // (2026-11-14, review DS8, design/ds_fixes_2026-11-14.png) each button 26 x 24 px (was 21 x 18 in shared pills):
        // 3 px apart inside a group (power | M S | freeze | R I | A), 8 px between groups
        auto row = r.removeFromTop (20);
        const int bw = 21, sep = 6;
        auto place = [&] (UI::FlatButton& b, int gap) { if (! b.isVisible()) return; b.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (gap); };
        place (onB, sep);
        place (muteB, soloB.isVisible() || phaseB.isVisible() ? 0 : sep); place (soloB, phaseB.isVisible() ? 0 : sep); place (phaseB, sep);
        place (freezeB, sep);
        place (recB, inputB.isVisible() || autoB.isVisible() ? 0 : sep); place (inputB, autoB.isVisible() ? 0 : sep);
        place (autoB, sep);
        pan.setVisible (! isFolder() && on ("th.pan") && row.getWidth() > (volume.isVisible() ? 72 : 30));
        if (pan.isVisible()) { pan.setBounds (row.removeFromRight (32).withSizeKeepingCentre (26, 26)); }
        // the volume capsule (with the live level): as long and tall as the row allows
        if (volume.isVisible()) volume.setBounds (row.withTrimmedRight (pan.isVisible() ? 3 : 8).withSizeKeepingCentre (jmax (10, row.getWidth() - (pan.isVisible() ? 3 : 8)), 19));
    }

    // (307) the user's mouse actions for the track header
    bool headerNothing = false;
    void mouseDown (const MouseEvent& e0) override
    {
        auto r = MouseActions::resolve ("header", e0.mods);
        headerNothing = r.special == MouseActions::nothing;
        if (headerNothing) return;
        mouseDownStd (MouseActions::withMods (e0, r.mods));
    }

    bool ignoreDrag = false, plainPress = false;        // (2026-12-26, arrange-6 / arrange-8)
    void mouseDownStd (const MouseEvent& e)
    {
        resizing = false;
        // (user 2026-12-27 00:49: two tracks dragged to the end of the project, one of them grew instead) asked once, at the press: when the list scrolls under
        // the drag, the place of the press moves along with this header and came to lie on its lower edge
        onEdge = e.y > getHeight() - 7 && e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu();
        pressX = e.x;
        dragStartH = getHeight();            // (first: a press on the triangle left it 0, and the smallest movement made the row 28 px high)
        ignoreDrag = false;
        plainPress = e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu() && ! e.mods.isShiftDown() && ! e.mods.isCommandDown();
        if (! e.mods.isPopupMenu())
            HeldDrag::begin (*this, [this, h = view.heights.count (track->itemID) != 0 ? view.heights[track->itemID] : 0]        // (2026-12-26, control-11) Esc: the track stays where, and as high as, it was
            {
                if (resizing) { if (h > 0) view.heights[track->itemID] = h; else view.heights.erase (track->itemID); view.changed(); }
                if (reordering) { setAlpha (1.0f); setMouseCursor (MouseCursor::NormalCursor); if (onReorder) onReorder (*this, -1000000, true); }
                reordering = resizing = plainPress = false; ignoreDrag = true;
            });
        if (! e.mods.isPopupMenu()) dropMarquee (project.getEdit(), view);       // (arrange-2)
        // as in the Finder (FinderSel): click = only this, Cmd = in / out, Shift = the anchor .. this
        if (e.mods.isPopupMenu() && project.getSelection().isSelected (track.get())) project.selectTrack (track.get());   // (the menu works on the selection)
        else FinderSel::clickTrack (project, view, *track, e.mods);
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (TrackHelpers::findInstrument (at) != nullptr)
                project.routeMidiTo (at);

        if (isFolder() && e.x >= depthOf (*track) * 14 + 7 && e.x < depthOf (*track) * 14 + numberW + 2 && std::abs (e.y - (getHeight() - ArrangeView::automationHeight (*track)) / 2) < 14)
        {
            if (view.collapsed.count (track->itemID)) view.collapsed.erase (track->itemID);
            else view.collapsed.insert (track->itemID);
            view.changed();
            ignoreDrag = true; plainPress = false;
            return;
        }

        if (e.mods.isPopupMenu()) showMenu();
        else if (e.x < depthOf (*track) * 14 + numberW) { showPalette(); ignoreDrag = true; plainPress = false; }          // the colour column (of the whole selection)
    }

    // drag the header up / down to move the track (and the other selected tracks with it)
    std::function<void (TrackHeader&, int screenY, bool finished)> onReorder;
    bool reordering = false, resizing = false, onEdge = false;
    int pressX = 0;

    void mouseDrag (const MouseEvent& e) override
    {
        if (headerNothing || ignoreDrag) return;
        // drag the bottom edge to resize the track
        if (onEdge && ! reordering)
        {
            if (! resizing && ! reallyDragged (e)) return;      // (2026-12-26, control-12: a click near the edge changed the height)
            resizing = true;
            // up to a whole screen tall
            auto maxH = jmax (300, (getParentComponent() != nullptr ? getParentComponent()->getHeight() : 600) - 8);
            view.heights[track->itemID] = jlimit (28, maxH, dragStartH - ArrangeView::automationHeight (*track) + e.getDistanceFromDragStartY());
            view.changed();
            return;
        }
        if (e.mods.isPopupMenu() || pressX < 6) return;
        if (! reordering && std::abs (e.getDistanceFromDragStartY()) > 5)
        {
            reordering = true;
            setMouseCursor (MouseCursor::DraggingHandCursor);
            setAlpha (0.55f);
        }
        if (reordering)       // (2026-12-26, arrange-35: the list scrolls at its top and bottom edge)
        {
            const auto e2 = view.edgeScrolled (e, *this, false, true);
            if (onReorder) onReorder (*this, e2.getScreenY(), false);
        }
    }

    void mouseUp (const MouseEvent& e) override
    {
        HeldDrag::end();
        if (! reordering)
        {
            // (arrange-8) a plain click without a drag on one of several selected tracks: only this one now
            if (plainPress && ! headerNothing && e.getDistanceFromDragStart() < 4 && project.getSelection().getItemsOfType<te::Track>().size() > 1)
            {
                project.getSelection().selectOnly (track.get());
                FinderSel::setTrackAnchor (project, *track, false);
            }
            plainPress = false;
            return;
        }
        plainPress = false;
        reordering = false;
        setAlpha (1.0f);
        setMouseCursor (MouseCursor::NormalCursor);
        if (onReorder) onReorder (*this, e.getScreenY(), true);     // may rebuild the headers: nothing after this
    }

    void mouseMove (const MouseEvent& e) override
    {
        setMouseCursor (e.y > getHeight() - 7 ? MouseCursor::UpDownResizeCursor : MouseCursor::NormalCursor);
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        // (2026-12-26, control-12) not on the triangle, the colour column or the edge that changes the height: a folder opened and closed quickly asked for a name
        if (e.x < depthOf (*track) * 14 + numberW || e.getMouseDownY() > getHeight() - 8 || e.mods.isPopupMenu()) return;
        rename();
    }

    // (2026-12-26, commands-35) Tab / Shift+Tab while naming: this name is kept and the next / previous track's opens
    struct RenameTab : public KeyListener
    {
        TrackHeader& h;
        RenameTab (TrackHeader& x) : h (x) {}
        bool keyPressed (const KeyPress& k, Component*) override
        {
            if (! k.isKeyCode (KeyPress::tabKey)) return false;
            Array<TrackHeader*> all;
            if (auto* p = h.getParentComponent()) for (auto* c : p->getChildren()) if (auto* t = dynamic_cast<TrackHeader*> (c); t != nullptr && t->isVisible()) all.add (t);
            std::sort (all.begin(), all.end(), [] (TrackHeader* a, TrackHeader* b) { return a->getY() < b->getY(); });
            auto* next = all[all.indexOf (&h) + (k.getModifiers().isShiftDown() ? -1 : 1)];
            if (next == nullptr) return true;
            MessageManager::callAsync ([sp = SafePointer<TrackHeader> (next)]
            {
                if (sp == nullptr) return;
                if (sp->onShow) sp->onShow (*sp->track);
                sp->rename();                                // (takes the keyboard: the name before is kept by its onFocusLost)
            });
            return true;
        }
    } renameTab { *this };
    static inline std::function<void (te::Track&)> onShow;       // scrolls to a track (set by the main window)

    void rename()
    {
        auto* ed = new TextEditor();
        ed->setText (track->getName());
        ed->setBounds (nameLabel.getBounds().expanded (2));
        addAndMakeVisible (ed);
        ed->grabKeyboardFocus(); ed->selectAll();
        // (2026-12-26, arrange-33) the header can be gone before the editor (the track removed, another project): the field keeps the track's ID, not
        // the header, and is deleted once
        auto done = std::make_shared<bool> (false);
        Component::SafePointer<TextEditor> safeEd (ed);
        auto finish = [safeEd, done, id = track->itemID, edit = &project.getEdit()] (bool keep)
        {
            if (*done || safeEd == nullptr) return;
            *done = true;
            if (keep && LiveEdit::current == edit)
                if (auto* t = te::findTrackForID (*edit, id); t != nullptr && t->getName() != safeEd->getText())
                { edit->getUndoManager().beginNewTransaction ("Rename Track"); t->setName (safeEd->getText()); }
            MessageManager::callAsync ([safeEd] { delete safeEd.getComponent(); });
        };
        ed->onReturnKey = [finish] { finish (true); };
        ed->onFocusLost = [finish] { finish (true); };
        ed->addKeyListener (&renameTab);
        ed->onEscapeKey = [finish] { finish (false); };
    }

    // --- the right-click menu: a card for the track (its icon, name, what it holds), its colours and icons in
    //     place (they change at once, the menu stays open), then the actions with their icons and keys
    static inline std::function<void (const String& action, te::Track&)> trackAction;     // set by the main window
    static inline std::function<String (const String& action)> shortcutOf;
    void refreshKeyTips() { autoB.setTooltip (UI::withKey ("Show / hide automation", "automation")); }          // (2026-12-26, app-8-16)

    static std::unique_ptr<Drawable> glyph (const String& name, Colour c)
    {
        Path p;
        auto line = [&] (float x0, float y0, float x1, float y1) { p.startNewSubPath (x0, y0); p.lineTo (x1, y1); };
        if (name == "pen")    { p.startNewSubPath (3, 13); p.lineTo (3, 10); p.lineTo (11, 2); p.lineTo (14, 5); p.lineTo (6, 13); p.closeSubPath(); }
        if (name == "dup")    { p.addRectangle (2, 5, 8, 8); p.addRectangle (5, 2, 8, 8); }
        if (name == "plus")   { line (3, 8, 13, 8); line (8, 3, 8, 13); }
        if (name == "folder") { p.startNewSubPath (2, 4); p.lineTo (6, 4); p.lineTo (8, 6); p.lineTo (14, 6); p.lineTo (14, 13); p.lineTo (2, 13); p.closeSubPath(); }
        if (name == "group")  { p.addEllipse (2.5f, 4, 6, 6); p.addEllipse (7.5f, 4, 6, 6); }
        if (name == "snow")   { for (int a = 0; a < 3; ++a) { const float t = a * MathConstants<float>::pi / 3.0f; line (8 - 6 * std::cos (t), 8 - 6 * std::sin (t), 8 + 6 * std::cos (t), 8 + 6 * std::sin (t)); } }
        if (name == "bounce") { p.startNewSubPath (2, 12); p.lineTo (6, 4); p.lineTo (10, 10); p.lineTo (14, 4); }
        if (name == "auto")   { p.startNewSubPath (2, 12); p.lineTo (6, 8); p.lineTo (10, 10); p.lineTo (14, 3); p.addEllipse (4.6f, 6.6f, 2.8f, 2.8f); p.addEllipse (8.6f, 8.6f, 2.8f, 2.8f); }
        if (name == "tmpl")   { p.addRectangle (2, 3, 12, 10); line (2, 7, 14, 7); }
        if (name == "head")   { for (int i = 0; i < 3; ++i) line (2, 4 + i * 4.0f, 14, 4 + i * 4.0f); p.addEllipse (5, 2.5f, 3, 3); p.addEllipse (9, 6.5f, 3, 3); }
        if (name == "icons")  { p.addRoundedRectangle (2, 2, 5, 5, 1); p.addRoundedRectangle (9, 2, 5, 5, 1); p.addRoundedRectangle (2, 9, 5, 5, 1); p.addRoundedRectangle (9, 9, 5, 5, 1); }
        if (name == "trash")  { line (3, 5, 13, 5); p.startNewSubPath (4, 5); p.lineTo (5, 14); p.lineTo (11, 14); p.lineTo (12, 5); p.startNewSubPath (6, 5); p.lineTo (7, 2.5f); p.lineTo (9, 2.5f); p.lineTo (10, 5); }
        auto out = std::make_unique<DrawableComposite>();
        auto box = std::make_unique<DrawablePath>(); Path bp; bp.addRectangle (0, 0, 16, 16); box->setPath (bp); box->setFill (Colours::transparentBlack);
        auto ink = std::make_unique<DrawablePath>(); Path ip; PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (ip, p); ink->setPath (ip); ink->setFill (c);
        out->addAndMakeVisible (box.release()); out->addAndMakeVisible (ink.release());
        out->resetBoundingBoxToContentArea();
        return out;
    }

    String describeTrack() const
    {
        String kind = track->isFolderTrack() ? "Folder" : TrackHelpers::isInstrumentTrack (*track) ? "Instrument track" : "Audio track";
        int clips = 0, plugins = 0;
        if (auto ct = dynamic_cast<te::ClipTrack*> (track.get())) clips = ct->getClips().size();
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            for (auto pl : at->pluginList.getPlugins())
            {
                if (dynamic_cast<te::VolumeAndPanPlugin*> (pl) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr) continue;
                if (dynamic_cast<te::AuxReturnPlugin*> (pl) != nullptr) { kind = "Bus"; continue; }
                // counted as the inspector counts them: effects only (the instrument and the sends are not "plugins")
                if (pl->isSynth() || dynamic_cast<te::AuxSendPlugin*> (pl) != nullptr || ! TrackHelpers::isFxPlugin (*pl)) continue;
                ++plugins;
            }
        if (auto f = dynamic_cast<te::FolderTrack*> (track.get())) return kind + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (f->getAllSubTracks (false).size()) + " tracks";
        const String dot (CharPointer_UTF8 (" \xc2\xb7 "));
        return kind + dot + String (clips) + (clips == 1 ? " clip" : " clips") + dot + String (plugins) + (plugins == 1 ? " plug-in" : " plug-ins");
    }

    // the card at the top: the icon on a tile of the track's colour, the name, what it holds
    struct MenuCard : public PopupMenu::CustomComponent
    {
        MenuCard (TrackHeader& h) : PopupMenu::CustomComponent (false), owner (h) {}
        void getIdealSize (int& w, int& h) override { w = 300; h = 64; }
        void paint (Graphics& g) override
        {
            if (owner.track == nullptr) return;
            auto col = TrackHelpers::colourOf (*owner.track);
            auto tile = Rectangle<float> (12.0f, 10.0f, 40.0f, 40.0f);
            g.setColour (col.withAlpha (0.2f)); g.fillRoundedRectangle (tile, 10.0f);
            TrackIcons::draw (g, TrackIcons::keyFor (*owner.track), tile.reduced (9.0f), col);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (15.0f), Font::bold));
            g.drawText (owner.track->getName(), 64, 12, getWidth() - 74, 20, Justification::centredLeft, true);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (owner.describeTrack(), 64, 32, getWidth() - 74, 16, Justification::centredLeft, true);
            g.setColour (Colours::white.withAlpha (0.07f)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
        TrackHeader& owner;
    };

    // a row of choices drawn in place (colours or icons); a click applies and the menu stays open
    struct MenuSwatches : public PopupMenu::CustomComponent
    {
        MenuSwatches (TrackHeader& h, bool icons) : PopupMenu::CustomComponent (false), owner (h), isIcons (icons)
        {
            if (isIcons)
            {
                keys.add (TrackIcons::keyFor (*owner.track));
                for (auto k : { "vocal", "drums", "kick", "keys", "synth", "bass808", "guitar", "fx", "pad", "folder", "bus", "audio", "strings", "brass" })
                    if (! keys.contains (k) && keys.size() < 16) keys.add (k);
            }
            else
            {
                // the track's own colour in the palette: its hue and its strength are the ones shown
                for (int r = 0; r < TrackPalette::wideRows; ++r) for (int h2 = 0; h2 < TrackPalette::wideHues; ++h2)
                    if (owner.track->getColour() == TrackPalette::wide (h2, r)) { hue = h2; shade = r; }
                fill();
            }
        }
        // (user 2026-12-24 20:39: "the same track colours, and more of them") the whole palette in the menu - it had 16 of them: 24 hues,
        // 6 greys, "+" for any other; under them the 4 strengths of the hue
        static constexpr int numGreys = 6;
        void fill()
        {
            cols.clear();
            for (int i = 0; i < TrackPalette::wideHues; ++i) cols.add (TrackPalette::wide (i, shade));
            for (auto c : { 0xff5e6f8cu, 0xff7b8796u, 0xff4e545eu, 0xffa6a6a6u, 0xff737373u, 0xff3f3f3fu }) cols.add (Colour (c));
        }
        int count() const { return isIcons ? keys.size() : cols.size() + 1; }
        int perRow() const { return isIcons ? 8 : 12; }
        static constexpr float dot = 23.0f;
        void getIdealSize (int& w, int& h) override { w = 300; h = isIcons ? 22 + ((count() + perRow() - 1) / perRow()) * 34 + 4 : 22 + 3 * (int) dot + 30; }
        // the strength bar (0 the brightest)
        Rectangle<float> shadeCell (int i) const { return { 13.0f + (float) i * 68.5f, 22.0f + 3.0f * dot + 6.0f, 68.5f, 16.0f }; }
        Rectangle<float> cell (int i) const
        {
            if (! isIcons) return { 12.0f + (float) (i % 12) * dot, 22.0f + (float) (i / 12) * dot, dot, dot };
            return { 12.0f + (i % perRow()) * 34.5f, 22.0f + (i / perRow()) * 34.0f, 30.0f, 30.0f };
        }
        void paint (Graphics& g) override
        {
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (isIcons ? "ICON" : "COLOUR", 14, 4, 100, 16, Justification::centredLeft);
            const auto mouse = getMouseXYRelative().toFloat();
            for (int i = 0; i < count(); ++i)
            {
                auto c = cell (i);
                const bool hot = c.contains (mouse) && isMouseOver();
                if (isIcons)
                {
                    const bool cur = keys[i] == TrackIcons::keyFor (*owner.track);
                    auto tc = TrackHelpers::colourOf (*owner.track);
                    g.setColour (cur ? tc.withAlpha (0.28f) : Colours::white.withAlpha (hot ? 0.12f : 0.06f)); g.fillRoundedRectangle (c, 7.0f);
                    TrackIcons::draw (g, keys[i], c.reduced (7.0f), cur ? tc.brighter (0.4f) : P().text2);
                }
                else if (i == cols.size())
                {
                    g.setColour (Colours::white.withAlpha (hot ? 0.16f : 0.08f)); g.fillEllipse (c.reduced (3.0f));
                    g.setColour (P().text2); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
                    g.drawText ("+", c, Justification::centred);
                }
                else
                {
                    const bool cur = owner.track->getColour() == cols[i];
                    g.setColour (cols[i]); g.fillEllipse (c.reduced (hot || cur ? 2.0f : 3.0f));
                    if (cur) { g.setColour (Colours::white); g.drawEllipse (c.reduced (2.0f), 2.0f); }
                }
            }
            if (! isIcons)
                for (int r = 0; r < TrackPalette::wideRows; ++r)
                {
                    auto c = shadeCell (r);
                    Path p; p.addRoundedRectangle (c.getX(), c.getY(), c.getWidth(), c.getHeight(), 4.0f, 4.0f, r == 0, r == 3, r == 0, r == 3);
                    g.setColour (TrackPalette::wide (hue, r)); g.fillPath (p);
                    if (r == shade) { g.setColour (Colours::white); g.drawRoundedRectangle (c.reduced (1.0f), 4.0f, 2.0f); }
                }
        }
        void mouseMove (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
        void apply (Colour col)
        {
            // the selection too, when this track is part of it
            Array<te::Track*> targets;
            if (owner.project.getSelection().isSelected (owner.track.get()))
                for (auto st : owner.project.getSelection().getItemsOfType<te::Track>()) targets.add (st);
            if (targets.isEmpty()) targets.add (owner.track.get());
            for (auto* t : targets) applyColourTo (*t, col);
            if (auto* p = owner.getParentComponent()) p->repaint();
        }
        int hue = 8, shade = 1;
        void mouseUp (const MouseEvent& e) override
        {
            if (! isIcons)
                for (int r = 0; r < TrackPalette::wideRows; ++r)
                    if (shadeCell (r).contains (e.position))
                    {
                        shade = r; fill(); apply (TrackPalette::wide (hue, shade));
                        if (auto* p = getParentComponent()) p->repaint();
                        return;
                    }
            for (int i = 0; i < count(); ++i)
                if (cell (i).contains (e.position))
                {
                    if (isIcons) owner.setIcon (keys[i]);
                    else if (i == cols.size()) { auto* o = &owner; triggerMenuItem(); MessageManager::callAsync ([sp = Component::SafePointer<TrackHeader> (o)] { if (sp != nullptr) sp->showPalette(); }); return; }
                    else
                    {
                        if (i < TrackPalette::wideHues) hue = i;
                        apply (cols[i]);
                    }
                    if (auto* p = getParentComponent()) p->repaint();     // the card above shows it at once
                    return;
                }
        }
        TrackHeader& owner;
        bool isIcons;
        Array<Colour> cols;
        StringArray keys;
    };

    void showMenu (std::function<void()> renameThere = {}, Component* from = nullptr)      // (2026-12-26, mixer-27: also from a mixer strip's name)
    {
        PopupMenu m;
        auto ink = P().text2;
        auto item = [&] (const String& text, const String& icon, const String& key, std::function<void()> f, bool danger = false)
        {
            PopupMenu::Item it (text);
            it.image = glyph (icon, danger ? Colour (0xffff6b70) : ink);
            it.action = std::move (f);
            if (key.isNotEmpty() && shortcutOf) it.shortcutKeyDescription = shortcutOf (key);
            if (danger) it.colour = Colour (0xffff6b70);
            m.addItem (std::move (it));
        };
        auto sub = [&] (const String& text, const String& icon, PopupMenu s)
        {
            PopupMenu::Item it (text);
            it.image = glyph (icon, ink);
            it.subMenu = std::make_unique<PopupMenu> (std::move (s));
            m.addItem (std::move (it));
        };
        auto act = [this] (const String& a) { return [this, a] { if (trackAction && track != nullptr) trackAction (a, *track); }; };

        m.addCustomItem (-1, std::make_unique<MenuCard> (*this), nullptr, "Track");
        m.addCustomItem (-1, std::make_unique<MenuSwatches> (*this, false), nullptr, "Colour");
        m.addCustomItem (-1, std::make_unique<MenuSwatches> (*this, true), nullptr, "Icon");
        m.addSeparator();

        item ("Rename", "pen", {}, renameThere ? renameThere : [this] { rename(); });
        const int several = FinderSel::withoutInner (FinderSel::chosenTracks (project, track.get())).size();       // (commands-8: the whole selection)
        item (several > 1 ? "Duplicate " + String (several) + " tracks" : String ("Duplicate track"), "dup", "duplicate", [this]
        {
            FinderSel::duplicateTracks (project, FinderSel::chosenTracks (project, track.get()));
        });
        if (FinderSel::canDouble (track.get()))
            item ("Next Double", "dup", "nextDouble", [this] { const auto s = FinderSel::nextDouble (project, track.get()); if (TrackHelpers::armStatus) TrackHelpers::armStatus (s); });       // (ideas-A 3)
        item (String (CharPointer_UTF8 ("New track below\xe2\x80\xa6")), "plus", "newBelow", act ("newBelow"));
        {
            // (user 2026-11-13) the whole plug-in chain and the routing, copied onto other tracks (the selection)
            PopupMenu c;
            c.addItem ("Copy Plug-ins", act ("copyFx"));
            c.addItem ("Paste Plug-ins (replace)", ChainClipboard::hasPlugins(), false, act ("pasteFxReplace"));
            c.addItem ("Paste Plug-ins (add after)", ChainClipboard::hasPlugins(), false, act ("pasteFxAdd"));
            c.addSeparator();
            c.addItem ("Copy Routing (output and sends)", dynamic_cast<te::AudioTrack*> (track.get()) != nullptr, false, act ("copyRouting"));
            c.addItem ("Paste Routing", ChainClipboard::hasRouting() && dynamic_cast<te::AudioTrack*> (track.get()) != nullptr, false, act ("pasteRouting"));
            c.addSeparator();
            c.addItem ("Duck Under the Kick", act ("duck"));          // (2026-12-26, ideas-B 6)
            sub ("Plug-ins and routing", "dup", c);
        }
        {
            // Move to folder: every folder (not itself or one inside it), or out of the one it is in
            PopupMenu f;
            auto& edit = project.getEdit();
            te::Track::Ptr t = track;
            for (auto ft : te::getAllTracks (edit))
                if (auto folder = dynamic_cast<te::FolderTrack*> (ft); folder != nullptr && folder != track.get())
                {
                    bool inside = false;
                    for (auto p = folder->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) inside = inside || p == track.get();
                    if (inside) continue;
                    te::Track::Ptr fp (folder);
                    f.addItem (folder->getName(), true, track->getParentFolderTrack() == folder, [this, t, fp]
                    {
                        auto& e = project.getEdit();
                        e.getUndoManager().beginNewTransaction ("Move to folder");
                        for (auto& m : FinderSel::tracksFor (project, *t, true))       // (2026-12-26, arrange-9: the whole selection)
                        {
                            if (m == fp || fp->isAChildOf (*m)) continue;
                            auto subs = dynamic_cast<te::FolderTrack*> (fp.get())->getAllSubTracks (false);
                            te::Track* last = nullptr; for (auto s2 : subs) if (s2 != m.get()) last = s2;
                            e.moveTrack (m, te::TrackInsertPoint (fp.get(), last));
                        }
                    });
                }
            if (auto parent = track->getParentFolderTrack())
            {
                f.addSeparator();
                te::Track::Ptr pp (parent);
                f.addItem ("Out of \"" + parent->getName() + "\"", [this, t, pp]
                {
                    auto& e = project.getEdit();
                    e.getUndoManager().beginNewTransaction ("Move out of folder");
                    te::Track::Ptr after (pp);
                    for (auto& m : FinderSel::tracksFor (project, *t, true))       // (arrange-9: the selected ones that are in this folder, in their order)
                        if (m->getParentFolderTrack() == pp.get()) { e.moveTrack (m, te::TrackInsertPoint (*after, false)); after = m; }
                });
            }
            if (f.getNumItems() == 0) f.addItem ("No folders yet", false, false, [] {});
            sub ("Move to folder", "folder", f);
        }
        {
            PopupMenu groups;
            auto curGroup = Groups::groupOf (*track);
            auto setG = [this] (int g)
            {
                bool inSel = project.getSelection().isSelected (track.get());
                project.getEdit().getUndoManager().beginNewTransaction ("Group");
                if (inSel) for (auto t : project.getSelection().getItemsOfType<te::Track>()) Groups::setGroup (*t, g);
                else Groups::setGroup (*track, g);
                if (auto* p = getParentComponent()) p->repaint();
                repaint();
            };
            groups.addItem ("No Group", true, curGroup == 0, [setG] { setG (0); });
            for (int gi = 1; gi <= 8; ++gi)
            {
                PopupMenu::Item it ("Group " + Groups::letter (gi) + "  (volume, mute, solo linked)");
                it.colour = Groups::colour (gi); it.isTicked = curGroup == gi; it.action = [setG, gi] { setG (gi); };
                groups.addItem (std::move (it));
            }
            sub ("Group", "group", groups);
        }
        {
            // every icon, by kind (the row above has the usual ones)
            PopupMenu icons;
            auto curIcon = TrackIcons::keyFor (*track);
            for (auto& cat : TrackIcons::categories())
            {
                PopupMenu s;
                for (auto& it : TrackIcons::all())
                    if (cat == it.category)
                    {
                        auto key = String (it.key);
                        s.addItem (PopupMenu::Item (it.label).setTicked (curIcon == key).setImage (TrackIcons::asDrawable (key, P().text))
                                       .setAction ([this, key] { setIcon (key); }));
                    }
                icons.addSubMenu (cat, s);
            }
            PopupMenu custom;
            auto files = TrackIcons::customIcons();
            for (int i = 0; i < files.size(); ++i)
            {
                auto key = "custom:" + files[i].getFullPathName();
                custom.addItem (files[i].getFileNameWithoutExtension(), true, curIcon == key, [this, key] { setIcon (key); });
            }
            if (files.size() > 0) custom.addSeparator();
            custom.addItem (String (juce::CharPointer_UTF8 ("Add a Picture\xe2\x80\xa6")), [this]
            {
                auto fc = std::make_shared<FileChooser> ("Icon picture", File::getSpecialLocation (File::userPicturesDirectory), "*.png;*.jpg;*.jpeg");
                te::Track::Ptr t = track;
                fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp = Component::SafePointer<TrackHeader> (this), t, fc] (const FileChooser& c)
                {
                    auto f = c.getResult();
                    if (! f.existsAsFile()) return;
                    auto dest = TrackIcons::customFolder().getNonexistentChildFile (f.getFileNameWithoutExtension(), f.getFileExtension(), false);
                    if (f.copyFileTo (dest)) { t->state.setProperty (IDs::trackIcon, "custom:" + dest.getFullPathName(), nullptr); if (sp != nullptr) sp->repaint(); }
                });
            });
            icons.addSubMenu ("Custom Icons", custom);
            icons.addSeparator();
            icons.addItem ("Automatic (from name)", [this] { setIcon ({}); });
            sub ("All icons", "icons", icons);
        }
        m.addSeparator();
        if (! track->isFolderTrack()) item ("Freeze / Unfreeze", "snow", "freeze", act ("freeze"));
        item ("Bounce in place", "bounce", "bounce", act ("bounce"));          // (2026-12-26, ideas-C 39: a folder too, its sum on one track)
        if (ArrangeView::canAutomate (*track)) item ("Show automation", "auto", "automation", act ("automation"));       // (2026-12-26, arrange-25)
        item (String (CharPointer_UTF8 ("Save as track template\xe2\x80\xa6")), "tmpl", "template", act ("template"));
        item (String (CharPointer_UTF8 ("Header configuration\xe2\x80\xa6")), "head", {}, [this] { HeaderConfig::showPanel (*this); });
        m.addSeparator();
        item (several > 1 ? "Delete " + String (several) + " tracks" : String ("Delete track"), "trash", "delete", act ("delete"), true);      // (2026-12-26, session-6: by the main window, never during a recording)
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (from != nullptr ? from : this).withMousePosition().withMinimumWidth (300).withStandardItemHeight (27));
    }

public:
    void showMenuFrom (Component& from, std::function<void()> renameThere) { showMenu (std::move (renameThere), &from); }
    void debugMenu() { showMenu(); }     // (UI tests)
    // (2026-12-26, arrange-9) the icon of every selected track when this one is among them; empty = automatic
    void setIcon (const String& key)
    {
        for (auto& t : FinderSel::tracksFor (project, *track))
            if (key.isEmpty()) t->state.removeProperty (IDs::trackIcon, nullptr); else t->state.setProperty (IDs::trackIcon, key, nullptr);
        if (auto* p = getParentComponent()) p->repaint(); else repaint();
    }
    // the palette next to this header; the colour goes to every selected track if this one is selected
    void showPalette()
    {
        auto* pal = new ColourPalette();
        te::Track::Ptr t = track;
        pal->onPick = [this, t] (std::optional<Colour> c)
        {
            Array<te::Track*> targets;
            if (project.getSelection().isSelected (t.get()))
                for (auto st : project.getSelection().getItemsOfType<te::Track>()) targets.add (st);
            if (targets.isEmpty()) targets.add (t.get());
            for (auto* tt : targets)
                applyColourTo (*tt, c.has_value() ? *c : Colour());
        };
        CallOutBox::launchAsynchronously (std::unique_ptr<Component> (pal), getScreenBounds().removeFromLeft (40), nullptr);
    }

    static void applyColourTo (te::Track& tr, Colour col)
    {
        tr.setColour (col);
        auto paint = [&] (te::Track& x)
        {
            if (auto ct = dynamic_cast<te::ClipTrack*> (&x))
                for (auto c : ct->getClips()) c->setColour (col);
        };
        paint (tr);
        if (auto f = dynamic_cast<te::FolderTrack*> (&tr))
            for (auto sub : f->getAllSubTracks (true)) paint (*sub);
    }
private:

    void update()
    {
        const bool nameChanged = nameLabel.getText() != track->getName();
        nameLabel.setText (track->getName(), dontSendNotification);
        if (nameChanged && getWidth() > 0) resized();                 // (a new name may need one line more or less)
        nameLabel.setColour (Label::textColourId, P().text);
        muteB.setToggleState (track->isMuted (false), dontSendNotification);
        soloB.setToggleState (track->isSolo (false), dontSendNotification);
        muteB.onColour = P().mute; soloB.onColour = P().solo; recB.onColour = P().rec;
        soloB.blinkWhenOn = true;
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
        {
            bool armed = false;
            for (auto in : project.getEdit().getAllInputDevices())
                if (te::isOnTargetTrack (*in, *at, 0)) armed = armed || in->isRecordingEnabled (at->itemID);
            recB.setToggleState (armed, dontSendNotification);
            bool mon = false;
            for (auto in : project.getEdit().getAllInputDevices())
                if (te::isOnTargetTrack (*in, *at, 0)) mon = mon || in->getInputDevice().getMonitorMode() == te::InputDevice::MonitorMode::on;
            inputB.setToggleState (mon, dontSendNotification);
            freezeB.setToggleState (at->isFrozen (te::Track::anyFreeze), dontSendNotification);
            if (auto vp = at->getVolumePlugin()) phaseB.setToggleState (vp->polarity.get(), dontSendNotification);
        }
        onB.setToggleState (! (bool) track->state.getProperty ("maxTrackOff", false), dontSendNotification);
        repaint();
    }

private:
    Project& project;
    ArrangeView& view;
    te::Track::Ptr track;
    Label nameLabel;
    UI::FlatButton muteB { "M" }, soloB { "S" }, recB { "R" }, autoB { "A" }, onB { String (juce::CharPointer_UTF8 ("\xe2\x8f\xbb")) },
                   freezeB { String (juce::CharPointer_UTF8 ("\xe2\x9d\x84")) }, inputB { "I" }, phaseB { String (juce::CharPointer_UTF8 ("\xc3\x98")) };
    int64 configHash = 0;
    Rectangle<float> iconArea;
    struct ParamBox : public ComboBox { std::function<void()> before; void showPopup() override { if (before) before(); ComboBox::showPopup(); } };
    ParamBox paramBox;       // (2026-12-24) its list is made when it opens: a removed plug-in's parameter stayed in it as a dead pointer
    UI::FlatButton modeB { "Read" };
    // the automation mode button: Read green, Touch / Latch orange, Write red (2026-12-26, design-20: violet belongs to the transport)
    void updateModeButton()
    {
        auto at = track.get();
        if (at == nullptr) return;
        auto m = at->automationMode.get();
        modeB.setButtonText (m == te::AutomationMode::read ? "Read" : m == te::AutomationMode::touch ? "Touch" : m == te::AutomationMode::latch ? "Latch" : "Write");
        modeB.onColour = m == te::AutomationMode::read ? UI::vivid (Colour (0xff00c853)) : m == te::AutomationMode::write ? UI::vivid (Colour (0xffff3d2e)) : P().solo;   // (review DS3)
        modeB.setToggleState (true, dontSendNotification);
    }
    StringArray boxKeys;
    TrackHelpers::HeldParam heldParam;
    FaderGang gang;
    MouseActions::TableSlider<Slider> volume, pan;       // (2026-12-26, control-14: handled as the mixer's fader and knob, also with the user's mouse actions)

    // live lights
    te::LevelMeasurer* measurer = nullptr;
    std::unique_ptr<te::LevelMeasurer::Client> meterClient = std::make_unique<te::LevelMeasurer::Client>();
    float glow = 0.0f, pulse = 0.0f;
public:
    static inline float debugGlow = 0.0f;       // test hook: pretend every track has signal
private:

    void attachMeter()
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (auto lm = at->getLevelMeterPlugin())
            {
                measurer = &lm->measurer;
                measurer->addClient (*meterClient);
            }
    }

    void timerCallback() override
    {
        PerfLog::Activity act ("track header timer");
        // the Track Header Configuration changed (Settings or the panel): lay out again
        if (const auto h = HeaderConfig::hash(); h != configHash) { configHash = h; resized(); repaint(); }
        if (! UI::inView (*this)) return;      // (291) behind the mixer / scrolled away: nothing to follow until it is seen again
        if (! P().animate) { if (glow > 0) { glow = 0; repaint(); } return; }
        float target = 0.0f;
        if (measurer != nullptr)
        {
            auto db = jmax (meterClient->getAndClearAudioLevel (0).dB, meterClient->getAndClearAudioLevel (1).dB);
            target = jlimit (0.0f, 1.0f, (db + 48.0f) / 42.0f);          // -48 dB .. -6 dB -> 0 .. 1
        }
        if (debugGlow > 0.0f) target = debugGlow;
        if (debugGlow < 0.0f) target = -debugGlow * (0.6f + 0.4f * std::sin ((float) Time::getMillisecondCounterHiRes() * 0.004f));   // (uiperf: a moving level)
        // quick to light up, slow to fade (like a lamp)
        auto next = target > glow ? glow + (target - glow) * 0.6f : glow * 0.90f;
        if (next < 0.01f) next = 0.0f;
        bool changed = std::abs (next - glow) > 0.01f;
        glow = next;
        if (changed) { volume.getProperties().set ("level", glow); volume.repaint(); changed = false; }
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (auto vp = at->getVolumePlugin())
            {
                if (! pan.isMouseButtonDown() && std::abs (pan.getValue() - vp->getPan()) > 1.0e-4) pan.setValue (vp->getPan(), dontSendNotification);
                if (! volume.isMouseButtonDown() && std::abs (volume.getValue() - vp->getSliderPos()) > 1.0e-4) volume.setValue (vp->getSliderPos(), dontSendNotification);
            }
        if (auto ft = dynamic_cast<te::FolderTrack*> (track.get()))
            if (const auto pos = TrackHelpers::folderSliderPos (*ft); ! volume.isMouseButtonDown() && std::abs (volume.getValue() - pos) > 1.0e-4)
                volume.setValue (pos, dontSendNotification);
        if (recB.getToggleState())
        {
            pulse = 0.5f + 0.5f * std::sin ((float) Time::getMillisecondCounterHiRes() * 0.0042f);
            changed = true;
        }
        if (changed) repaint();
    }

    void refreshParamBox()
    {
        auto boxParams = Automation::paramsFor (*track);
        boxKeys.clear();
        paramBox.clear (dontSendNotification);
        String lastPlugin;
        int id = 1;
        for (auto p : boxParams)
        {
            boxKeys.add (Automation::keyFor (*p));
            auto pl = p->getPlugin();
            const bool vca = dynamic_cast<te::VCAPlugin*> (pl) != nullptr;      // (app4-14) a plain folder's fader: "Volume", as its line says
            auto group = vca || dynamic_cast<te::VolumeAndPanPlugin*> (pl) != nullptr ? String ("Track") : (pl ? pl->getName() : String());
            if (group != lastPlugin) { paramBox.addSectionHeading (group); lastPlugin = group; }
            paramBox.addItem ((p->hasAutomationPoints() ? String (juce::CharPointer_UTF8 ("\xe2\x97\x86 ")) : String()) + (vca ? Automation::displayName (*p) : p->getParameterName()), id++);
        }
        if (auto cur = Automation::current (*track))
            paramBox.setSelectedItemIndex (boxParams.indexOf (cur), dontSendNotification);
    }
    int dragStartH = 0;

    void toggleArm()
    {
        auto at = dynamic_cast<te::AudioTrack*> (track.get());
        if (at == nullptr) return;
        auto& edit = project.getEdit();
        bool armed = recB.getToggleState();
        if (! armed)
        {
            // (2026-12-26, arrange-4 / midi-1) an instrument is selected, so the keyboard plays it, and records MIDI - never the first audio input
            if (TrackHelpers::isInstrumentTrack (*at) && project.selectedTrack.get() != track.get()) FinderSel::clickTrack (project, view, *track, {});
            if (! TrackHelpers::giveInputForArm (*at)) { update(); return; }
        }
        for (auto in : edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, *at, 0))
                in->setRecordingEnabled (at->itemID, ! armed);
        update();
    }

    void handleAsyncUpdate() override { update(); }
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (ValueTree&, const Identifier&) override { triggerAsyncUpdate(); }
};

//==============================================================================
//==============================================================================
// Reaper draws waveforms from ready peak images; here every clip keeps its last drawing as an image, so
// the moving playhead (and anything else drawn over the clips) only copies it instead of drawing the
// waveform again. The image is redrawn when the clip repaints itself or anything it shows changes.
struct ClipImageCache : public CachedComponentImage
{
    ClipImageCache (Component& c, std::function<uint64()> keyFn) : owner (c), visualKey (std::move (keyFn)) {}

    void paint (Graphics& g) override
    {
        auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        auto bounds = owner.getLocalBounds();
        // Zoomed far in, a clip can be hundreds of thousands of pixels wide: an image of all of it froze the whole
        // app (every animation waited for it). Then only the part on screen (plus a margin) is kept as the image.
        auto region = bounds;
        if (bounds.getWidth() * scale > 4096.0f)
        {
            auto v = bounds;                                     // the part not cut off by any parent
            for (auto* c = &owner; c->getParentComponent() != nullptr; c = c->getParentComponent())
                v = v.getIntersection (owner.getLocalArea (c->getParentComponent(), c->getParentComponent()->getLocalBounds()));
            if (v.isEmpty()) return;
            region = v.expanded (256, 0).getIntersection (bounds);
            if (! cachedRegion.contains (v)) valid = false;      // scrolled past the kept part: draw again
            else region = cachedRegion;
        }
        auto ib = (region.withZeroOrigin().toFloat() * scale).getSmallestIntegerContainer();
        auto key = visualKey ? visualKey() : 0;
        if (image.isNull() || image.getBounds() != ib || key != lastKey || region != cachedRegion) { valid = false; lastKey = key; }
        if (image.isNull() || image.getBounds() != ib)
            image = Image (Image::ARGB, jmax (1, ib.getWidth()), jmax (1, ib.getHeight()), true,
                           *g.getInternalContext().getPreferredImageTypeForTemporaryImages());
        if (! valid)
        {
            image.clear (image.getBounds());
            Graphics ig (image);
            ig.addTransform (AffineTransform::scale (scale));
            ig.setOrigin (-region.getPosition());
            ig.reduceClipRegion (region);
            owner.paintEntireComponent (ig, true);
            valid = true;
            cachedRegion = region;
        }
        g.setColour (Colours::black.withAlpha (owner.getAlpha()));
        g.drawImageTransformed (image, AffineTransform::scale ((float) region.getWidth() / (float) jmax (1, ib.getWidth()),
                                                               (float) region.getHeight() / (float) jmax (1, ib.getHeight()))
                                           .translated ((float) region.getX(), (float) region.getY()), false);
    }
    bool invalidateAll() override { valid = false; return true; }
    bool invalidate (const Rectangle<int>&) override { valid = false; return true; }
    void releaseResources() override { image = Image(); valid = false; }

    Component& owner;
    std::function<uint64()> visualKey;
    Image image;
    bool valid = false;
    uint64 lastKey = 0;
    Rectangle<int> cachedRegion;
};

// The waveform, smooth and sharp (as in the big DAWs): the peaks of every real screen pixel (two per point on a
// Retina screen) joined into one filled outline, drawn with anti-aliasing in screen pixels - no stairs, no blur.
// The peaks come from the thumbnail while it has enough detail (256 samples a point); zoomed in further, the part
// on screen is read from the audio file itself (only that part: a few thousand samples), so it stays exact.
// The waveform's shape: per screen pixel a min and a max, joined into one filled outline (anti-aliased, in physical
// pixels - the caller has already scaled `area` and the context); silence is a hairline. Used by the clips and the
// render window, so every waveform in Max Studio looks the same.
// (2026-12-22, from the Mac's perf.log: ClipView::paint took 50 s in all, 30 ms a clip and up to 373 ms, nearly all of
// it in the system's anti-aliased path fill - so a selection, and above all a zoom, waited for it.) The same shape is
// worked out here column by column into a one-byte mask, and the mask is filled with the current colour.
inline void fillWaveOutline (Graphics& g, Rectangle<float> area, std::vector<float>& lo, std::vector<float>& hi, int x0, int x1, float zoom, bool crisp = false)
{
    const int cols = jmin ((int) lo.size(), x1 - x0);
    if (cols <= 0 || area.getHeight() < 1.0f) return;
    const int y0 = (int) std::floor (area.getY()) - 1, rows = (int) std::ceil (area.getBottom()) + 1 - y0;
    if (rows <= 0 || rows > 16384) return;
    const float mid = area.getCentreY() - (float) y0, half = area.getHeight() * 0.5f, maxY = (float) rows;
    auto yOf = [&] (float v) { return std::isfinite (v) ? jlimit (0.0f, maxY, mid - jlimit (-1.0f, 1.0f, v * zoom) * half) : mid; };
    for (int c = 0; c < cols; ++c)
    {
        float top = yOf (hi[(size_t) c]), bot = yOf (lo[(size_t) c]);
        if (crisp)
        {
            // (user 2026-12-24 20:14: "as sharp as the bar lines") whole pixels: no half-lit rows, no column mixed with the next one
            top = std::round (top); bot = std::round (bot);
            if (bot - top < 1.0f) { top = std::floor (mid); bot = top + 1.0f; }
        }
        else if (bot - top < 1.0f) { const float m = 0.5f * (top + bot); top = m - 0.5f; bot = m + 0.5f; }   // silence: a hairline
        hi[(size_t) c] = top; lo[(size_t) c] = bot;
    }
    Image mask (Image::SingleChannel, cols, rows, true, SoftwareImageType());
    {
        Image::BitmapData px (mask, Image::BitmapData::writeOnly);
        constexpr int sub = 4;                                          // slices of a column: the slopes stay smooth
        for (int c = 0; c < cols; ++c)
        {
            if (crisp)
            {
                for (int y = jlimit (0, rows, (int) hi[(size_t) c]), last = jlimit (0, rows, (int) lo[(size_t) c]); y < last; ++y) *px.getPixelPointer (c, y) = 255;
                continue;
            }
            // the outline runs from column centre to column centre, as the path did
            float ts[sub], bs[sub], tMin = maxY, tMax = 0.0f, bMin = maxY, bMax = 0.0f;
            for (int k = 0; k < sub; ++k)
            {
                const float f = ((float) k + 0.5f) / (float) sub - 0.5f;
                const int n = jlimit (0, cols - 1, f < 0 ? c - 1 : c + 1);
                const float w = std::abs (f);
                ts[k] = hi[(size_t) c] + (hi[(size_t) n] - hi[(size_t) c]) * w;
                bs[k] = lo[(size_t) c] + (lo[(size_t) n] - lo[(size_t) c]) * w;
                tMin = jmin (tMin, ts[k]); tMax = jmax (tMax, ts[k]); bMin = jmin (bMin, bs[k]); bMax = jmax (bMax, bs[k]);
            }
            const int first = jlimit (0, rows, (int) std::floor (tMin)), last = jlimit (0, rows, (int) std::ceil (bMax));
            const int solidA = (int) std::ceil (tMax), solidB = (int) std::floor (bMin);   // rows inside every slice
            for (int y = first; y < last; ++y)
            {
                if (y >= solidA && y < solidB) { *px.getPixelPointer (c, y) = 255; continue; }
                float a = 0.0f;
                for (int k = 0; k < sub; ++k) a += jmax (0.0f, jmin (bs[k], (float) y + 1.0f) - jmax (ts[k], (float) y));
                *px.getPixelPointer (c, y) = (uint8) jlimit (0, 255, roundToInt (a * (255.0f / (float) sub)));
            }
        }
    }
    g.drawImageAt (mask, x0, y0, true);
}

// gainAt (optional): the level at an x of the caller's coordinates (fades): the waveform shows what is heard
// The colours of an audio clip (the arrange and the audio editor draw a clip the same way):
// Settings > Appearance > Waveforms: 0 light on the track colour, 1 dark ink on a bright clip
namespace ClipLook
{
    inline bool darkWave() { return Settings::get().getIntValue ("clips.waveStyle", 0) == 1; }
    inline Colour body (Colour col, bool muted, bool selected)
    {
        const auto hue = col.getHue(), sat = col.getSaturation(), bright = col.getBrightness();
        if (darkWave())
            return muted ? Colour::greyLevel (selected ? 0.40f : 0.32f)
                         : Colour::fromHSV (hue, jmin (1.0f, sat * 1.02f), jlimit (0.42f, 0.97f, bright * (selected ? 1.0f : 0.88f)), 1.0f);
        return muted ? Colour::greyLevel (selected ? 0.36f : 0.30f)
                     : col;                  // (selected: the light name strip says it; the body stays, no edge)
    }
    // the waveform: a very light tint of the track colour (dark style: a near-black of the clip's own hue)
    inline Colour ink (Colour col, bool muted)
    {
        const auto hue = col.getHue(), sat = col.getSaturation();
        if (darkWave()) return muted ? Colours::black.withAlpha (0.45f) : Colour::fromHSV (hue, jmin (1.0f, sat * 0.9f + 0.1f), 0.16f, 0.82f);
        return muted ? Colour::greyLevel (0.72f) : Colour::fromHSV (hue, jmin (0.30f, sat * 0.33f), 1.0f, 1.0f);      // (measured 0.25 - 0.31, 1.0)
    }
}

template <typename Thumb>
inline void drawWaveSmooth (Graphics& g, Thumb& th, AudioFormatReader* file, Rectangle<float> area,
                            te::TimeRange range, int channel, float zoom, const Peaks::Data* peaks = nullptr,
                            const std::function<float (float)>& gainAt = {})
{
    if (area.getWidth() < 0.5f || area.getHeight() < 1.0f || range.getLength().inSeconds() <= 0) return;
    const float px = jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    Graphics::ScopedSaveState inPixels (g);
    if (px > 1.01f) { g.addTransform (AffineTransform::scale (1.0f / px)); area = area * px; }
    const int x0 = (int) std::floor (area.getX()), x1 = (int) std::ceil (area.getRight());
    const int cols = x1 - x0;
    if (cols <= 0) return;
    const double t0 = range.getStart().inSeconds(), len = range.getLength().inSeconds();
    const double secPerCol = len / (double) cols;

    std::vector<float> lo ((size_t) cols, 0.0f), hi ((size_t) cols, 0.0f);
    // (user 2026-12-28, TODO 374: "the old one was better") Settings > Appearance > Colours and grid > Waveforms > Waveform drawing:
    // 0 smooth (the anti-aliased outline, as before 0.1.172; the default again), 1 sharp (whole pixels, 0.1.172)
    bool done = false, crisp = Settings::get().getIntValue ("clips.waveDraw", 0) == 1;
    // zoomed in past the finest peak level (64 samples a peak): the samples themselves (only the part on screen)
    if (file != nullptr && file->sampleRate > 0 && secPerCol * file->sampleRate < (peaks != nullptr ? (double) Peaks::spp[0] : 512.0))
    {
        // zoomed in: the samples themselves
        const double sr = file->sampleRate;
        const int64 s0 = jmax ((int64) 0, (int64) std::floor (t0 * sr));
        const int64 s1 = jmin (file->lengthInSamples, (int64) std::ceil ((t0 + len) * sr) + 1);
        const int n = (int) jlimit ((int64) 0, (int64) 4000000, s1 - s0);
        if (n > 1)
        {
            AudioBuffer<float> buf ((int) jmax (1u, file->numChannels), n);
            file->read (&buf, 0, n, s0, true, true);
            const float* d = buf.getReadPointer (jlimit (0, buf.getNumChannels() - 1, channel));
            for (int c = 0; c < cols; ++c)
            {
                const double ta = t0 + secPerCol * c, tb = ta + secPerCol;
                // the line between the samples at this column's two edges (wider than a sample: no steps)
                auto at = [&] (double t)
                {
                    const double pos = t * sr - (double) s0;
                    const int i = jlimit (0, n - 1, (int) std::floor (pos));
                    const int j = jmin (n - 1, i + 1);
                    const float fr = (float) jlimit (0.0, 1.0, pos - (double) i);
                    return d[i] + fr * (d[j] - d[i]);
                };
                const float ea = at (ta), eb = at (tb);
                float mn = jmin (ea, eb), mx = jmax (ea, eb);
                // and every sample inside it
                const int a = jlimit (0, n, (int) std::ceil (ta * sr - (double) s0));
                const int b = jlimit (a, n, (int) std::ceil (tb * sr - (double) s0));
                for (int i = a; i < b; ++i) { mn = jmin (mn, d[i]); mx = jmax (mx, d[i]); }
                lo[(size_t) c] = mn; hi[(size_t) c] = mx;
            }
            done = true; crisp = false;               // (close up it is a line: smooth)
        }
    }
    if (! done && peaks != nullptr)
    {
        // the peak file: a few numbers a column at any zoom
        for (int c = 0; c < cols; ++c)
        {
            float mn = 0.0f, mx = 0.0f;
            const double a = t0 + secPerCol * c;
            peaks->getMinMax (a, a + secPerCol, channel, mn, mx);
            lo[(size_t) c] = mn; hi[(size_t) c] = mx;
        }
        done = true;
    }
    if (! done)
        for (int c = 0; c < cols; ++c)
        {
            float mn = 0.0f, mx = 0.0f;
            const double a = t0 + secPerCol * c;
            th.getApproximateMinMax (a, a + secPerCol, channel, mn, mx);
            lo[(size_t) c] = mn; hi[(size_t) c] = mx;
        }

    if (gainAt)
        for (int c = 0; c < cols; ++c)
        {
            const float gn = jmax (0.0f, gainAt (((float) (x0 + c) + 0.5f) / px));
            lo[(size_t) c] *= gn; hi[(size_t) c] *= gn;
        }
    fillWaveOutline (g, area, lo, hi, x0, x1, zoom, crisp);
}

class ClipView : public Component
{
public:
    ClipView (Project& p, ArrangeView& v, te::Clip::Ptr c) : project (p), view (v), clip (c)
    {
        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            te::AudioFile af (wac->getIsReversed() ? te::AudioFile (wac->edit.engine, wac->getOriginalFile()) : wac->getAudioFile());
            if (af.isValid())
                thumbnail = std::make_unique<te::SmartThumbnail> (wac->edit.engine, wac->getIsReversed() ? te::AudioFile (wac->edit.engine, wac->getOriginalFile()) : wac->getPlaybackFile(), *this, &wac->edit);
        }
    }

    te::Clip& getClip() { return *clip; }

    // how the clip meets its neighbours on the track (TrackLane::layoutClips)
    struct Edges { bool joinedLeft = false, joinedRight = false, pauseRight = false; bool operator== (const Edges&) const = default; };
    void setEdges (const Edges& e) { if (! (e == edges)) { edges = e; repaint(); } }
    Edges edges;

    // (2026-12-26, app5-8) a reversed clip is drawn from its recording, mirrored (the playback file is reversed already: it was turned round twice)
    static File waveFile (te::WaveAudioClip& w) { return w.getIsReversed() ? w.getOriginalFile() : w.getPlaybackFile().getFile(); }

    // the clip's file, for the exact waveform when zoomed far in (opened the first time it is needed)
    AudioFormatReader* peakReader (te::WaveAudioClip& w)
    {
        auto f = waveFile (w);
        if (f != peakFile)
        {
            peakFile = f;
            peakFileReader.reset (w.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
        }
        return peakFileReader.get();
    }
    File peakFile;
    std::unique_ptr<AudioFormatReader> peakFileReader;
    // the clip's peak file (made once in the background, then kept on disk)
    const Peaks::Data* peaksOf (te::WaveAudioClip& w)
    {
        auto f = waveFile (w);
        if (f != peaksFileNow || (peaksNow == nullptr && peaksGen != Peaks::Cache::get().generation.load()))
        {
            peaksFileNow = f; peaksGen = Peaks::Cache::get().generation.load();
            Peaks::Cache::get().setProjectFolder (project.hasFile() ? project.getFile().getParentDirectory() : File());
            peaksNow = Peaks::Cache::get().find (f, w.edit.engine.getAudioFileFormatManager().readFormatManager);
        }
        return peaksNow.get();
    }
    File peaksFileNow;
    std::shared_ptr<const Peaks::Data> peaksNow;
    uint32 peaksGen = 0;
    LitState lit;                               // (290) a selection change repaints only the clips that differ
    bool wantSel() const { return project.getSelection().isSelected (clip.get()); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto col = TrackHelpers::clipColour (*clip);
        bool selected = project.getSelection().isSelected (clip.get());
        lit.painted (selected);
        bool muted = clip->isMuted();
        // (user 2026-12-22 19:26: "the clips still glow") the body fills whole pixels and has no lighter rim: half pixels at its
        // edges and a pale line around it read as light. A 1 px gap on the right parts it from the next clip.
        auto r = getLocalBounds().toFloat();
        // (user 2026-12-24 20:14) ... only when there is a pause between them that is shorter than a pixel. Clips that touch are one
        // unbroken band with a thin darker line of their own colour where the next one starts (none when they are very narrow)
        if (edges.pauseRight && r.getWidth() > 2.0f) r.removeFromRight (1.0f);
        const float rad = jmin (4.0f, std::floor (r.getWidth() / 3.0f));
        const bool roundL = ! edges.joinedLeft, roundR = ! edges.joinedRight;
        const float px = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        auto snap = [px] (float v) { return std::round (v * px) / px; };
        // regions as in Logic: the body IS the track colour, the name written straight on it (white), the
        // waveform / notes a very light tint of the colour (so they read as lit); selected = a lighter body and a
        // light name bar with dark text; muted = grey
        auto hue = col.getHue(), sat = col.getSaturation();
        auto bright = col.getBrightness();
        // Settings > Appearance > Waveforms: 0 light on the track colour, 1 dark ink on a bright clip (name bar on top)
        const bool darkWave = Settings::get().getIntValue ("clips.waveStyle", 0) == 1;
        auto bodyCol = ClipLook::body (col, muted, selected);
        // not selected: the name straight on the body; selected: a light strip of the same hue
        auto headCol = muted ? bodyCol : (selected ? Colour::fromHSV (hue, jmin (0.28f, sat * 0.35f), 1.0f, 1.0f) : bodyCol);
        if (darkWave)
            headCol = muted ? Colour::greyLevel (0.42f) : col.withBrightness (jmin (1.0f, bright * 1.06f + 0.04f));
        g.setColour (bodyCol);
        if (roundL && roundR) g.fillRoundedRectangle (r, rad);
        else if (! roundL && ! roundR) g.fillRect (r);
        else { Path bp; bp.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), rad, rad, roundL, roundR, roundL, roundR); g.fillPath (bp); }
        const auto whole = r;

        auto titleH = jmin (15.0f, r.getHeight() * 0.3f);
        auto title = r.removeFromTop (titleH);
        {
            g.setColour (headCol);
            Path tp; tp.addRoundedRectangle (title.getX(), title.getY(), title.getWidth(), title.getHeight(), rad, rad, roundL, roundR, false, false);
            g.fillPath (tp);
        }
        Colour titleInk = headCol.getPerceivedBrightness() > 0.6f ? Colour (0xff181818) : Colours::white.withAlpha (0.92f);
        g.setColour (titleInk);
        g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        auto label = clip->getName();
        const bool fromPattern = clip->state.hasProperty (IDs::patternId);
        if (auto w = dynamic_cast<te::WaveAudioClip*> (clip.get()); w != nullptr && w->hasAnyTakes())
        {
            auto num = w->getNumTakes (true);
            if (num > 1) label << String (juce::CharPointer_UTF8 ("   \xe2\x97\x87 take ")) << (TrackHelpers::currentTake (*w) + 1) << "/" << num;
        }
        // clip gain / pitch badge (NumPad 8/5, Cmd+NumPad 8/5)
        badgeRect = {};
        {
            String badge;
            float gainDb = 0, pitch = 0;
            if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get())) { gainDb = ac->getGainDB(); pitch = ac->getPitchChange(); }
            else if (auto mc = dynamic_cast<te::MidiClip*> (clip.get())) { gainDb = mc->getVolumeDb(); pitch = (float) (int) clip->state.getProperty ("maxTranspose", 0); }
            if (gainDb <= -99.9f) badge << "-inf dB";
            else if (std::abs (gainDb) > 0.05f) badge << (gainDb > 0 ? "+" : "") << String (gainDb, 1) << " dB";
            if (std::abs (pitch) > 0.05f) badge << (badge.isEmpty() ? "" : "  ") << (pitch > 0 ? "+" : "") << String (pitch, std::abs (pitch - std::round (pitch)) > 0.01f ? 1 : 0) << " st";
            if (auto wc = dynamic_cast<te::WaveAudioClip*> (clip.get()); wc != nullptr && (wc->getAutoTempo() || wc->getWarpTime()))
                badge << (badge.isEmpty() ? "" : "  ") << "WARP";
            if (badge.isNotEmpty() && title.getWidth() > 90)
            {
                auto bw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (9.5f), Font::bold), badge) + 10.0f;
                auto br = title.removeFromRight (bw).reduced (1.0f, 1.5f).translated (-2.0f, 0.0f);
                badgeRect = br;
                g.setColour (Colours::black.withAlpha (0.55f));
                g.fillRoundedRectangle (br, 3.0f);
                g.setColour (gainDb > 0.05f ? Colour (0xffff8a3d) : Colours::white);
                g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText (badge, br, Justification::centred);
                g.setColour (titleInk);
                g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            }
        }
        if (fromPattern && title.getWidth() > 24.0f && title.getHeight() > 9.0f)
        {
            // a pattern of the rack: four small pads, on whole pixels (a font's sign was a grey smudge)
            const float x = snap (title.getX() + 5.0f), y = snap (title.getCentreY() - 3.5f);
            for (int k = 0; k < 4; ++k) g.fillRect (x + (float) (k % 2) * 4.0f, y + (float) (k / 2) * 4.0f, 3.0f, 3.0f);
            title.removeFromLeft (11.0f);
        }
        if (title.getWidth() >= 26.0f)          // (a narrower clip had only three dots for a name)
            g.drawText (label, title.reduced (5, 0).toNearestInt(), Justification::centredLeft, true);

        auto body = r.reduced (0, 2);          // (the full width: a sound stands where it is heard, on the grid)
        // the waveform / notes: a very light tint of the track colour (Logic Pro 13: body #4544d7 -> wave #c5c4fb)
        auto ink = ClipLook::ink (col, muted);

        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            // a new view (the other half of a split) whose own picture is still loading draws with a neighbour's
            // picture of the same file meanwhile
            te::SmartThumbnail* thumbnail = this->thumbnail.get();
            if ((thumbnail == nullptr || ! thumbnail->isFullyLoaded()) && getParentComponent() != nullptr)
                for (auto* sib : getParentComponent()->getChildren())
                    if (auto* o = dynamic_cast<ClipView*> (sib); o != nullptr && o != this && o->thumbnail != nullptr && o->thumbnail->isFullyLoaded())
                        if (auto ow = dynamic_cast<te::WaveAudioClip*> (o->clip.get()); ow != nullptr && ow->getPlaybackFile().getFile() == wac->getPlaybackFile().getFile())
                        { thumbnail = o->thumbnail.get(); break; }
            if (thumbnail != nullptr && thumbnail->isFullyLoaded())
            {
                // the waveform follows the clip gain (NumPad 8 / 5)
                // (and the view's waveform zoom, Shift+Option+Cmd up / down: bigger picture, same sound)
                auto waveZoom = jlimit (0.0f, 32.0f, Decibels::decibelsToGain (wac->getGainDB(), -100.0f) * view.waveScale);
                g.setColour (ink);
                auto pos = wac->getPosition();
                auto off = pos.getOffset().inSeconds();
                auto speed = Tools::fileRate (*wac);
                auto len = pos.getLength().inSeconds();
                te::TimeRange src (te::TimePosition::fromSeconds (off * speed), te::TimePosition::fromSeconds ((off + len) * speed));
                // reversed: the clip plays the file backwards from its end, so show that part, mirrored
                Graphics::ScopedSaveState sss (g);
                if (wac->getIsReversed())
                {
                    auto fileLen = thumbnail->getTotalLength();
                    src = te::TimeRange (te::TimePosition::fromSeconds (jmax (0.0, fileLen - (off + len) * speed)),
                                         te::TimePosition::fromSeconds (jmax (0.0, fileLen - off * speed)));
                    g.addTransform (AffineTransform::scale (-1.0f, 1.0f, body.getCentreX(), 0.0f));
                }
                auto drawRange = [&] (Rectangle<float> area, te::TimeRange range)
                {
                    if (area.getWidth() < 0.5f || range.getLength().inSeconds() <= 0) return;
                    // only the part on screen: zoomed far in, a clip is hundreds of thousands of pixels wide and
                    // the waveform would be worked out for every one of them (everything froze at full zoom)
                    {
                        auto vis = g.getClipBounds().toFloat().expanded (4.0f, 0.0f);
                        auto x0 = jmax (area.getX(), vis.getX()), x1 = jmin (area.getRight(), vis.getRight());
                        if (x1 <= x0) return;
                        auto t0 = range.getStart().inSeconds(), len = range.getLength().inSeconds();
                        auto ta = t0 + len * (x0 - area.getX()) / area.getWidth();
                        auto tb = t0 + len * (x1 - area.getX()) / area.getWidth();
                        area = area.withX (x0).withWidth (x1 - x0);
                        range = te::TimeRange (te::TimePosition::fromSeconds (ta), te::TimePosition::fromSeconds (tb));
                    }
                    // the fades shape the waveform (as they shape the sound)
                    std::function<float (float)> fadeGain;
                    {
                        const float fi = (float) (wac->getFadeIn().inSeconds() * view.pxPerSec), fo = (float) (wac->getFadeOut().inSeconds() * view.pxPerSec);
                        const float w = (float) getWidth();
                        const auto ti = wac->getFadeInType(), to = wac->getFadeOutType();
                        const bool flipped = wac->getIsReversed();       // (the context is mirrored for a reversed clip)
                        if (fi > 0.5f || fo > 0.5f)
                            fadeGain = [fi, fo, w, ti, to, flipped] (float xIn)
                            {
                                const float x = flipped ? w - xIn : xIn;
                                float gn = 1.0f;
                                if (fi > 0.5f && x < fi) gn *= te::AudioFadeCurve::alphaToGainForType (ti, jlimit (0.0f, 1.0f, x / fi));
                                if (fo > 0.5f && x > w - fo) gn *= te::AudioFadeCurve::alphaToGainForType (to, jlimit (0.0f, 1.0f, (w - x) / fo));
                                return gn;
                            };
                    }
                    // (2026-12-26, ui-30) the file is opened only when its samples are drawn (drawWaveSmooth's own limit, with a margin)
                    const auto* pk = peaksOf (*wac);
                    const double px = jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
                    const double samplesPerCol = range.getLength().inSeconds() / jmax (1.0, area.getWidth() * px) * (pk != nullptr ? pk->sampleRate : wac->getPlaybackFile().getSampleRate());
                    auto* samples = samplesPerCol * 0.5 < (pk != nullptr ? (double) Peaks::spp[0] : 512.0) ? peakReader (*wac) : nullptr;
                    if (thumbnail->getNumChannels() > 1 && area.getHeight() > 30)
                    {
                        auto top = area.removeFromTop (area.getHeight() / 2);
                        drawWaveSmooth (g, *thumbnail, samples, top, range, 0, waveZoom, pk, fadeGain);
                        drawWaveSmooth (g, *thumbnail, samples, area, range, 1, waveZoom, pk, fadeGain);
                    }
                    else drawWaveSmooth (g, *thumbnail, samples, area, range, 0, waveZoom, pk, fadeGain);
                };
                auto& wms = wac->getWarpTimeManager().getMarkers();
                if (wac->getWarpTime() && wms.size() >= 2 && ! wac->getIsReversed())
                {
                    // stretch markers: each piece of the file is drawn where it plays now (moves live while dragging)
                    for (int i = 0; i + 1 < wms.size(); ++i)
                    {
                        // (2026-12-26, ui-11) the markers' times are the file's: / speed = the clip's seconds
                        auto w0 = wms[i]->warpTime.inSeconds() / speed, w1 = wms[i + 1]->warpTime.inSeconds() / speed;
                        auto s0 = wms[i]->sourceTime.inSeconds(), s1 = wms[i + 1]->sourceTime.inSeconds();
                        if (w1 - w0 <= 1.0e-6) continue;
                        // visible part of this piece, in clip time
                        auto a = jmax (w0, off), b = jmin (w1, off + len);
                        if (b <= a) continue;
                        auto srcAt = [&] (double t) { return s0 + (s1 - s0) * (t - w0) / (w1 - w0); };
                        auto x0 = body.getX() + (float) ((a - off) * view.pxPerSec), x1 = body.getX() + (float) ((b - off) * view.pxPerSec);
                        drawRange ({ x0, body.getY(), x1 - x0, body.getHeight() },
                                   te::TimeRange (te::TimePosition::fromSeconds (jmax (0.0, srcAt (a))), te::TimePosition::fromSeconds (jmax (0.0, srcAt (b)))));
                    }
                }
                else drawRange (body, src);
            }
        }
        else if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
        {
            auto& seq = mc->getSequence();
            // (user 2026-12-23 00:56) where the notes really play: counted from the content's start and only inside the clip. They were drawn
            // from the clip's own start, so a clip trimmed or split on the left showed its hidden first notes again (the sound was right)
            auto eachNote = [mc, &seq] (auto&& fn)
            {
                const double from = mc->getStartBeat().inBeats(), to = mc->getEndBeat().inBeats(), content = mc->getContentStartBeat().inBeats();
                const bool looped = mc->isLooping();
                const double ls = mc->getLoopStartBeats().inBeats(), ll = jmax (0.001, mc->getLoopLengthBeats().inBeats());
                for (auto n : seq.getNotes())
                {
                    const double b = n->getStartBeat().inBeats(), len = n->getLengthBeats().inBeats();
                    if (looped && (b < ls - 1.0e-6 || b >= ls + ll)) continue;
                    for (double at = content + (looped ? b - ls : b); at < to; at += ll)
                    {
                        if (at + len > from) fn (*n, jmax (from, at), jmin (to, at + len));
                        if (! looped) break;
                    }
                }
            };
            auto& tempo = project.getEdit().tempoSequence;
            auto secs = [&tempo] (double beat) { return tempo.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); };
            int lo = 127, hi = 0;
            for (auto n : seq.getNotes()) { lo = jmin (lo, n->getNoteNumber()); hi = jmax (hi, n->getNoteNumber()); }
            if (hi < lo) { lo = 60; hi = 60; }
            auto range = jmax (12, hi - lo + 1);
            if (hi > lo) lo -= (range - (hi - lo + 1)) / 2;                    // few notes: in the middle of the clip
            // the notes: thin dashes in one light tint of the clip's own hue
            if (! muted && ! darkWave) ink = Colour::fromHSV (hue, jmin (0.34f, sat * 0.52f), 0.97f, 1.0f);
            if (hi == lo)
            {
                // drum / rack clip: draw each hit as a vertical bar (step-style)
                auto clipStart0 = mc->getPosition().getStart().inSeconds();
                g.setColour (ink);
                eachNote ([&] (te::MidiNote&, double from, double)
                {
                    auto s = secs (from);
                    auto x = (float) ((s - clipStart0) * view.pxPerSec);
                    // small dashes on one line (they were bars from the bottom)
                    const float hx = snap (body.getX() + x);
                    g.fillRect (hx, snap (body.getCentreY() - 1.0f), jmax (2.0f, snap (jlimit (2.0f, 7.0f, (float) (view.pxPerSec * 0.07)))), 2.0f);
                });
                lo = hi = -1;
            }
            auto clipStart = mc->getPosition().getStart().inSeconds();
            g.setColour (ink);
            if (lo >= 0) eachNote ([&] (te::MidiNote& n, double from, double until)
            {
                auto s = secs (from), e = secs (until);
                auto x1 = (float) ((s - clipStart) * view.pxPerSec);
                auto x2 = (float) ((e - clipStart) * view.pxPerSec);
                auto y = body.getY() + body.getHeight() * (1.0f - (float) (n.getNoteNumber() - lo + 0.5f) / (float) range);
                auto h = jlimit (1.5f, 3.0f, body.getHeight() / (float) range - 1.0f);
                // on whole pixels: a line between two rows of pixels is smeared over both (it looked lit)
                const float nx = snap (body.getX() + x1), nh = jmax (1.0f / px, snap (jmin (h, 3.0f)));
                g.fillRect (nx, snap (y - nh * 0.5f), jmin (jmax (2.0f, snap (body.getX() + x2 - 1.0f) - nx), jmax (0.0f, r.getRight() - 1.0f - nx)), nh);    // (never past the clip's end)
            });
        }

        if (edges.joinedLeft && whole.getWidth() >= 8.0f)
        {
            g.setColour (Colours::black.withAlpha (jmin (0.42f, 0.42f * (whole.getWidth() - 4.0f) / 20.0f)));
            g.fillRect (whole.withWidth (1.0f / px));
        }
        paintFades (g);
        paintFxChip (g, col);
        paintWarpMarkers (g);
        paintTakeEnvelope (g);

        if (mode == Mode::stretchEnd || mode == Mode::stretchStart)
        {
            auto box = (mode == Mode::stretchEnd ? getLocalBounds().toFloat().removeFromRight (70) : getLocalBounds().toFloat().removeFromLeft (74).withTrimmedLeft (4.0f)).removeFromTop (16).translated (-4, 18);
            g.setColour (Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (box, 4.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x87\xa2 ")) + String (1.0 / stretchRatio, 2) + "x", box, Justification::centred);
        }
        if (slipping)
        {
            // how far the audio moved inside the clip, e.g. "-0:00.214"
            auto d = startPos.getOffset().inSeconds() - clip->getPosition().getOffset().inSeconds();
            auto txt = String (juce::CharPointer_UTF8 ("\xe2\x87\x86 ")) + (d < 0 ? "-" : "+")
                     + String::formatted ("%d:%06.3f", (int) (std::abs (d) / 60.0), std::fmod (std::abs (d), 60.0));
            auto box = getLocalBounds().toFloat().removeFromRight (96).removeFromTop (16).translated (-4, 18);
            g.setColour (Colours::black.withAlpha (0.6f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (txt, box, Justification::centred);
        }

        // muted (2026-11-19): striped over the grey, a red M in the corner - which take is heard shows at once
        if (muted)
        {
            auto b = getLocalBounds().toFloat().reduced (0.5f);
            g.saveState();
            Path clipPath; clipPath.addRoundedRectangle (b, rad); g.reduceClipRegion (clipPath);
            g.setColour (Colours::black.withAlpha (0.18f));
            for (float x = -b.getHeight(); x < b.getWidth(); x += 9.0f)
            { Path st; st.startNewSubPath (x, b.getBottom()); st.lineTo (x + b.getHeight(), b.getY()); g.strokePath (st, PathStrokeType (3.0f)); }
            g.restoreState();
            if (b.getWidth() > 26 && b.getHeight() > 12)
            {
                auto m = Rectangle<float> (b.getRight() - 21, b.getY() + 2, 17, jmin (12.0f, b.getHeight() - 4));
                g.setColour (P().red); g.fillRoundedRectangle (m, 3.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (9.5f), Font::bold)); g.drawText ("M", m, Justification::centred);
            }
        }
        auto ob = getLocalBounds().toFloat().reduced (selected ? 1.0f : 0.5f);
        // (2026-12-23, measured) a selected clip: the light name strip and one light line around, in the clip's own hue; the body stays
        if (selected && ! muted)
        {
            auto line = getLocalBounds().toFloat(); if (edges.pauseRight && line.getWidth() > 2.0f) line.removeFromRight (1.0f);
            const float w1 = 1.0f / px * jmax (1.0f, std::floor (px));
            g.setColour (headCol.interpolatedWith (bodyCol, 0.12f)); g.drawRoundedRectangle (line.reduced (w1 * 0.5f), jmax (0.0f, rad - w1 * 0.5f), w1);
        }
        if (selected && muted) { g.setColour (Colour (0xffb0b0b0)); g.drawRoundedRectangle (UI::crisp (ob), rad, 1.0f); }   // (a muted clip has no colour to show it with)
    }

    // (307) the user's mouse actions: the keys are read through the table, then the standard code runs
    String mousePlace (Point<float> p) const 
    {
        const float w = (float) getWidth(), edge = w < 12.0f ? 0.0f : jmin (10.0f, w * 0.25f);        // (a narrow clip is not all edge)
        return p.x < edge || p.x > w - edge ? "clipEdge" : "clip";
    }
    ModifierKeys liveMods() const { return MouseActions::resolve (maPlace.isEmpty() ? String ("clip") : maPlace, ModifierKeys::getCurrentModifiers()).mods; }

    void mouseDown (const MouseEvent& e0) override
    {
        maPlace = mousePlace (e0.position);
        auto r = MouseActions::resolve (maPlace, e0.mods);
        maSpecial = r.special;
        if (maSpecial == MouseActions::nothing) { mode = Mode::none; return; }
        mouseDownStd (MouseActions::withMods (e0, r.mods));
        fadeEdges.reset();
        if (mode == Mode::move || mode == Mode::trimStart || mode == Mode::trimEnd) fadeEdges.emplace (project.getEdit());        // (2026-12-26, app-2-1)
        if (mode != Mode::none) HeldDrag::begin (*this, [this] { giveUpDrag(); });
    }
    // (2026-12-26, control-11) Esc during a drag: everything back to where it was at the press, no undo step left behind
    void giveUpDrag()
    {
        auto& um = project.getEdit().getUndoManager();
        for (auto& u : upbeats)                                    // (what was moved live past the undo manager goes back by hand)
            if (auto* mc = dynamic_cast<te::MidiClip*> (u.clip.get()); mc != nullptr && u.shifted > 0.0)
                mc->getSequence().moveAllBeatPositions (te::BeatDuration::fromBeats (-u.shifted), nullptr);
        upbeats.clear();
        for (auto& sn : slipNotes) sn.note->setStartAndLength (te::BeatPosition::fromBeats (sn.start), te::BeatDuration::fromBeats (sn.length), nullptr);
        slipNotes.clear(); slipBeats = 0.0;
        if (mode == Mode::stretchEnd)
            if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
            {
                auto notes = mc->getSequence().getNotes();
                for (int i = 0; i < notes.size() && i < (int) stretchNotes.size(); ++i)
                    notes[i]->setStartAndLength (te::BeatPosition::fromBeats (stretchNotes[(size_t) i].first), te::BeatDuration::fromBeats (stretchNotes[(size_t) i].second), nullptr);
            }
        const bool step = mode == Mode::move ? moved : mode == Mode::select ? false
                        : (mode == Mode::slip || mode == Mode::stretchEnd || mode == Mode::stretchStart || mode == Mode::warp || mode == Mode::envelope) ? true : editStepOpen;
        if (step) um.undoCurrentTransactionOnly();
        if (mode == Mode::select) dropMarquee (project.getEdit(), view);
        if (mode == Mode::move && onTrackPreview) onTrackPreview ({}, 0);
        if (globalHover >= 0) { globalHover = -1; if (GlobalDrop::hover) GlobalDrop::hover (-1); }
        slipping = altCutPending = flexCreated = moved = editStepOpen = false;
        mode = Mode::none; envDrag = -1; warpDrag = -1; neighbour = nullptr; group.clear(); trackDelta = 0;
        if (auto* lane = getParentComponent()) lane->repaint();
        repaint();
    }
    void mouseDrag (const MouseEvent& e0) override
    {
        if (maSpecial == MouseActions::nothing) return;
        mouseDragStd (MouseActions::withMods (e0, MouseActions::resolve (maPlace, e0.mods).mods));
    }
    void mouseUp (const MouseEvent& e0) override
    {
        HeldDrag::end();
        if (maSpecial == MouseActions::nothing) { maSpecial = 0; maPlace = {}; return; }
        // copy and move: copies are left where the clips were (made before the clips change track, which is also async)
        if (maSpecial == MouseActions::copyMove && mode == Mode::move && moved && globalHover < 0)
        {
            std::vector<std::pair<te::Clip::Ptr, te::TimePosition>> orig { { clip, startPos.getStart() } };
            for (auto& g : group) if (g.first != nullptr) orig.push_back ({ g.first, g.second.getStart() });
            MessageManager::callAsync ([orig]
            {
                for (auto& [c, at] : orig)
                {
                    if (c == nullptr || c->getTrack() == nullptr) continue;
                    TrackHelpers::captureARAForCopy (*c);
                    auto copy = te::duplicateClip (*c);
                    TrackHelpers::clearARACapture (*c);
                    if (copy != nullptr) TempoEdit::moveTo (*copy, at);
                }
            });
        }
        mouseUpStd (MouseActions::withMods (e0, MouseActions::resolve (maPlace, e0.mods).mods));
        maSpecial = 0; maPlace = {};
    }

    void mouseDownStd (const MouseEvent& e)
    {
        editStepOpen = false;
        view.press (getX() + e.position.x);       // (2026-12-26, arrange-35)
        auto& sel = project.getSelection();
        if (! fxChip.isEmpty() && fxChip.contains (e.position) && ! e.mods.isPopupMenu())
        {
            if (! sel.isSelected (clip.get())) sel.selectOnly (clip.get());
            mode = Mode::none;
            showFxChipMenu();
            return;
        }
        // as in the Finder (FinderSel): click = only this, Cmd = in / out, Shift = the anchor .. this
        wasSelectedAtDown = sel.isSelected (clip.get());
        // (2026-12-26, arrange-2) another selection: a time range drawn before is over (Delete, Cut and Copy took the old range, not this clip)
        if (! e.mods.isPopupMenu() || ! wasSelectedAtDown) dropMarquee (project.getEdit(), view);
        if (! e.mods.isPopupMenu()) FinderSel::clickClip (project, view, *clip, e.mods);
        else if (! wasSelectedAtDown) sel.selectOnly (clip.get());
        if (auto t = clip->getTrack()) project.selectTrack (t);
        // (2026-12-26, arrange-43) a frozen track plays its render: a change of its clips would not be heard
        if (auto t = clip->getTrack(); t != nullptr && t->isFrozen (te::Track::anyFreeze) && ! e.mods.isPopupMenu())
        {
            mode = Mode::none;
            if (TrackHelpers::armStatus) TrackHelpers::armStatus ("The track is frozen: unfreeze it to edit");
            if (auto* lane = getParentComponent()) lane->repaint();
            return;
        }

        startPos = clip->getPosition();
        // every selected clip moves together (time and track)
        group.clear();
        for (auto c : sel.getItemsOfType<te::Clip>())
            if (c != clip.get() && ! (c->getTrack() != nullptr && c->getTrack()->isFrozen (te::Track::anyFreeze)))       // (2026-12-26, c3-9: a frozen track's clips stay)
                group.push_back ({ te::Clip::Ptr (c), c->getPosition() });
        trackDelta = 0;

        // a stretch marker is held first (anywhere along its line, most easily at the grip in the middle), before the take envelope
        if (! e.mods.isPopupMenu())
            if (auto idx = warpMarkerAt (e.position); idx >= 0)
            {
                if (e.mods.isAltDown()) { removeWarpMarker (idx); mode = Mode::none; return; }
                warpDrag = idx; mode = Mode::warp; flexCreated = false;
                warpDragStart = markerTimelineSec (idx);
                project.getEdit().getUndoManager().beginNewTransaction ("Move stretch marker");
                rememberWarp();
                return;
            }

        // take envelope editing (Vol / Pan / Pitch line over the clip)
        if (Take::shown (*clip) != Take::Kind::none && ! e.mods.isPopupMenu() && e.x > 7 && e.x < getWidth() - 7)
            if (envelopeMouseDown (e)) { mode = Mode::envelope; return; }

        // Word Stretch (Logic style): click a word on the waveform = a marker there (on its transient) with anchors at the
        // neighbouring transients, so dragging it only stretches that word; a click without dragging pulls it onto the grid
        if (! e.mods.isPopupMenu() && ! e.mods.isAltDown() && ! e.mods.isCommandDown() && inFlexBody (e.position))
            if (auto z0 = zoneAt (e.position); z0 == Zone::grab || z0 == Zone::select)
                if (flexMouseDown (e)) return;

        mode = Mode::move;
        auto z = zoneAt (e.position);
        if ((z == Zone::stretchEnd || z == Zone::stretchStart) && ! e.mods.isPopupMenu())
        {
            mode = z == Zone::stretchEnd ? Mode::stretchEnd : Mode::stretchStart;
            stretchStartOffset = clip->getPosition().getOffset().inSeconds();
            stretchRatio = 1.0;
            project.getEdit().getUndoManager().beginNewTransaction ("Change clip speed");
            if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
            {
                stretchStartSpeed = Tools::fileRate (*ac);      // (a clip that follows the tempo: the speed it plays at now; it stops following with the first real drag step)
            }
            else if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
            {
                stretchNotes.clear();
                for (auto n : mc->getSequence().getNotes())
                    stretchNotes.push_back ({ n->getStartBeat().inBeats(), n->getLengthBeats().inBeats() });
                stretchLoop = mc->isLooping() ? std::pair (mc->getLoopStartBeats().inBeats(), mc->getLoopLengthBeats().inBeats()) : std::pair (0.0, 0.0);       // (2026-12-26, arrange-22)
            }
            return;
        }
        // ⌥ inside a clip: click = cut it there, drag = slip the audio / notes inside the clip
        if (e.mods.isAltDown() && ! e.mods.isCommandDown() && ! e.mods.isPopupMenu() && z != Zone::trimStart && z != Zone::trimEnd)
        {
            mode = Mode::slip;
            altCutPending = true;
            slipping = true;
            project.getEdit().getUndoManager().beginNewTransaction ("Slip");
            // (user 2026-11-13 02:14) MIDI slips by its notes (drawn and played from the clip's start), both ways;
            // their places at the press, moved live without undo steps, the final move made undoable on release
            slipNotes.clear();
            auto keepNotes = [this] (te::Clip* c)
            {
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                {
                    // (2026-12-26, arrange-3) to the left only as far as the clip's first note goes: the notes were crushed together at 0
                    double first = 1.0e12;
                    for (auto n : mc->getSequence().getNotes()) first = jmin (first, n->getStartBeat().inBeats());
                    for (auto n : mc->getSequence().getNotes()) slipNotes.push_back ({ n, n->getStartBeat().inBeats(), n->getLengthBeats().inBeats(), jmax (0.0, first) });
                }
            };
            keepNotes (clip.get());
            for (auto& g : group) keepNotes (g.first.get());
            getParentComponent()->repaint();
            return;
        }
        if (z == Zone::trimEnd) mode = Mode::trimEnd;
        else if (z == Zone::trimStart)
        {
            mode = Mode::trimStart;
            upbeats.clear();
            auto pullable = [this] (te::Clip* c, const te::ClipPosition& p)
            {
                if (auto* mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && ! mc->isLooping() && ! mc->state.hasProperty (IDs::patternId)) upbeats.push_back ({ te::Clip::Ptr (c), p });
            };
            pullable (clip.get(), startPos);
            for (auto& g : group) pullable (g.first.get(), g.second);
        }
        else if (e.mods.isAltDown() && e.mods.isCommandDown()) { addStretchMarker (e); mode = Mode::none; }
        else if (z == Zone::fadeIn)  mode = Mode::fadeIn;
        else if (z == Zone::fadeOut) mode = Mode::fadeOut;
        else if (z == Zone::xfadeStart || z == Zone::xfadeEnd)
        {
            xfadeAtEnd = z == Zone::xfadeEnd;
            neighbour = neighbourAt (xfadeAtEnd);
            mode = Mode::crossfade;
            if (neighbour != nullptr) neighbourStart = neighbour->getPosition();
            else mode = Mode::move;
        }
        else if (z == Zone::select && ! e.mods.isCommandDown())
        {
            mode = Mode::select;             // (the range drawn before went with the press, above)
            if (Prefs::flag ("edit.clickLocates"))
            {
                auto t = jmax (0.0, view.xToSec (e.getEventRelativeTo (getParentComponent()).x));
                project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (t));
            }
        }

        slipping = mode == Mode::slip;
        if (e.mods.isPopupMenu())
        {
            mode = Mode::none;
            if ((z == Zone::fadeIn || z == Zone::fadeOut || z == Zone::xfadeStart || z == Zone::xfadeEnd)
                 && dynamic_cast<te::AudioClipBase*> (clip.get()) != nullptr)
                showFadeMenu (z);
            else
                showMenu();
        }
        getParentComponent()->repaint();
    }

    void mouseDragStd (const MouseEvent& e0)
    {
        if (mode == Mode::none) return;
        if (mode == Mode::envelope) { envelopeDrag (e0); return; }
        // (2026-12-26, arrange-35) at the edge of the lanes the view goes on; the distance is the time between the press and the mouse now
        const bool across = mode == Mode::move || mode == Mode::trimStart || mode == Mode::trimEnd || mode == Mode::stretchStart || mode == Mode::stretchEnd || mode == Mode::select;
        const auto e = view.edgeScrolled (e0, *this, across, mode == Mode::move || mode == Mode::select);
        auto delta = view.xToSec (getX() + e.position.x) - view.pressSec;
        auto snapped = [this] (double sec)
        {
            // Shift (or Cmd) = free, off the grid
            if (! view.snap || liveMods().isCommandDown() || liveMods().isShiftDown()) return sec;
            auto& ts = project.getEdit().tempoSequence;
            auto b = ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, sec))).inBeats();
            return ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, b))).inSeconds();
        };

        // (review B4, 2026-12-22) a trim, fade or crossfade drag is its own undo step (move, slip, stretch and split
        // already were): Undo right after it takes back only this
        // (2026-12-23, found by tools/screencheck) nothing is changed before the step is open: the first pixel went into the step before, so
        // one Undo left a hair of the trim or crossfade behind (and the two clips stayed on two rows)
        if (! editStepOpen && (mode == Mode::fadeIn || mode == Mode::fadeOut || mode == Mode::crossfade || mode == Mode::trimEnd || mode == Mode::trimStart)
            && std::abs (e.getDistanceFromDragStartX()) < 2) return;
        if (! editStepOpen && (mode == Mode::fadeIn || mode == Mode::fadeOut || mode == Mode::crossfade || mode == Mode::trimEnd || mode == Mode::trimStart)
            && std::abs (e.getDistanceFromDragStartX()) >= 2)
        {
            editStepOpen = true;
            project.getEdit().getUndoManager().beginNewTransaction (mode == Mode::trimEnd || mode == Mode::trimStart ? "Trim clip" : mode == Mode::crossfade ? "Crossfade" : "Fade");
        }
        switch (mode)
        {
            case Mode::warp:
            {
                if (! reallyDragged (e0)) return;       // (2026-12-26, control-13: a click with a shaking hand put the marker onto the grid)
                if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
                {
                    auto start = wac->getPosition().getStart().inSeconds();
                    auto t = snapped (jmax (start, warpDragStart + delta));
                    auto& wtm = wac->getWarpTimeManager();
                    auto& ms = wtm.getMarkers();
                    auto off = wac->getPosition().getOffset().inSeconds();
                    auto w = (t - start + off) * Tools::fileRate (*wac);
                    if (warpDrag > 0 && warpDrag < ms.size()) w = jmax (w, ms[warpDrag - 1]->warpTime.inSeconds() + 0.005);
                    if (warpDrag + 1 < ms.size()) w = jmin (w, ms[warpDrag + 1]->warpTime.inSeconds() - 0.005);
                    wtm.moveMarker (warpDrag, te::TimePosition::fromSeconds (w));
                    repaint();
                }
                return;
            }
            case Mode::select:
            {
                if (e.getDistanceFromDragStart() < 4) return;
                auto a = snapped (view.pressSec), b = snapped (view.xToSec (getX() + e.x));
                view.marqueeAuto = false;
                view.marqueeStart = jmax (0.0, jmin (a, b));
                view.marqueeEnd = jmax (a, b);
                view.marqueeTracks.clear();
                if (auto t = clip->getTrack()) view.marqueeTracks.insert (t->itemID);
                // (2026-12-26, arrange-34) dragged up / down too: every track between, as in an empty lane (a hand's small slip up or down does not count)
                if (const int downY = e.getMouseDownScreenY() - view.scrolledSincePress(); tracksBetween && std::abs (e.getScreenY() - downY) > 12)
                    for (auto* t : tracksBetween (downY, e.getScreenY())) view.addMarqueeTrack (*t);
                project.getEdit().state.setProperty ("maxMarqueeStart", view.marqueeStart, nullptr); project.getEdit().state.setProperty ("maxMarqueeEnd", view.marqueeEnd, nullptr);
                if (auto* lane = getParentComponent())
                    if (auto* lanes = lane->getParentComponent()) for (auto* sib : lanes->getChildren()) sib->repaint();
                return;
            }
            case Mode::fadeIn: case Mode::fadeOut:
            {
                if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
                {
                    const bool in = mode == Mode::fadeIn;
                    const double want = in ? e.x / view.pxPerSec : (getWidth() - e.x) / view.pxPerSec;
                    eachFadeClip (*ac, [in, want] (te::AudioClipBase& x)
                    {
                        const double len = x.getPosition().getLength().inSeconds();
                        if (in) x.setFadeIn (te::TimeDuration::fromSeconds (jlimit (0.0, jmax (0.0, len - x.getFadeOut().inSeconds()), want)));
                        else    x.setFadeOut (te::TimeDuration::fromSeconds (jlimit (0.0, jmax (0.0, len - x.getFadeIn().inSeconds()), want)));
                    });
                    repaint();
                }
                return;
            }
            case Mode::crossfade:
            {
                // (2026-12-26, arrange-29) a crossfade that is there changes from the length it has: its edge pulled outwards makes it longer, inwards shorter
                const auto& lp = xfadeAtEnd ? startPos : neighbourStart; const auto& rp = xfadeAtEnd ? neighbourStart : startPos;
                const double had = (lp.getEnd() - rp.getStart()).inSeconds(), dx = e.getDistanceFromDragStartX() / view.pxPerSec;
                applyCrossfade (had > 0.002 ? jmax (0.0, had + 2.0 * (xfadeAtEnd ? dx : -dx)) : std::abs (dx) * 2.0);
                break;
            }
            case Mode::move:
            {
                if (e.getDistanceFromDragStart() < 4 && ! moved) return;
                if (! moved) { moved = true; project.getEdit().getUndoManager().beginNewTransaction ("Move clips"); }
                // the clicked clip follows the grid; the others keep their distance to it (none goes before 0)
                auto newStart = jmax (0.0, snapped (startPos.getStart().inSeconds() + delta));
                auto shift = newStart - startPos.getStart().inSeconds();
                for (auto& g : group) shift = jmax (shift, -g.second.getStart().inSeconds());
                if (maSpecial == MouseActions::verticalOnly) shift = 0;
                TempoEdit::moveTo (*clip, te::TimePosition::fromSeconds (startPos.getStart().inSeconds() + shift));
                for (auto& g : group)
                    if (g.first != nullptr) TempoEdit::moveTo (*g.first, te::TimePosition::fromSeconds (g.second.getStart().inSeconds() + shift));
                // vertical: which track it lands on is shown while dragging; the clips change track on release
                // (moving them during the drag took the clip view away under the mouse and the drag stopped)
                if (onTrackDelta) trackDelta = maSpecial == MouseActions::timeOnly ? 0 : onTrackDelta (*clip, e.getScreenY());
                if (onTrackPreview) onTrackPreview (allMoving(), trackDelta);
                // over a global lane: lit there (released: the clip goes back and the lane acts on it)
                {
                    const int gl = GlobalDrop::laneAt ? GlobalDrop::laneAt (e.getScreenPosition()) : -1;
                    if (gl != globalHover) { globalHover = gl; if (GlobalDrop::hover) GlobalDrop::hover (gl); }
                }
                break;
            }
            case Mode::stretchEnd:
            {
                auto start = startPos.getStart().inSeconds();
                auto newEnd = snapped (startPos.getEnd().inSeconds() + delta);
                auto newLen = jmax (0.05, newEnd - start);
                stretchRatio = newLen / jmax (0.001, startPos.getLength().inSeconds());
                if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
                {
                    if (std::abs (stretchRatio - 1.0) < 1.0e-6 && ac->getAutoTempo()) break;
                    if (ac->getAutoTempo()) ac->setAutoTempo (false);
                    if (ac->getTimeStretchMode() == te::TimeStretcher::disabled) ac->setTimeStretchMode (StretchModes::preferredFor (*ac));
                    ac->setSpeedRatio (stretchStartSpeed / stretchRatio);
                    // the same audio stays at the clip start: the offset scales with the new speed
                    clip->setPosition ({ { startPos.getStart(), te::TimeDuration::fromSeconds (newLen) },
                                         te::TimeDuration::fromSeconds (stretchStartOffset * stretchRatio) });
                }
                else if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
                {
                    auto notes = mc->getSequence().getNotes();
                    for (int i = 0; i < notes.size() && i < (int) stretchNotes.size(); ++i)
                        notes[i]->setStartAndLength (te::BeatPosition::fromBeats (stretchNotes[(size_t) i].first * stretchRatio),
                                                     te::BeatDuration::fromBeats (jmax (0.01, stretchNotes[(size_t) i].second * stretchRatio)), nullptr);
                    if (stretchLoop.second > 0.0)       // (arrange-22: the loop grows with its notes, else the second half was silent)
                        mc->setLoopRangeBeats ({ te::BeatPosition::fromBeats (stretchLoop.first * stretchRatio), te::BeatDuration::fromBeats (stretchLoop.second * stretchRatio) });
                    // (the hidden start grows with it: a clip trimmed on the left kept its old offset and its notes ran away)
                    clip->setPosition ({ { startPos.getStart(), te::TimeDuration::fromSeconds (newLen) }, te::TimeDuration::fromSeconds (startPos.getOffset().inSeconds() * stretchRatio) });
                }
                repaint();
                break;
            }
            case Mode::stretchStart:
            {
                // ⌥ + left edge: the end stays, the start moves, the audio stretches to fit (pitch stays)
                auto end = startPos.getEnd().inSeconds();
                auto newStart = jlimit (0.0, end - 0.05, snapped (startPos.getStart().inSeconds() + delta));
                auto newLen = end - newStart;
                stretchRatio = newLen / jmax (0.001, startPos.getLength().inSeconds());
                if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
                {
                    if (std::abs (stretchRatio - 1.0) < 1.0e-6 && ac->getAutoTempo()) break;
                    if (ac->getAutoTempo()) ac->setAutoTempo (false);
                    if (ac->getTimeStretchMode() == te::TimeStretcher::disabled) ac->setTimeStretchMode (StretchModes::preferredFor (*ac));
                    ac->setSpeedRatio (stretchStartSpeed / stretchRatio);
                    clip->setPosition ({ { te::TimePosition::fromSeconds (newStart), te::TimeDuration::fromSeconds (newLen) },
                                         te::TimeDuration::fromSeconds (stretchStartOffset * stretchRatio) });
                }
                repaint();
                break;
            }
            case Mode::trimEnd:
            {
                auto newEnd = snapped (startPos.getEnd().inSeconds() + delta);
                // (2026-12-26, ideas-B) never down to nothing: snapped onto its own start a clip was 0.01 s long and could not be seen
                if (newEnd - startPos.getStart().inSeconds() < leastTrim) newEnd = startPos.getStart().inSeconds() + leastLength (startPos, true);
                clip->setLength (te::TimeDuration::fromSeconds (jmin (newEnd, loopRoom (*clip, startPos)) - startPos.getStart().inSeconds()), true);
                // (2026-12-22) every selected clip is trimmed by the same amount (only the clicked one was)
                for (auto& [c, pos] : group)
                    if (c != nullptr) c->setLength (te::TimeDuration::fromSeconds (jmin (loopRoom (*c, pos) - pos.getStart().inSeconds(), jmax (leastLength (pos, false), pos.getLength().inSeconds() + newEnd - startPos.getEnd().inSeconds()))), true);
                break;
            }
            case Mode::trimStart:
            {
                auto newStart = snapped (startPos.getStart().inSeconds() + delta);
                if (startPos.getEnd().inSeconds() - newStart < leastTrim) newStart = startPos.getEnd().inSeconds() - leastLength (startPos, true);        // (2026-12-26, ideas-B)
                newStart = jmax (0.0, newStart);
                // (2026-12-26, arrange-39) audio stops at its file's start; a MIDI clip can go on to the left (an upbeat)
                if (dynamic_cast<te::MidiClip*> (clip.get()) == nullptr || upbeats.empty() || upbeats.front().clip != clip) newStart = jmax (newStart, startPos.getStart().inSeconds() - startPos.getOffset().inSeconds());
                trimStartOf (*clip, startPos, newStart);
                for (auto& [c, pos] : group)
                    if (c != nullptr) trimStartOf (*c, pos, pos.getStart().inSeconds() + newStart - startPos.getStart().inSeconds());
                break;
            }
            case Mode::slip:
            {
                if (altCutPending && e.getDistanceFromDragStart() < 3) return;
                altCutPending = false;
                // audio: the offset (stops at the file's start); MIDI: the notes (see the press)
                if (dynamic_cast<te::MidiClip*> (clip.get()) == nullptr)
                    clip->setOffset (te::TimeDuration::fromSeconds (jmax (0.0, startPos.getOffset().inSeconds() - delta)));
                // (user 2026-11-12 23:49) every selected clip slips along (each audio stops at its own file's start)
                for (auto& [c, pos] : group)
                    if (c != nullptr && dynamic_cast<te::MidiClip*> (c.get()) == nullptr)
                        c->setOffset (te::TimeDuration::fromSeconds (jmax (0.0, pos.getOffset().inSeconds() - delta)));
                slipBeats = slipDeltaBeats (delta);
                for (auto& sn : slipNotes) sn.note->setStartAndLength (te::BeatPosition::fromBeats (sn.start + jmax (slipBeats, -sn.first)), te::BeatDuration::fromBeats (sn.length), nullptr);
                repaintSlipped();   // every slipped clip's waveform / notes follow the mouse at once
                break;
            }
            case Mode::none: case Mode::envelope: break;
        }
        if (onChanged) onChanged();
    }

    // (2026-12-26, app-2-10) a cut in the middle of a longer fade: the engine keeps the fade on one side of it only, so the level at the cut changes. Said
    static bool cutsFade (te::Clip& c, double t)
    {
        auto* a = dynamic_cast<te::AudioClipBase*> (&c);
        if (a == nullptr) return false;
        const auto p = a->getPosition();
        const double s = p.getStart().inSeconds(), e = p.getEnd().inSeconds();
        return t > s + 0.001 && t < e - 0.001 && (s + a->getFadeIn().inSeconds() - t > 0.02 || t - (e - a->getFadeOut().inSeconds()) > 0.02);
    }
    static constexpr const char* cutsFadeText = "Cut inside a fade: one side keeps it, the level at the cut changes";

    // ⌥-click without a drag: cut the clip at the mouse (on the grid when close to a line)
    void altCut (int x)
    {
        auto t = clip->getPosition().getStart().inSeconds() + x / view.pxPerSec;
        if (view.snap && ! liveMods().isShiftDown())
        {
            auto& ts = project.getEdit().tempoSequence;
            auto b = ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats();
            auto snappedT = ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, b))).inSeconds();
            if (std::abs (snappedT - t) * view.pxPerSec < 10.0) t = snappedT;
        }
        if (auto ct = dynamic_cast<te::ClipTrack*> (clip->getTrack()))
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Split");
            auto c = clip;
            MessageManager::callAsync ([ct, c, t]
            {
                const bool said = cutsFade (*c, t);
                SplitHold::begin (ct->edit); ct->splitClip (*c, te::TimePosition::fromSeconds (t));
                if (said && Prefs::ctx().status) Prefs::ctx().status (cutsFadeText);
            });
        }
    }

    // the ⌥ pointer: an arrow with ↔ under it (slip / cut)
    static const MouseCursor& slipCursor()
    {
        static MouseCursor cur = []
        {
            Image img (Image::ARGB, 32, 32, true);
            Graphics g (img);
            Path arrow;
            arrow.startNewSubPath (2, 1); arrow.lineTo (2, 16); arrow.lineTo (6, 12.5f); arrow.lineTo (9, 18.5f);
            arrow.lineTo (11, 17.5f); arrow.lineTo (8.2f, 11.6f); arrow.lineTo (13, 11.6f); arrow.closeSubPath();
            g.setColour (Colours::white); g.strokePath (arrow, PathStrokeType (2.0f));
            g.setColour (Colours::black); g.fillPath (arrow);
            Path lr;
            const float y = 25.0f;
            lr.startNewSubPath (9, y); lr.lineTo (27, y);
            lr.startNewSubPath (12.5f, y - 3.5f); lr.lineTo (9, y); lr.lineTo (12.5f, y + 3.5f);
            lr.startNewSubPath (23.5f, y - 3.5f); lr.lineTo (27, y); lr.lineTo (23.5f, y + 3.5f);
            g.setColour (Colours::white); g.strokePath (lr, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (Colours::black); g.strokePath (lr, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            return MouseCursor (ScaledImage (img, 1.0), { 2, 1 });
        }();
        return cur;
    }

    void modifierKeysChanged (const ModifierKeys&) override
    {
        if (isMouseOver (false)) updateCursor (getMouseXYRelative().toFloat());
    }

    void updateCursor (Point<float> p)
    {
        auto z = zoneAt (p);
        auto mods = ModifierKeys::getCurrentModifiers();
        if (! mods.isAltDown() && warpMarkerAt (p) >= 0) { setMouseCursor (MouseCursor::LeftRightResizeCursor); return; }
        if (! mods.isAltDown() && ! mods.isCommandDown() && inFlexBody (p) && (z == Zone::grab || z == Zone::select))
        {
            setMouseCursor (MouseCursor::CrosshairCursor);
            return;
        }
        if (mods.isAltDown() && ! mods.isCommandDown() && z != Zone::trimStart && z != Zone::trimEnd && z != Zone::stretchEnd && z != Zone::stretchStart)
        {
            setMouseCursor (slipCursor());
            return;
        }
        switch (z)
        {
            case Zone::trimStart: case Zone::trimEnd: setMouseCursor (MouseCursor::LeftRightResizeCursor); break;
            case Zone::stretchEnd: setMouseCursor (MouseCursor::RightEdgeResizeCursor); break;
            case Zone::stretchStart: setMouseCursor (MouseCursor::LeftEdgeResizeCursor); break;
            case Zone::fadeIn: case Zone::fadeOut: case Zone::xfadeStart: case Zone::xfadeEnd: setMouseCursor (MouseCursor::CrosshairCursor); break;
            case Zone::select: setMouseCursor (MouseCursor::IBeamCursor); break;
            case Zone::grab:   setMouseCursor (MouseCursor::DraggingHandCursor); break;
        }
    }

    void mouseUpStd (const MouseEvent& e)
    {
        // a plain click on a clip (no drag): it alone is selected. While stopped the playhead also goes there
        // (the start point); while playing it doesn't jump - locating during playback is the ruler's job
        if (mode == Mode::move && moved && globalHover >= 0)
        {
            // dropped on a global lane: the move is taken back, the lane acts on the clip (where it was let go)
            const int lane = globalHover;
            globalHover = -1;
            if (GlobalDrop::hover) GlobalDrop::hover (-1);
            if (onTrackPreview) onTrackPreview ({}, 0);
            const double at = jmax (0.0, view.xToSec ((float) (getX() + e.x)));
            project.getEdit().getUndoManager().undoCurrentTransactionOnly();
            te::Clip::Ptr c = clip;
            mode = Mode::none; moved = false; group.clear(); trackDelta = 0;
            MessageManager::callAsync ([lane, c, at] { if (GlobalDrop::dropped && c->getTrack() != nullptr) GlobalDrop::dropped (lane, *c, at); });
            repaint();
            return;
        }
        if (mode == Mode::move && moved)
        {
            if (onTrackPreview) onTrackPreview ({}, 0);
            const bool rows = trackDelta != 0 && onMoveByTracks;
            if (rows || (onMovedInTime && std::abs (clip->getPosition().getStart().inSeconds() - startPos.getStart().inSeconds()) > 1.0e-6))
            {
                auto clips = allMoving();
                Array<te::Clip::Ptr> keep;
                auto laidOver = [&] (te::Clip& c, te::TimeRange before)
                {
                    if (auto ct = dynamic_cast<te::ClipTrack*> (c.getTrack()))
                        for (auto* o : ct->getClips()) if (! clips.contains (te::Clip::Ptr (o)) && o->getPosition().time.overlaps (before)) keep.addIfNotAlreadyThere (te::Clip::Ptr (o));
                };
                laidOver (*clip, startPos.time);
                for (auto& g : group) if (g.first != nullptr) laidOver (*g.first, g.second.time);
                auto after = [ed = fadeEdges]() mutable { if (ed) ed->settle(); };       // (app-2-1)
                if (rows) MessageManager::callAsync ([f = onMoveByTracks, clips, keep, d = trackDelta, after]() mutable { f (clips, keep, d); after(); });      // (2026-12-26, c3-5)
                else MessageManager::callAsync ([f = onMovedInTime, clips, keep, after]() mutable { f (clips, keep); after(); });
            }
        }
        // Cmd + click on a clip that was selected: out of the selection (Shift makes a range: nothing more here)
        if (mode == Mode::move && ! moved && wasSelectedAtDown && e.mods.isCommandDown() && ! e.mods.isShiftDown() && ! e.mods.isPopupMenu())
            project.getSelection().deselect (clip.get());
        if (mode == Mode::move && e.getDistanceFromDragStart() < 4 && ! e.mods.isAnyModifierKeyDown() && ! e.mods.isPopupMenu()
            && e.getNumberOfClicks() == 1)
        {
            project.getSelection().selectOnly (clip.get());
            FinderSel::setClipAnchor (project, *clip, false);
            auto& tr = project.getEdit().getTransport();
            if (! tr.isPlaying() && Prefs::flag ("edit.clickLocates"))
            {
                auto x = getX() + e.getMouseDownX();
                tr.setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x))));
            }
        }
        if (mode == Mode::warp && flexCreated && ! reallyDragged (e) && ! e.mods.isShiftDown() && view.snap)
            flexPullToGrid();
        if (mode == Mode::warp)
            if (auto w = dynamic_cast<te::WaveAudioClip*> (clip.get()))
            {
                StretchMarkers::removeUnneeded (*w);
                // nothing really changed (a click that left no moved marker): no empty step in Undo
                auto now = warpSnapshot (*w);
                bool same = w->getWarpTime() == warpWasOn && now.size() == warpBefore.size();
                for (size_t i = 0; same && i < now.size(); ++i)
                    same = std::abs (now[i].first - warpBefore[i].first) < 1.0e-6 && std::abs (now[i].second - warpBefore[i].second) < 1.0e-6;
                if (same || (! warpWasOn && now.size() <= 2)) project.getEdit().getUndoManager().undoCurrentTransactionOnly();
            }
        flexCreated = false;
        if (mode == Mode::slip && ! altCutPending && ! slipNotes.empty() && std::abs (slipBeats) > 1.0e-9)
        {
            auto& um = project.getEdit().getUndoManager();
            for (auto& sn : slipNotes) sn.note->setStartAndLength (te::BeatPosition::fromBeats (sn.start), te::BeatDuration::fromBeats (sn.length), nullptr);
            PatternModel::detach (*clip);               // (2026-12-26, app3-2)
            for (auto& g : group) if (g.first != nullptr) PatternModel::detach (*g.first);
            for (auto& sn : slipNotes) sn.note->setStartAndLength (te::BeatPosition::fromBeats (sn.start + jmax (slipBeats, -sn.first)), te::BeatDuration::fromBeats (sn.length), &um);
        }
        // (2026-12-24) the same for MIDI notes stretched with the clip's edge: Undo put the clip back but not its notes
        if (mode == Mode::stretchEnd && std::abs (stretchRatio - 1.0) > 1.0e-9)
            if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
            {
                auto notes = mc->getSequence().getNotes();
                auto* um2 = &project.getEdit().getUndoManager();
                auto put = [&] (double k, UndoManager* u)
                {
                    for (int i = 0; i < notes.size() && i < (int) stretchNotes.size(); ++i)
                        notes[i]->setStartAndLength (te::BeatPosition::fromBeats (stretchNotes[(size_t) i].first * k),
                                                     te::BeatDuration::fromBeats (k == 1.0 ? stretchNotes[(size_t) i].second : jmax (0.01, stretchNotes[(size_t) i].second * k)), u);
                };
                put (1.0, nullptr); PatternModel::detach (*mc); put (stretchRatio, um2);        // (app3-2)
            }
        if (mode == Mode::trimStart) keepUpbeats();
        if ((mode == Mode::trimStart || mode == Mode::trimEnd) && editStepOpen && fadeEdges) fadeEdges->settle();       // (app-2-1)
        fadeEdges.reset();
        slipNotes.clear(); slipBeats = 0.0;
        if (mode == Mode::slip && altCutPending) altCut (e.getMouseDownX());
        altCutPending = false;
        if (mode == Mode::select && e.getDistanceFromDragStart() < 4) dropMarquee (project.getEdit(), view);       // (2026-12-26, arrange-20)
        slipping = false; mode = Mode::none; envDrag = -1; warpDrag = -1; neighbour = nullptr; moved = false; group.clear(); trackDelta = 0; repaint();
    }

    void mouseMove (const MouseEvent& e) override
    {
        {
            float hx = -1.0f;
            if (auto w = dynamic_cast<te::WaveAudioClip*> (clip.get()); w != nullptr && inFlexBody (e.position) && warpMarkerAt (e.position) < 0
                 && ! e.mods.isAltDown() && ! e.mods.isCommandDown())
                hx = e.mods.isShiftDown() ? e.position.x : contentToX (*w, flexSnap (*w, xToContent (*w, e.position.x)));
            if (std::abs (hx - flexHoverX) > 0.5f) { flexHoverX = hx; repaint(); }
        }
        auto z = zoneAt (e.position);
        if (z != hoverZone) { hoverZone = z; repaint(); }
        updateCursor (e.position);
    }

    void mouseExit (const MouseEvent&) override { hoverZone = Zone::grab; flexHoverX = -1.0f; repaint(); }     // (the "+ FX" chip hides again)
    void mouseEnter (const MouseEvent&) override { repaint(); }

    // Smart Tool: the pointer's place on the clip decides the job (on by default).
    static bool smartToolOn() { return Settings::get().getBoolValue ("smartTool", true); }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto idx = warpMarkerAt (e.position); idx >= 0) { removeWarpMarker (idx); return; }
        // double-click = back to default: fades off, clip gain / pitch to 0
        if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
        {
            auto z = zoneAt (e.position);
            if ((z == Zone::fadeIn && ac->getFadeIn().inSeconds() > 0) || (z == Zone::fadeOut && ac->getFadeOut().inSeconds() > 0))
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Remove fade");
                eachFadeClip (*ac, [in = z == Zone::fadeIn] (te::AudioClipBase& x) { if (in) x.setFadeIn (te::TimeDuration()); else x.setFadeOut (te::TimeDuration()); });
                repaint();
                return;
            }
        }
        if (badgeRect.contains (e.position))
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Reset clip gain / pitch");
            if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get())) { ac->setGainDB (0.0f); ac->setPitchChange (0.0f); }
            else if (auto mc = dynamic_cast<te::MidiClip*> (clip.get()))
            {
                mc->setVolumeDb (0.0f);
                if (const int t = clip->state.getProperty ("maxTranspose", 0); t != 0)     // (2026-12-24: the badge stayed at its transpose)
                {
                    auto& um = project.getEdit().getUndoManager();
                    PatternModel::detach (*mc);          // (2026-12-26, app3-2)
                    for (auto n : mc->getSequence().getNotes()) n->setNoteNumber (jlimit (0, 127, n->getNoteNumber() - t), &um);
                    clip->state.setProperty ("maxTranspose", 0, &um);
                }
            }
            repaint();
            return;
        }
        if (auto m = Take::modifierFor (*clip, Take::shown (*clip), false))
        {
            auto& curve = m->getCurve (Take::typeOf (Take::shown (*clip))).curve;
            auto hit = envPointAt (curve, e.position, m->getCurve (Take::typeOf (Take::shown (*clip))).limits);
            if (hit >= 0) { curve.removePoint (hit, &project.getEdit().getUndoManager()); repaint(); return; }
        }
        if (onOpen) onOpen (*clip);
    }

    std::function<void()> onChanged;
    std::function<void (te::Clip&)> onOpen;
    std::function<void (te::Clip&, int y)> onMoveToTrackAt;
    // moving clips to other tracks: how many tracks down (up < 0) the pointer is; a preview while dragging; the move
    std::function<int (te::Clip&, int screenY)> onTrackDelta;
    std::function<void (Array<te::Clip::Ptr>, int)> onTrackPreview;
    std::function<void (Array<te::Clip::Ptr>, Array<te::Clip::Ptr>)> onMovedInTime;     // the clips; those that lay over one of them before
    std::function<void (Array<te::Clip::Ptr>, Array<te::Clip::Ptr>, int)> onMoveByTracks;      // (... and how many rows)
    int debugMode() const { return (int) mode; }
    int debugDelta() const { return trackDelta; }
    Array<te::Clip::Ptr> allMoving() const { Array<te::Clip::Ptr> a; a.add (clip); for (auto& g : group) if (g.first != nullptr) a.add (g.first); return a; }
    std::function<void (te::Clip&)> onShowProperties;
    std::function<void (te::Clip&)> onAddClipFx;
    std::function<void (te::Clip&)> onCompTakes;
    std::function<void (te::Clip&)> onMatchReference;
    std::function<void (te::Clip&)> onExternalEdit;                                     // (2026-12-26, arrange-45)
    std::function<Array<te::Track*> (int fromScreenY, int toScreenY)> tracksBetween;    // (arrange-34)
    static inline std::function<void()> deleteSelected, splitSelected;                  // (arrange-10: the whole selection, set by the main window)

private:
    Project& project;
    ArrangeView& view;
    te::Clip::Ptr clip;
    std::unique_ptr<te::SmartThumbnail> thumbnail;
    int lastCachedH = 0;           // the height the cache was made for (-1: make it again now)
    uint32 resizeStamp = 0;
    te::ClipPosition startPos;
    std::vector<std::pair<te::Clip::Ptr, te::ClipPosition>> group;     // the other selected clips, moved along
    int trackDelta = 0;
    std::optional<EdgeFades> fadeEdges;     // (2026-12-26, app-2-1) what played on into what when the drag began
    bool editStepOpen = false;          // this drag began its undo step (trim / fade / crossfade)
    int globalHover = -1;           // the global lane under a dragged clip
    bool moved = false, wasSelectedAtDown = false;
    enum class Mode { none, move, trimStart, trimEnd, slip, envelope, select, fadeIn, fadeOut, crossfade, warp, stretchEnd, stretchStart } mode = Mode::none;
    int warpDrag = -1;
    double warpDragStart = 0.0;          // the dragged marker's place on the timeline when the drag began
    // the clip's markers before a Flex click / marker drag: a click that changes nothing leaves no Undo step
    std::vector<std::pair<double, double>> warpBefore;
    bool warpWasOn = false;
    struct SlipNote { te::MidiNote* note; double start, length, first; };       // first: the clip's earliest note
    // (2026-12-26, arrange-39) a MIDI clip pulled out to the left past its content: its notes (and controllers) move right by the missing beats,
    // live without undo steps, made undoable on the release
    struct Upbeat { te::Clip::Ptr clip; te::ClipPosition pos; double shifted = 0.0; };
    std::vector<Upbeat> upbeats;
    // (2026-12-26, ideas-B) the shortest a trim makes a clip: one grid step for the edge that is held (when it snaps), else 0.05 s; one that is shorter already stays as it is
    static constexpr double leastTrim = 0.05;
    double leastLength (const te::ClipPosition& pos, bool held) const
    {
        double least = leastTrim;
        if (held && view.snap && ! liveMods().isCommandDown() && ! liveMods().isShiftDown())
        {
            auto& ts = project.getEdit().tempoSequence;
            const auto b = ts.toBeats (pos.getStart());
            least = jmax (least, (ts.toTime (b + te::BeatDuration::fromBeats (view.gridBeats * Tools::beatsPerQuarter (ts, pos.getStart()))) - pos.getStart()).inSeconds());
        }
        return jmin (least, jmax (0.001, pos.getLength().inSeconds()));
    }
    // (2026-12-26, ideas-B) looping clips in a row pulled longer together lay over each other and sounded twice: a loop ends where the next one of them begins
    double loopRoom (te::Clip& c, const te::ClipPosition& pos) const
    {
        double room = 1.0e12;
        if (! c.isLooping()) return room;
        auto next = [&] (const te::Clip* o, const te::ClipPosition& p)
        {
            if (o != nullptr && o != &c && o->getTrack() == c.getTrack() && p.getStart().inSeconds() >= pos.getEnd().inSeconds() - 0.001) room = jmin (room, p.getStart().inSeconds());
        };
        next (clip.get(), startPos);
        for (auto& g : group) next (g.first.get(), g.second);
        return jmax (room, pos.getEnd().inSeconds());
    }

    void trimStartOf (te::Clip& c, const te::ClipPosition& pos, double wanted)
    {
        const double content = pos.getStart().inSeconds() - pos.getOffset().inSeconds();       // where the content begins
        wanted = jmax (0.0, jmin (wanted, pos.getEnd().inSeconds() - leastLength (pos, false)));
        Upbeat* u = nullptr;
        for (auto& x : upbeats) if (x.clip.get() == &c) u = &x;
        auto* mc = dynamic_cast<te::MidiClip*> (&c);
        double missing = 0.0;
        if (u != nullptr && mc != nullptr && wanted < content - 1.0e-6)
        {
            auto& ts = project.getEdit().tempoSequence;
            missing = ts.toBeats (te::TimePosition::fromSeconds (content)).inBeats() - ts.toBeats (te::TimePosition::fromSeconds (wanted)).inBeats();
        }
        if (u != nullptr && mc != nullptr && std::abs (missing - u->shifted) > 1.0e-9)
        {
            mc->getSequence().moveAllBeatPositions (te::BeatDuration::fromBeats (missing - u->shifted), nullptr);
            u->shifted = missing;
        }
        if (missing > 0.0) c.setPosition ({ { te::TimePosition::fromSeconds (wanted), pos.getEnd() }, te::TimeDuration() });
        else c.setPosition ({ { te::TimePosition::fromSeconds (jmax (wanted, content)), pos.getEnd() }, te::TimeDuration::fromSeconds (jmax (0.0, jmax (wanted, content) - content)) });
    }
    void keepUpbeats()
    {
        for (auto& u : upbeats)
            if (auto* mc = dynamic_cast<te::MidiClip*> (u.clip.get()); mc != nullptr && u.shifted > 0.0)
            {
                mc->getSequence().moveAllBeatPositions (te::BeatDuration::fromBeats (-u.shifted), nullptr);
                mc->getSequence().moveAllBeatPositions (te::BeatDuration::fromBeats (u.shifted), &project.getEdit().getUndoManager());
            }
        upbeats.clear();
    }
    std::vector<SlipNote> slipNotes;
    double slipBeats = 0.0;
    // a slip's distance in beats at the clip's start (the grid as set, Shift free - as the drag's own delta)
    double slipDeltaBeats (double deltaSec) const
    {
        auto& ts = project.getEdit().tempoSequence;
        const auto t0 = startPos.getStart();
        return ts.toBeats (t0 + te::TimeDuration::fromSeconds (deltaSec)).inBeats() - ts.toBeats (t0).inBeats();
    }
    // the views of this clip and of every clip slipping with it, repainted now (not on the next async update)
    void repaintSlipped()
    {
        repaint();
        auto* lanes = getParentComponent() != nullptr ? getParentComponent()->getParentComponent() : nullptr;
        if (lanes == nullptr || group.empty()) return;
        for (auto* lane : lanes->getChildren())
            for (auto* ch : lane->getChildren())
                if (auto* cv = dynamic_cast<ClipView*> (ch); cv != nullptr && cv != this)
                    for (auto& g : group) if (g.first.get() == &cv->getClip()) { cv->repaint(); break; }
    }
    std::vector<std::pair<double, double>> warpSnapshot (te::WaveAudioClip& w)
    {
        std::vector<std::pair<double, double>> v;
        if (w.getWarpTime())
            for (auto* m : w.getWarpTimeManager().getMarkers()) v.push_back ({ m->sourceTime.inSeconds(), m->warpTime.inSeconds() });
        return v;
    }
    void rememberWarp()
    {
        if (auto w = dynamic_cast<te::WaveAudioClip*> (clip.get())) { warpWasOn = w->getWarpTime(); warpBefore = warpSnapshot (*w); }
    }
    bool flexCreated = false;            // the dragged marker was just made by a click in Word Stretch
    float flexHoverX = -1.0f;            // where a click would put a marker (shown as a thin line)
    Rectangle<float> badgeRect, fxChip;

    // stretch markers: lines over the waveform (drag = move on the grid, Shift = free, double-click / Option-click = remove)
    float warpMarkerX (te::WaveAudioClip& w, const te::WarpMarker& m) const { return contentToX (w, m.warpTime.inSeconds()); }
    // "content time": the clip's own time line (warp time = the file's seconds; 2026-12-24 also right when the clip follows the tempo or runs at another speed), offset included
    float contentToX (te::WaveAudioClip& w, double c) const { return (float) ((c / Tools::fileRate (w) - w.getPosition().getOffset().inSeconds()) * view.pxPerSec); }
    double xToContent (te::WaveAudioClip& w, float x) const { return (w.getPosition().getOffset().inSeconds() + x / view.pxPerSec) * Tools::fileRate (w); }
    double markerTimelineSec (int idx) const
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr || ! isPositiveAndBelow (idx, w->getWarpTimeManager().getMarkers().size())) return 0.0;
        return w->getPosition().getStart().inSeconds() + w->getWarpTimeManager().getMarkers()[idx]->warpTime.inSeconds() / Tools::fileRate (*w) - w->getPosition().getOffset().inSeconds();
    }

    static bool flexView() { return Settings::get().getBoolValue ("flexView", false); }
    bool inFlexBody (Point<float> p) const
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        return w != nullptr && flexView() && ! w->getIsReversed() && getHeight() >= 24
               && p.y > titleHeight() + 1.0f && p.x > 6.0f && p.x < (float) getWidth() - 6.0f;
    }

    // the clip's transients in content time (where they play now, after any stretching)
    std::vector<double> flexTransients (te::WaveAudioClip& w) const
    {
        std::vector<double> out;
        auto& src = Tools::transientsWhenReady (w, [safe = Component::SafePointer<ClipView> (const_cast<ClipView*> (this))] { if (safe != nullptr) safe->repaint(); });
        auto warp = w.getWarpTime();
        auto& wtm = w.getWarpTimeManager();
        out.reserve (src.size());
        for (auto t : src) out.push_back (warp ? wtm.sourceTimeToWarpTime (te::TimePosition::fromSeconds (t)).inSeconds() : t);      // (content time = the file's seconds)
        return out;
    }

    // a click near a transient (40 ms, or 8 px when zoomed in) means that transient
    double flexSnap (te::WaveAudioClip& w, double c) const
    {
        double best = jmax (0.04, 8.0 / view.pxPerSec), at = c;
        for (auto h : flexTransients (w))
            if (std::abs (h - c) < best) { best = std::abs (h - c); at = h; }
        return at;
    }

    bool flexMouseDown (const MouseEvent& e)
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr) return false;
        // (user 2026-11-13 02:06) Shift + click in Word Stretch (Cmd+F): a stretch marker exactly where clicked - no
        // pulling to a transient, no neighbour anchors, not pulled onto the grid; drag it on from there if wanted.
        // Without Shift: as before (the word's transient, pulled onto the grid on a click)
        if (e.mods.isShiftDown())
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Stretch marker");
            rememberWarp();
            StretchMarkers::enable (*w);
            const int idx = StretchMarkers::insertAt (*w, xToContent (*w, e.position.x));
            auto& wtm0 = w->getWarpTimeManager();
            if (idx <= 0 || idx >= wtm0.getMarkers().size() - 1) return false;
            StretchMarkers::pin (*w, wtm0.getMarkers()[idx]->sourceTime.inSeconds());   // kept, though it stretches nothing yet
            warpDrag = idx; mode = Mode::warp; flexCreated = false; flexHoverX = -1.0f;
            warpDragStart = markerTimelineSec (idx);
            repaint();
            return true;
        }
        auto click = flexSnap (*w, xToContent (*w, e.position.x));
        project.getEdit().getUndoManager().beginNewTransaction ("Stretch marker");
        rememberWarp();
        StretchMarkers::enable (*w);
        // one grid step (at least 1/4 note) around the word: the words outside it stay put (with "hold the neighbours")
        double gapSec = 0.25;
        {
            auto& ts = project.getEdit().tempoSequence;
            auto at = w->getPosition().getStart().inSeconds() + click / Tools::fileRate (*w) - w->getPosition().getOffset().inSeconds();
            auto b = ts.toBeats (te::TimePosition::fromSeconds (at)).inBeats();
            gapSec = ts.toTime (te::BeatPosition::fromBeats (b + ArrangeView::stepAt (ts, b, jmax (1.0, view.gridBeats)))).inSeconds() - at;
            gapSec *= Tools::fileRate (*w);
        }
        auto idx = StretchMarkers::flexInsert (*w, click, flexTransients (*w), gapSec);
        auto& wtm = w->getWarpTimeManager();
        if (idx <= 0 || idx >= wtm.getMarkers().size() - 1) return false;
        warpDrag = idx;
        mode = Mode::warp;
        flexCreated = true;
        flexHoverX = -1.0f;
        warpDragStart = markerTimelineSec (idx);        // the marker moves with the mouse from where it is
        repaint();
        return true;
    }

    // a click (no drag) on a word in Word Stretch: that word goes onto the nearest grid line at once
    void flexPullToGrid()
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr || ! isPositiveAndBelow (warpDrag, w->getWarpTimeManager().getMarkers().size())) return;
        auto& ts = project.getEdit().tempoSequence;
        auto at = markerTimelineSec (warpDrag);
        auto b = ts.toBeats (te::TimePosition::fromSeconds (at)).inBeats();
        auto grid = ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, b))).inSeconds();
        auto& wtm = w->getWarpTimeManager();
        auto& ms = wtm.getMarkers();
        auto c = (grid - w->getPosition().getStart().inSeconds() + w->getPosition().getOffset().inSeconds()) * Tools::fileRate (*w);
        if (warpDrag > 0) c = jmax (c, ms[warpDrag - 1]->warpTime.inSeconds() + 0.005);
        if (warpDrag + 1 < ms.size()) c = jmin (c, ms[warpDrag + 1]->warpTime.inSeconds() - 0.005);
        wtm.moveMarker (warpDrag, te::TimePosition::fromSeconds (c));
        repaint();
    }

    // the Clip FX chip in the clip's top right corner: lit with the number of plugins, faint when there are none
    void paintFxChip (Graphics& g, Colour col)
    {
        fxChip = {};
        auto ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        if (ac == nullptr || ac->getPluginList() == nullptr || getWidth() < 70 || getHeight() < 34) return;
        auto n = ac->getPluginList()->size();
        bool over = isMouseOver (false) && fxChip.contains (getMouseXYRelative().toFloat());
        if (n == 0 && ! isMouseOver (false)) return;            // empty: only shows when the mouse is on the clip
        auto big = getHeight() >= 60;
        auto text = n > 0 ? "FX " + String (n) : String ("+ FX");
        auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (big ? 11.0f : 9.5f), Font::bold), text) + (big ? 16.0f : 12.0f);
        fxChip = Rectangle<float> ((float) getWidth() - w - 5.0f, titleHeight() + 4.0f, w, big ? 20.0f : 15.0f);
        if (n > 0)
        {
            g.setColour (Colour (0xff141414).withAlpha (0.85f)); g.fillRoundedRectangle (fxChip, 5.0f);
            g.setColour (col.brighter (0.4f)); g.drawRoundedRectangle (fxChip.reduced (0.5f), 5.0f, 1.2f);
            g.setColour (Colours::white);
        }
        else
        {
            g.setColour (Colours::black.withAlpha (over ? 0.55f : 0.35f)); g.fillRoundedRectangle (fxChip, 5.0f);
            g.setColour (Colours::white.withAlpha (0.8f));
        }
        g.setFont (FontOptions (UI::fs (big ? 11.0f : 9.5f), Font::bold));
        g.drawText (text, fxChip, Justification::centred);
    }

    void showFxChipMenu()
    {
        auto ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        if (ac == nullptr || ac->getPluginList() == nullptr) return;
        te::Clip::Ptr keep (clip);
        if (ac->getPluginList()->size() == 0) { if (onAddClipFx) onAddClipFx (*keep); return; }
        PopupMenu fx;
        fx.addSectionHeader ("CLIP FX (this clip only)");
        for (auto p : ac->getPluginList()->getPlugins())
        {
            te::Plugin::Ptr pl (p);
            PopupMenu one;
            one.addItem ("Open", [pl] { pl->showWindowExplicitly(); });
            one.addItem ("Bypass", true, ! pl->isEnabled(), [this, pl] { pl->setEnabled (! pl->isEnabled()); repaint(); });
            one.addItem ("Remove", [this, pl] { pl->deleteFromParent(); repaint(); });
            fx.addSubMenu (p->getName() + (p->isEnabled() ? String() : String ("  (bypassed)")), one);
        }
        fx.addSeparator();
        fx.addItem (String (juce::CharPointer_UTF8 ("Add Plug-in to This Clip\xe2\x80\xa6")), [this, keep] { if (onAddClipFx) onAddClipFx (*keep); });
        fx.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (fxChip.toNearestInt())));
    }

    int warpMarkerAt (Point<float> p) const
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr || ! w->getWarpTime()) return -1;
        auto& ms = w->getWarpTimeManager().getMarkers();
        // the whole height of the clip, the line and a wider catch around the grip in the middle; the nearest one wins
        const float th = titleHeight(), bodyH = (float) getHeight() - th, midY = th + bodyH * 0.5f;
        int best = -1; float bd = 1.0e9f;
        for (int i = 1; i < ms.size() - 1; ++i)          // the two end markers stay put
        {
            const float d = std::abs (warpMarkerX (*w, *ms[i]) - p.x);
            const float reach = std::abs (p.y - midY) < 16.0f ? 9.0f : 6.0f;
            if (d < reach && d < bd) { bd = d; best = i; }
        }
        return best;
    }

    void removeWarpMarker (int idx)
    {
        if (auto w = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Remove warp marker");
            StretchMarkers::remove (*w, idx);        // its helper anchors go too
            repaint();
        }
    }

    void paintWarpMarkers (Graphics& g)
    {
        auto w = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (w == nullptr) return;
        auto th = titleHeight();
        const float bodyH = (float) getHeight() - th;
        const bool flex = flexView() && ! w->getIsReversed();
        // Word Stretch: transients as small ticks at the bottom, the hover line where a click would put a marker
        if (flex && getHeight() >= 24)
        {
            g.setColour (Colours::white.withAlpha (0.28f));
            for (auto h : flexTransients (*w))
            {
                auto x = contentToX (*w, h);
                if (x < 0 || x > (float) getWidth()) continue;
                g.fillRect (x - 0.5f, (float) getHeight() - 6.0f, 1.0f, 5.0f);
            }
            if (flexHoverX >= 0.0f && mode == Mode::none)
            {
                g.setColour (Colours::white.withAlpha (0.55f));
                const float dash[] = { 3.0f, 3.0f };
                g.drawDashedLine (Line<float> (flexHoverX, th + 1.0f, flexHoverX, (float) getHeight() - 1.0f), dash, 2, 1.0f);
            }
        }
        if (! w->getWarpTime()) return;
        auto& ms = w->getWarpTimeManager().getMarkers();
        // the parts that are stretched: squeezed (plays faster) red-pink, widened (slower) cyan-blue; a 3 px strip along the bottom
        // in the same colour (0.1.117, design/stretch_markers_v1.png)
        for (int i = 0; i + 1 < ms.size(); ++i)
        {
            auto srcLen = (ms[i + 1]->sourceTime - ms[i]->sourceTime).inSeconds();
            auto dstLen = (ms[i + 1]->warpTime - ms[i]->warpTime).inSeconds();
            if (srcLen <= 0.0001 || dstLen <= 0.0001) continue;
            auto ratio = srcLen / dstLen;
            if (std::abs (ratio - 1.0) < 0.005) continue;
            auto x1 = jmax (0.0f, warpMarkerX (*w, *ms[i])), x2 = jmin ((float) getWidth(), warpMarkerX (*w, *ms[i + 1]));
            if (x2 <= x1) continue;
            auto amount = (float) jlimit (0.06, 0.22, std::abs (std::log2 (ratio)) * 0.5);
            const auto rc = ratio > 1.0 ? Colour (0xffff3d5a) : Colour (0xff22b8ff);
            g.setColour (rc.withAlpha (amount * 0.55f));
            g.fillRect (x1, th, x2 - x1, bodyH);
            g.setColour (rc.withAlpha (0.95f));
            g.fillRect (x1, (float) getHeight() - 3.0f, x2 - x1, 3.0f);
        }
        // while dragging a marker: "Stretch marker: 1.46x / 0.80x", where it is, and which part of the file it holds
        if (mode == Mode::warp && isPositiveAndBelow (warpDrag, ms.size()))
        {
            auto rate = [&] (int a, int b)
            {
                if (a < 0 || b >= ms.size()) return 1.0;
                auto sl = (ms[b]->sourceTime - ms[a]->sourceTime).inSeconds(), dl = (ms[b]->warpTime - ms[a]->warpTime).inSeconds();
                return dl > 1.0e-6 ? sl / dl : 1.0;
            };
            auto& ts = project.getEdit().tempoSequence;
            auto at = markerTimelineSec (warpDrag);
            auto bb = ts.toBarsAndBeats (te::TimePosition::fromSeconds (at));
            auto bars = String (bb.bars + 1) + "." + String (bb.getWholeBeats() + 1) + "." + String (roundToInt (bb.getFractionalBeats().inBeats() * 100.0)).paddedLeft ('0', 2);
            StringArray lines { "Stretch: " + String (rate (warpDrag - 1, warpDrag), 2) + "x | " + String (rate (warpDrag, warpDrag + 1), 2) + "x",
                                "Position: " + bars + " / " + String (at, 3) + " s" };
            auto x = warpMarkerX (*w, *ms[warpDrag]);
            auto box = Rectangle<float> (x + 8.0f, th + 4.0f, 168.0f, 31.0f);
            if (box.getRight() > getWidth()) box.setX (x - 176.0f);
            g.setColour (Colour (0xf0202226)); g.fillRoundedRectangle (box, 4.0f);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.0f)));
            for (int i = 0; i < lines.size(); ++i) g.drawText (lines[i], box.reduced (6.0f, 3.0f).withHeight (13.0f).translated (0.0f, 13.0f * (float) i), Justification::centredLeft);
        }
        // the markers (0.1.117): a thin line over the whole waveform, a small arrow at the top and the bottom, and a grip in the
        // MIDDLE of the clip (the user: the marker is held from the middle, not from the top or the bottom); moved = white, anchor = dim
        auto hoverIdx = isMouseOver (false) ? warpMarkerAt (getMouseXYRelative().toFloat()) : -1;
        for (int i = 1; i < ms.size() - 1; ++i)
        {
            auto x = warpMarkerX (*w, *ms[i]);
            if (x < -4 || x > (float) getWidth() + 4) continue;
            bool moved = std::abs (ms[i]->warpTime.inSeconds() - ms[i]->sourceTime.inSeconds()) > 0.001;
            bool hot = i == warpDrag || i == hoverIdx;
            // a helper that only keeps the neighbouring words in place is not shown (one marker per moved word)
            if (! moved && ! hot) continue;
            const auto col = hot ? Colours::white : (moved ? Colours::white.withAlpha (0.96f) : Colours::white.withAlpha (0.55f));
            const float lw = hot ? 2.0f : 1.0f, xl = std::floor (x) + 0.5f;
            // a dark edge so the line shows on any clip colour
            g.setColour (Colours::black.withAlpha (0.45f));
            g.fillRect (xl - lw * 0.5f - 1.0f, th, lw + 2.0f, bodyH);
            g.setColour (col);
            g.fillRect (xl - lw * 0.5f, th, lw, bodyH);
            auto arrow = [&] (float y, float dir)      // dir +1: hangs from y (points down), -1: stands on y (points up)
            {
                Path a; a.addTriangle (xl - 4.5f, y, xl + 4.5f, y, xl, y + 7.0f * dir);
                g.setColour (Colours::black.withAlpha (0.6f)); g.strokePath (a, PathStrokeType (2.6f, PathStrokeType::curved));
                g.setColour (col); g.fillPath (a);
            };
            if (bodyH >= 30.0f) { arrow (th, 1.0f); arrow ((float) getHeight(), -1.0f); }
            // the grip in the middle: a pill with two grooves; it is the thing to take hold of (the whole line works too)
            const float gh = jlimit (14.0f, 26.0f, bodyH * 0.34f), gw = hot ? 14.0f : 12.0f;
            auto grip = Rectangle<float> (xl - gw * 0.5f, th + (bodyH - gh) * 0.5f, gw, gh);
            if (hot) { g.setColour (Colours::white.withAlpha (0.22f)); g.fillRoundedRectangle (grip.expanded (3.0f), gw * 0.5f + 3.0f); }
            g.setColour (Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (grip.expanded (1.0f), gw * 0.5f + 1.0f);
            g.setColour (col); g.fillRoundedRectangle (grip, gw * 0.5f);
            g.setColour (Colours::black.withAlpha (0.45f));
            g.fillRect (xl - 2.5f, grip.getCentreY() - 4.0f, 1.0f, 8.0f); g.fillRect (xl + 1.5f, grip.getCentreY() - 4.0f, 1.0f, 8.0f);
        }
        // stretch amount of every segment, e.g. 1.06x (shown when it isn't 1.00x)
        g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        for (int i = 0; i + 1 < ms.size(); ++i)
        {
            auto srcLen = (ms[i + 1]->sourceTime - ms[i]->sourceTime).inSeconds();
            auto dstLen = (ms[i + 1]->warpTime - ms[i]->warpTime).inSeconds();
            if (srcLen <= 0.0001 || dstLen <= 0.0001) continue;
            auto ratio = srcLen / dstLen;                 // playback rate: > 1 = faster
            auto x1 = warpMarkerX (*w, *ms[i]), x2 = warpMarkerX (*w, *ms[i + 1]);
            if (x2 - x1 < 44.0f || x2 < 0 || x1 > getWidth()) continue;
            if (bodyH < 30.0f) continue;
            auto r = Rectangle<float> (x1, th + 5.0f, x2 - x1, 15.0f);
            g.setColour (Colours::black.withAlpha (0.5f));
            g.fillRoundedRectangle (r.withSizeKeepingCentre (38.0f, 15.0f), 7.5f);
            g.setColour (std::abs (ratio - 1.0) < 0.005 ? Colours::white.withAlpha (0.8f) : (ratio > 1.0 ? Colour (0xffff8aa0) : Colour (0xff7fd6ff)));
            g.drawText (String (ratio, 2) + "x", r, Justification::centred);
        }
    }
    enum class Zone { grab, select, trimStart, trimEnd, fadeIn, fadeOut, xfadeStart, xfadeEnd, stretchEnd, stretchStart } hoverZone = Zone::grab;
    double stretchStartOffset = 0.0;
    double stretchStartSpeed = 1.0, stretchRatio = 1.0;
    std::vector<std::pair<double, double>> stretchNotes;   // MIDI: original start / length in beats
    std::pair<double, double> stretchLoop;                 // ... and its loop's start / length (0: no loop)
    te::Clip::Ptr neighbour;
    te::ClipPosition neighbourStart;
    bool xfadeAtEnd = false;

    static constexpr float narrowClip = 24.0f;
    float titleHeight() const { return jmin (15.0f, (getHeight() - 1.0f) * 0.3f); }

    Zone zoneAt (Point<float> p) const
    {
        const float w = (float) getWidth(), h = (float) getHeight();
        // (2026-12-23, found by tools/screencheck) the ends never take more than half of a clip: on one narrower than 14 px every drag was
        // a trim - a group of small hits could not be moved, it was stretched out instead. Under 12 px a drag always moves
        const float edge = w < 12.0f ? 0.0f : jmin (7.0f, w * 0.25f), altEdge = w < 12.0f ? w * 0.5f : jmin (10.0f, w * 0.5f);
        auto mods = MouseActions::resolve (mousePlace (p), ModifierKeys::getCurrentModifiers()).mods;
        // ⌥ at the clip end: change its speed (time-stretch) by dragging
        if (mods.isAltDown() && ! mods.isCommandDown() && p.x > w - altEdge) return Zone::stretchEnd;
        if (mods.isAltDown() && ! mods.isCommandDown() && p.x < altEdge && dynamic_cast<te::AudioClipBase*> (clip.get()) != nullptr) return Zone::stretchStart;
        if (! smartToolOn())
            return p.x > w - edge ? Zone::trimEnd : p.x < edge ? Zone::trimStart : Zone::grab;
        auto ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        if (ac != nullptr && w > 40.0f && p.y > h * 0.72f)
        {
            if (p.x < edge * 1.6f && neighbourAt (false) != nullptr) return Zone::xfadeStart;
            if (p.x > w - edge * 1.6f && neighbourAt (true) != nullptr) return Zone::xfadeEnd;
        }
        // upper half, at the ends: fades
        if (ac != nullptr && w > 30.0f && p.y < h * 0.5f)
        {
            auto fi = (float) (ac->getFadeIn().inSeconds() * view.pxPerSec);
            auto fo = (float) (ac->getFadeOut().inSeconds() * view.pxPerSec);
            if (p.x < jmax (20.0f, fi + 6.0f) && p.x < w * 0.5f) return Zone::fadeIn;
            if (p.x > w - jmax (20.0f, fo + 6.0f) && p.x >= w * 0.5f) return Zone::fadeOut;
        }
        // lower half, at the ends: trim. (2026-12-26, ideas-B) a clip only a few px wide (the whole song in view): a drag that begins at its end is a time range,
        // it was cut down to nothing. Its middle moves it as before
        if (w < narrowClip && (p.x > w - edge || p.x < edge)) return Zone::select;
        if (p.x > w - edge) return Zone::trimEnd;
        if (p.x < edge) return Zone::trimStart;
        // a thin band under the name: a time range inside the clip; the rest of the clip moves it (moving is the
        // usual job, so it gets most of the clip)
        if (h > 44.0f && w > 40.0f && p.y > titleHeight() && p.y < titleHeight() + jmin (14.0f, h * 0.2f)) return Zone::select;
        return Zone::grab;
    }

    // the clip that touches (or overlaps) this one's start / end on the same track
    te::Clip* neighbourAt (bool atEnd) const
    {
        auto ct = dynamic_cast<te::ClipTrack*> (clip->getTrack());
        if (ct == nullptr) return nullptr;
        auto pos = clip->getPosition();
        auto s0 = pos.getStart().inSeconds(), e0 = pos.getEnd().inSeconds();
        auto tol = 6.0 / view.pxPerSec;
        for (auto c : ct->getClips())
        {
            if (c == clip.get() || dynamic_cast<te::AudioClipBase*> (c) == nullptr) continue;
            auto cs = c->getPosition().getStart().inSeconds(), ce = c->getPosition().getEnd().inSeconds();
            if (atEnd && cs > s0 && cs < e0 + tol && ce > e0) return c;
            if (! atEnd && ce < e0 && ce > s0 - tol && cs < s0) return c;
        }
        return nullptr;
    }

    // Crossfade over the cut: the left clip runs on, the right one starts earlier, both fade.
    // right-click on a fade or a crossfade: its curve, length and behaviour
    void showFadeMenu (Zone z)
    {
        auto ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        if (ac == nullptr) return;
        te::Clip::Ptr keep (clip);
        auto& um = project.getEdit().getUndoManager();
        bool isX = z == Zone::xfadeStart || z == Zone::xfadeEnd;
        bool isIn = z == Zone::fadeIn || z == Zone::xfadeStart;
        te::Clip::Ptr other = isX ? neighbourAt (z == Zone::xfadeEnd) : nullptr;
        if (isX && other == nullptr) isX = false;
        // for a crossfade: the clip that fades out (left) and the one that fades in (right)
        auto left  = isX ? dynamic_cast<te::AudioClipBase*> (z == Zone::xfadeEnd ? clip.get() : other.get()) : nullptr;
        auto right = isX ? dynamic_cast<te::AudioClipBase*> (z == Zone::xfadeEnd ? other.get() : clip.get()) : nullptr;
        te::Clip::Ptr keepO (other);

        auto curType = isX ? (left != nullptr ? left->getFadeOutType() : te::AudioFadeCurve::convex)
                           : (isIn ? ac->getFadeInType() : ac->getFadeOutType());
        auto setType = [this, keep, keepO, ac, left, right, isX, isIn, &um] (te::AudioFadeCurve::Type tIn, te::AudioFadeCurve::Type tOut)
        {
            um.beginNewTransaction ("Fade curve");
            if (isX) { if (left) left->setFadeOutType (tOut); if (right) right->setFadeInType (tIn); }
            else eachFadeClip (*ac, [isIn, tIn, tOut] (te::AudioClipBase& x) { if (isIn) x.setFadeInType (tIn); else x.setFadeOutType (tOut); });
            if (auto* lane = getParentComponent()) lane->repaint();
        };
        PopupMenu m;
        m.addSectionHeader (isX ? "CROSSFADE" : (isIn ? "FADE IN" : "FADE OUT"));
        if (isX)
        {
            m.addItem ("Equal Power (smooth, for music)", true, curType == te::AudioFadeCurve::convex, [setType] { setType (te::AudioFadeCurve::convex, te::AudioFadeCurve::convex); });
            m.addItem ("Equal Gain (linear, for the same sound)", true, curType == te::AudioFadeCurve::linear, [setType] { setType (te::AudioFadeCurve::linear, te::AudioFadeCurve::linear); });
            m.addItem ("S-curve", true, curType == te::AudioFadeCurve::sCurve, [setType] { setType (te::AudioFadeCurve::sCurve, te::AudioFadeCurve::sCurve); });
            m.addItem ("Slow start (concave: a dip in the middle)", true, curType == te::AudioFadeCurve::concave, [setType] { setType (te::AudioFadeCurve::concave, te::AudioFadeCurve::concave); });
        }
        else
        {
            auto add = [&] (const String& n, te::AudioFadeCurve::Type t) { m.addItem (n, true, curType == t, [setType, t] { setType (t, t); }); };
            add ("Linear", te::AudioFadeCurve::linear);
            add ("Fast start (convex)", te::AudioFadeCurve::convex);        // (2026-12-26, arrange-13: the two names stood the wrong way round)
            add ("Slow start (concave)", te::AudioFadeCurve::concave);
            add ("S-curve", te::AudioFadeCurve::sCurve);
        }
        m.addSeparator();
        PopupMenu len;
        auto& ts = project.getEdit().tempoSequence;
        auto beatSec = 60.0 / jmax (1.0, ts.getTempoAt (clip->getPosition().getStart()).getBpm());
        struct L { String name; double sec; };
        const auto bar1 = ArrangeView::barOf (ts, ts.toBeats (clip->getPosition().getStart()).inBeats()), bar2 = ArrangeView::barOf (ts, bar1.end);      // (2026-12-26, c3-13: the bars of the time signature)
        auto secAt = [&ts] (double b) { return ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds(); };
        std::vector<L> lens { { "5 ms", 0.005 }, { "10 ms", 0.01 }, { "25 ms", 0.025 }, { "50 ms", 0.05 }, { "100 ms", 0.1 },
                              { "250 ms", 0.25 }, { "500 ms", 0.5 }, { "1 beat", beatSec }, { "1 bar", secAt (bar1.end) - secAt (bar1.start) }, { "2 bars", secAt (bar2.end) - secAt (bar1.start) } };
        auto curLen = isX ? (right ? right->getFadeIn().inSeconds() : 0.0) : (isIn ? ac->getFadeIn().inSeconds() : ac->getFadeOut().inSeconds());
        for (auto& l : lens)
        {
            auto sec = l.sec;
            len.addItem (l.name, true, std::abs (curLen - sec) < 0.0005, [this, keep, keepO, ac, isX, isIn, sec, other, &um, z]
            {
                um.beginNewTransaction ("Fade length");
                if (isX)
                {
                    xfadeAtEnd = z == Zone::xfadeEnd;
                    neighbour = other;
                    startPos = clip->getPosition();
                    neighbourStart = other->getPosition();
                    applyCrossfade (sec);
                    neighbour = nullptr;
                }
                else
                {
                    eachFadeClip (*ac, [isIn, sec] (te::AudioClipBase& x)
                    {
                        const double clipLen = x.getPosition().getLength().inSeconds();
                        if (isIn) x.setFadeIn (te::TimeDuration::fromSeconds (jmax (0.0, jmin (sec, clipLen - x.getFadeOut().inSeconds()))));
                        else      x.setFadeOut (te::TimeDuration::fromSeconds (jmax (0.0, jmin (sec, clipLen - x.getFadeIn().inSeconds()))));
                    });
                }
                if (auto* lane = getParentComponent()) lane->repaint();
            });
        }
        m.addSubMenu ("Length", len);
        if (! isX)
        {
            auto beh = isIn ? ac->getFadeInBehaviour() : ac->getFadeOutBehaviour();
            m.addItem (isIn ? "Tape start (speed-up instead of volume)" : "Tape stop (slow-down instead of volume)", true, beh == te::AudioClipBase::speedRamp,
                       [this, keep, ac, isIn, beh, &um]
            {
                um.beginNewTransaction ("Fade behaviour");
                auto nb = beh == te::AudioClipBase::speedRamp ? te::AudioClipBase::gainFade : te::AudioClipBase::speedRamp;
                eachFadeClip (*ac, [isIn, nb] (te::AudioClipBase& x) { if (isIn) x.setFadeInBehaviour (nb); else x.setFadeOutBehaviour (nb); });
            });
        }
        m.addSeparator();
        m.addItem (isX ? "Remove crossfade" : "Remove fade", [this, keep, keepO, ac, left, right, isX, isIn, &um]
        {
            um.beginNewTransaction ("Remove fade");
            if (isX)
            {
                if (left) left->setFadeOut ({});
                if (right) right->setFadeIn ({});
                if (left != nullptr && right != nullptr)       // (2026-12-24) the overlap goes too: both sides sounded at full level there
                {
                    const auto a = right->getPosition().getStart(), b = left->getPosition().getEnd();
                    if (b > a && b < right->getPosition().getEnd() && a > left->getPosition().getStart())
                    {
                        const auto cut = a + (b - a) / 2.0;
                        left->setEnd (cut, true); right->setStart (cut, true, false);
                    }
                }
            }
            else eachFadeClip (*ac, [isIn] (te::AudioClipBase& x) { if (isIn) x.setFadeIn ({}); else x.setFadeOut ({}); });
            if (auto* lane = getParentComponent()) lane->repaint();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    // (user 2026-12-28) a fade made on one of several selected clips goes to all of them (it changed only the clip under the mouse)
    template <typename Fn> void eachFadeClip (te::AudioClipBase& mine, Fn&& fn)
    {
        fn (mine);
        if (! project.getSelection().isSelected (&mine)) return;
        bool others = false;
        for (auto c : project.getSelection().getItemsOfType<te::Clip>())
            if (auto* o = dynamic_cast<te::AudioClipBase*> (c); o != nullptr && o != &mine) { fn (*o); others = true; }
        if (others)
            if (auto* lane = getParentComponent())
                if (auto* lanes = lane->getParentComponent()) for (auto* sib : lanes->getChildren()) sib->repaint();
    }

    void applyCrossfade (double length)
    {
        auto left  = dynamic_cast<te::AudioClipBase*> (xfadeAtEnd ? clip.get() : neighbour.get());
        auto right = dynamic_cast<te::AudioClipBase*> (xfadeAtEnd ? neighbour.get() : clip.get());
        if (left == nullptr || right == nullptr) return;
        crossfade (*left, *right, xfadeAtEnd ? startPos : neighbourStart, xfadeAtEnd ? neighbourStart : startPos, length);
    }

public:
    // left and right clips meet (or overlap); lp / rp = their positions when the drag started
    static void crossfade (te::AudioClipBase& leftClip, te::AudioClipBase& rightClip, te::ClipPosition lp, te::ClipPosition rp, double length)
    {
        auto left = &leftClip, right = &rightClip;
        // an existing overlap is folded back to the cut first
        auto half0 = jmax (0.0, (lp.getEnd().inSeconds() - rp.getStart().inSeconds()) * 0.5);
        auto cut = rp.getStart().inSeconds() + half0;
        const double gap = jmax (0.0, rp.getStart().inSeconds() - lp.getEnd().inSeconds());      // (2026-12-26, c3-8) a small pause between them is closed first
        auto leftLen = lp.getLength().inSeconds() - half0;
        auto rightLen = rp.getLength().inSeconds() - half0;
        auto want = jmin (length, jmin (leftLen, rightLen) * 0.9);
        auto speed = Tools::fileRate (*left);
        auto leftRoom  = jmax (0.0, left->getSourceLength().inSeconds() / speed - lp.getOffset().inSeconds() - leftLen) - gap;   // audio after the left clip's end (past the pause; < 0: the pause is longer)
        auto rightRoom = jmax (0.0, rp.getOffset().inSeconds() + half0);                                                   // audio before the right clip's start
        // each side runs over the cut as far as it has audio; what one side lacks the other gives
        // (two separate files placed end to end: only the left one can run on, and that is enough)
        auto a = jmin (leftRoom, want * 0.5), b = jmin (rightRoom, want * 0.5);
        if (a < want * 0.5) b = jmin (rightRoom, want - a);
        if (b < want * 0.5) a = jmin (leftRoom, want - b);
        if (gap > 0.0 && a + b <= 0.002) { a = -gap; b = 0.0; }        // (they cannot meet: both stay where they are)
        left->setLength (te::TimeDuration::fromSeconds (leftLen + gap + a), true);
        right->setStart (te::TimePosition::fromSeconds (cut - b), true, false);
        auto overlap = a + b;
        // no spare audio on either side: short fades at the joint still remove the click
        auto fade = overlap > 0.002 ? overlap : jmin (want * 0.5, 0.02);
        left->setFadeOut (te::TimeDuration::fromSeconds (fade));
        right->setFadeIn (te::TimeDuration::fromSeconds (fade));
    }
private:

    void paintFades (Graphics& g)
    {
        auto ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        if (ac == nullptr) return;
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        auto fi = (float) (ac->getFadeIn().inSeconds() * view.pxPerSec);
        auto fo = (float) (ac->getFadeOut().inSeconds() * view.pxPerSec);
        auto draw = [&] (float x0, float x1, bool in)
        {
            if (x1 - x0 < 1.0f) return;
            Path shade, line;
            const int steps = 24;
            for (int i = 0; i <= steps; ++i)
            {
                auto t = (float) i / steps;
                auto gain = te::AudioFadeCurve::alphaToGainForType (in ? ac->getFadeInType() : ac->getFadeOutType(), in ? t : 1.0f - t);
                auto pt = Point<float> (x0 + (x1 - x0) * t, r.getBottom() - r.getHeight() * gain);
                if (i == 0) line.startNewSubPath (pt); else line.lineTo (pt);
            }
            shade = line;
            shade.lineTo (in ? x1 : x1, r.getY()); shade.lineTo (x0, r.getY()); shade.closeSubPath();
            g.setColour (Colours::black.withAlpha (0.28f)); g.fillPath (shade);
            g.setColour (Colours::white.withAlpha (0.75f)); g.strokePath (line, PathStrokeType (1.2f));
        };
        draw (r.getX(), r.getX() + fi, true);
        draw (r.getRight() - fo, r.getRight(), false);

        if (! smartToolOn()) return;
        auto handle = [&] (float x)
        {
            g.setColour (Colours::white); g.fillRect (Rectangle<float> (5.0f, 5.0f).withCentre ({ x, r.getY() + 3.0f }));
            g.setColour (Colours::black.withAlpha (0.6f)); g.drawRect (Rectangle<float> (5.0f, 5.0f).withCentre ({ x, r.getY() + 3.0f }), 1.0f);
        };
        if (hoverZone == Zone::fadeIn  || fi > 0.5f) handle (jlimit (r.getX() + 3.0f, r.getRight() - 3.0f, r.getX() + fi));
        if (hoverZone == Zone::fadeOut || fo > 0.5f) handle (jlimit (r.getX() + 3.0f, r.getRight() - 3.0f, r.getRight() - fo));
        if (hoverZone == Zone::xfadeStart || hoverZone == Zone::xfadeEnd)
        {
            auto x = hoverZone == Zone::xfadeStart ? r.getX() : r.getRight();
            Path p; p.addTriangle (x - 6.0f, r.getBottom(), x + 6.0f, r.getBottom(), x, r.getBottom() - 9.0f);
            g.setColour (Colours::white.withAlpha (0.9f)); g.fillPath (p);
        }
    }
    bool slipping = false, altCutPending = false;
    int maSpecial = 0;          // (307) a new mouse action for this click / drag (MouseActions::Special)
    String maPlace;
    int envDrag = -1;

    //==============================================================================
    // Take envelopes
    Rectangle<float> envArea() const
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        r.removeFromTop (jmin (15.0f, r.getHeight() * 0.3f));
        return r.reduced (2.0f, 4.0f);
    }

    double xToContentBeat (float x) const
    {
        auto t = clip->getPosition().getStart().inSeconds() + x / view.pxPerSec;
        return clip->getContentBeatAtTime (te::TimePosition::fromSeconds (t)).inBeats();
    }

    float contentBeatToX (double b) const
    {
        auto t = clip->getTimeOfContentBeat (te::BeatPosition::fromBeats (b)).inSeconds();
        return (float) ((t - clip->getPosition().getStart().inSeconds()) * view.pxPerSec);
    }

    float valueToY (float v, Range<float> lim) const
    {
        auto a = envArea();
        auto n = (v - lim.getStart()) / jmax (0.0001f, lim.getLength());
        return a.getBottom() - jlimit (0.0f, 1.0f, n) * a.getHeight();
    }

    float yToValue (float y, Range<float> lim) const
    {
        auto a = envArea();
        auto n = jlimit (0.0f, 1.0f, (a.getBottom() - y) / a.getHeight());
        return lim.getStart() + n * lim.getLength();
    }

    int envPointAt (te::AutomationCurve& curve, Point<float> p, Range<float> lim) const
    {
        for (int i = curve.getNumPoints(); --i >= 0;)
        {
            Point<float> pt (contentBeatToX (te::toUnderlying (curve.getPointPosition (i))), valueToY (curve.getPointValue (i), lim));
            if (pt.getDistanceFrom (p) < 7.0f) return i;
        }
        return -1;
    }

    void paintTakeEnvelope (Graphics& g)
    {
        auto kind = Take::shown (*clip);
        if (kind == Take::Kind::none) return;
        auto m = Take::modifierFor (*clip, kind, false);
        auto a = envArea();
        auto col = kind == Take::Kind::vol ? Colour (0xff6fe36f) : kind == Take::Kind::pan ? UI::vivid (Colour (0xffff5ad2)) : Colour (0xff6fc8e3);
        g.setColour (Colours::black.withAlpha (0.18f));
        g.fillRect (a);
        g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        g.setColour (col);
        g.drawText (Take::nameOf (kind), a.reduced (4.0f, 1.0f).toNearestInt(), Justification::topRight);

        if (m == nullptr || m->getCurve (Take::typeOf (kind)).curve.getNumPoints() == 0)
        {
            auto y = a.getBottom() - Take::neutral (kind) * a.getHeight();
            g.setColour (col.withAlpha (0.6f));
            g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
            return;
        }
        auto info = m->getCurve (Take::typeOf (kind));
        auto& curve = info.curve;
        Path p;
        bool started = false;
        auto vis = g.getClipBounds().toFloat();                    // (only what is on screen: see the waveform)
        for (float x = jmax (a.getX(), vis.getX() - 4.0f); x <= jmin (a.getRight(), vis.getRight() + 4.0f); x += 2.0f)
        {
            auto b = te::BeatPosition::fromBeats (xToContentBeat (x));
            auto v = curve.getValueAt (te::EditPosition (b), kind == Take::Kind::vol ? 1.0f : 0.0f);
            auto y = valueToY (v, info.limits);
            if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
        }
        g.setColour (col);
        g.strokePath (p, PathStrokeType (1.6f));
        for (int i = 0; i < curve.getNumPoints(); ++i)
        {
            auto x = contentBeatToX (te::toUnderlying (curve.getPointPosition (i)));
            auto y = valueToY (curve.getPointValue (i), info.limits);
            g.setColour (i == envDrag ? Colours::white : col);
            g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
        }
    }

    bool envelopeMouseDown (const MouseEvent& e)
    {
        auto kind = Take::shown (*clip);
        auto& um = project.getEdit().getUndoManager();
        auto m = Take::modifierFor (*clip, kind, false);
        auto lim = m ? m->getCurve (Take::typeOf (kind)).limits : Range<float>();
        if (m != nullptr)
        {
            auto& curve = m->getCurve (Take::typeOf (kind)).curve;
            auto hit = envPointAt (curve, e.position, lim);
            if (hit >= 0)
            {
                um.beginNewTransaction ("Take envelope");
                if (e.mods.isAltDown()) { curve.removePoint (hit, &um); repaint(); envDrag = -1; return true; }
                envDrag = hit;
                return true;
            }
        }
        // click near the line adds a point; elsewhere the clip moves as usual
        auto lineY = [&]
        {
            if (m == nullptr || m->getCurve (Take::typeOf (kind)).curve.getNumPoints() == 0)
                return envArea().getBottom() - Take::neutral (kind) * envArea().getHeight();
            auto info = m->getCurve (Take::typeOf (kind));
            auto v = info.curve.getValueAt (te::EditPosition (te::BeatPosition::fromBeats (xToContentBeat ((float) e.x))), kind == Take::Kind::vol ? 1.0f : 0.0f);
            return valueToY (v, info.limits);
        }();
        if (std::abs (lineY - e.position.y) > 6.0f) return false;

        um.beginNewTransaction ("Take envelope");
        m = Take::modifierFor (*clip, kind, true);
        if (m == nullptr) return false;
        auto info = m->getCurve (Take::typeOf (kind));
        auto b = te::BeatPosition::fromBeats (jmax (0.0, xToContentBeat ((float) e.x)));
        envDrag = info.curve.addPoint (te::EditPosition (b), yToValue (e.position.y, info.limits), 0.0f, &um);
        repaint();
        return true;
    }

    void envelopeDrag (const MouseEvent& e)
    {
        if (envDrag < 0 || ! reallyDragged (e)) return;       // (2026-12-26, control-13)
        auto kind = Take::shown (*clip);
        if (auto m = Take::modifierFor (*clip, kind, false))
        {
            auto info = m->getCurve (Take::typeOf (kind));
            auto x = jlimit (envArea().getX(), envArea().getRight(), (float) e.x);
            auto b = te::BeatPosition::fromBeats (jmax (0.0, xToContentBeat (x)));
            envDrag = info.curve.movePoint (envDrag, te::EditPosition (b), yToValue ((float) e.y, info.limits), info.limits, false, &project.getEdit().getUndoManager());
            repaint();
        }
    }

    // ⌥⌘-click: add a warp (stretch) marker snapped to the nearest grid line
    void addStretchMarker (const MouseEvent& e) { addStretchMarkerAt (e.position.x, e.mods.isShiftDown()); }
public:
    // a stretch marker at x (pixels in this clip): the audio there is pulled to the nearest grid line (free = stays)
    void addStretchMarkerAt (float px, bool free)
    {
        auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get());
        if (wac == nullptr) return;
        auto& ts = project.getEdit().tempoSequence;
        auto clickSec = wac->getPosition().getStart().inSeconds() + px / view.pxPerSec;
        auto b = ts.toBeats (te::TimePosition::fromSeconds (clickSec)).inBeats();
        auto gridSec = ts.toTime (te::BeatPosition::fromBeats (std::round (b / 0.25) * 0.25)).inSeconds();
        // ⌥⌘-click on a marker removes it (2026-12-26, ui-16: one whole undo step; warp goes on inside the step below)
        if (wac->getWarpTime())
        {
            auto& ms = wac->getWarpTimeManager().getMarkers();
            for (int i = 1; i < ms.size() - 1; ++i)
                if (std::abs (warpMarkerX (*wac, *ms[i]) - px) < 5.0f) { removeWarpMarker (i); return; }
        }
        // stick to a transient within 40 ms of the click
        {
            auto rel = clickSec - wac->getPosition().getStart().inSeconds();
            double best = 0.04;
            for (auto h : Tools::clipTransients (*wac))
                if (std::abs (h - rel) < best) { best = std::abs (h - rel); clickSec = wac->getPosition().getStart().inSeconds() + h; }
            b = ts.toBeats (te::TimePosition::fromSeconds (clickSec)).inBeats();
            gridSec = ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, b))).inSeconds();
        }
        if (free || ! view.snap) gridSec = clickSec;        // Shift (or snap off): no grid
        project.getEdit().getUndoManager().beginNewTransaction ("Add stretch marker");
        StretchMarkers::placeAndPull (*wac, clickSec - wac->getPosition().getStart().inSeconds(), gridSec - wac->getPosition().getStart().inSeconds());
        repaint();
    }

private:
    void resized() override
    {
        // while the height keeps changing (Option + wheel, dragging a track's edge) the cached picture would be made
        // anew at full size for every step (on a Retina screen a 2000 px clip is a 4000 x 500 image each frame):
        // then the clip draws straight to the screen, only the part that shows, and the cache comes back when it stops
        if (getHeight() != lastCachedH && lastCachedH > 0)
        {
            lastCachedH = getHeight();
            if (getCachedComponentImage() != nullptr) setCachedComponentImage (nullptr);
            const auto stamp = ++resizeStamp;
            Component::SafePointer<ClipView> safe (this);
            Timer::callAfterDelay (350, [safe, stamp] { if (safe != nullptr && safe->resizeStamp == stamp) { safe->lastCachedH = -1; safe->resized(); } });
            return;
        }
        lastCachedH = getHeight();
        const bool small = (int64) getWidth() * getHeight() <= 2500000 && Settings::get().getBoolValue ("perf.clipCache", true);
        if (small && getCachedComponentImage() == nullptr)
            setCachedComponentImage (new ClipImageCache (*this, [this] { return visualKey(); }));
        else if (! small && getCachedComponentImage() != nullptr)
            setCachedComponentImage (nullptr);
    }

    // everything outside the clip's own state that changes how it looks
    uint64 visualKey()
    {
        RedrawGate k;
        auto* t = clip->getTrack();
        bool inMarquee = t != nullptr && view.marqueeTracks.count (t->itemID) > 0;
        k.add (project.getSelection().isSelected (clip.get())).add (view.waveScale).add (view.pxPerSec)
         .add (inMarquee ? view.marqueeStart : -1.0).add (inMarquee ? view.marqueeEnd : -1.0)
         .add ((int64) P().bg0.getARGB()).add ((int64) P().accent.getARGB()).add (ThemeManager::get().isLogicTheme()).add (Settings::get().getIntValue ("clips.waveStyle", 0)).add (Settings::get().getIntValue ("clips.waveDraw", 0))
         .add ((int) hoverZone).add ((int) mode).add (playingNow).add (slipping).add (isMouseOver())
         .add (t != nullptr && t->isMuted (true)).add (view.snap).add (view.gridBeats)
         .add (clip->getPosition().getOffset().inSeconds()).add (clip->getPosition().getStart().inSeconds()).add (clip->getPosition().getLength().inSeconds())
         .add ((int64) Peaks::Cache::get().generation.load());
        // the fades and the clip's gain change the picture
        if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()))
            k.add (ac->getFadeIn().inSeconds()).add (ac->getFadeOut().inSeconds()).add ((int) ac->getFadeInType()).add ((int) ac->getFadeOutType())
             .add ((double) ac->getGainDB()).add (ac->getIsReversed());
        return k.peekKey();
    }

    // the main window's Item menu, so every Item function is on the clip's right-click too
public:
    static inline std::function<PopupMenu()> itemMenu;
    te::Clip& getClipRef() { return *clip; }
    // lit while the playhead is inside this clip (Max 2026)
    void setPlaying (bool p) { if (debugPlaying) p = true; if (p != playingNow) { playingNow = p; repaint(); } }
    static inline bool debugPlaying = false;
    bool playingNow = false;
    void debugShowMenu() { showMenu(); }
    // stretch an audio clip to a new length (pitch stays): what Option + dragging its end does
    static void stretchTo (te::Clip& clip, double newLen)
    {
        if (auto ac = dynamic_cast<te::AudioClipBase*> (&clip))
        {
            const double was = Tools::fileRate (*ac);
            if (ac->getAutoTempo()) ac->setAutoTempo (false);
            if (ac->getTimeStretchMode() == te::TimeStretcher::disabled) ac->setTimeStretchMode (StretchModes::preferredFor (clip));
            auto pos = clip.getPosition();
            auto ratio = newLen / jmax (0.001, pos.getLength().inSeconds());
            ac->setSpeedRatio (was / ratio);
            clip.setPosition ({ { pos.getStart(), te::TimeDuration::fromSeconds (newLen) }, te::TimeDuration::fromSeconds (pos.getOffset().inSeconds() * ratio) });
        }
    }
    bool debugCrossfadeAtEnd (double len)
    {
        neighbour = neighbourAt (true);
        if (neighbour == nullptr) return false;
        xfadeAtEnd = true; startPos = clip->getPosition(); neighbourStart = neighbour->getPosition();
        applyCrossfade (len);
        neighbour = nullptr;
        return true;
    }
    void debugFadeMenu() { if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get())) { ac->setFadeIn (te::TimeDuration::fromSeconds (4.0)); ac->setFadeInType (te::AudioFadeCurve::sCurve); } showFadeMenu (Zone::fadeIn); }
private:

    void showMenu()
    {
        // the Item functions work on the selection: make sure this clip is in it
        if (! project.getSelection().isSelected (clip.get())) project.getSelection().selectOnly (clip.get());
        PopupMenu m;
        // (Properties and Mute are in the Item part below, with their keys)
        // (2026-12-26, arrange-10) Split, Reverse and Delete work on every selected clip, as the Item part and the keys do
        {
            const auto pos = project.getEdit().getTransport().getPosition();
            bool under = false;
            for (auto c : project.getSelection().getItemsOfType<te::Clip>()) under = under || (c->getPosition().time.contains (pos) && c->getPosition().getStart() < pos);
            m.addItem ("Split at playhead", under && splitSelected != nullptr, false, [] { if (splitSelected) splitSelected(); });
        }
        if (clip->state.hasProperty (IDs::patternId))
            m.addItem ("Make Unique", [this] { project.getEdit().getUndoManager().beginNewTransaction ("Make unique"); PatternModel::detach (*clip); repaint(); });      // (2026-12-26, app3-2: with Undo)
        if (ClipMenuExtras::add) ClipMenuExtras::add (m, *clip);       // the app's own entries (Auto FX: another FX here)
        {
            PopupMenu env;
            auto cur = Take::shown (*clip);
            for (auto k : { Take::Kind::vol, Take::Kind::pan, Take::Kind::pitch })
                env.addItem (Take::nameOf (k), true, cur == k, [this, k, cur] { Take::show (*clip, cur == k ? Take::Kind::none : k); repaint(); });
            env.addSeparator();
            env.addItem ("Reset All Take Envelopes", [this]
            {
                if (auto* l = clip->getAutomationCurveList (false))
                    for (int i = (int) l->getItems().size(); --i >= 0;) l->removeCurve (i);
                repaint();
            });
            m.addSubMenu ("Take Envelopes", env);
        }
        // Clip FX: plugins on this clip only (before the track's chain)
        if (auto ac = dynamic_cast<te::AudioClipBase*> (clip.get()); ac != nullptr && ac->getPluginList() != nullptr)
        {
            PopupMenu fx;
            te::Clip::Ptr keep (clip);
            for (auto p : ac->getPluginList()->getPlugins())
            {
                te::Plugin::Ptr pl (p);
                PopupMenu one;
                one.addItem ("Open", [pl] { pl->showWindowExplicitly(); });
                one.addItem ("Bypass", true, ! pl->isEnabled(), [this, pl] { pl->setEnabled (! pl->isEnabled()); repaint(); });
                one.addItem ("Remove", [this, pl] { pl->deleteFromParent(); repaint(); });
                fx.addSubMenu (p->getName(), one);
            }
            if (ac->getPluginList()->size() > 0) fx.addSeparator();
            fx.addItem (String (juce::CharPointer_UTF8 ("Add Plug-in to This Clip\xe2\x80\xa6")), [this, keep] { if (onAddClipFx) onAddClipFx (*keep); });
            m.addSubMenu ("Clip FX" + (ac->getPluginList()->size() > 0 ? "  (" + String (ac->getPluginList()->size()) + ")" : String()), fx);
        }
        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
        {
            m.addItem ("Reverse", [this]
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Reverse");
                for (auto w : project.getSelection().getItemsOfType<te::WaveAudioClip>()) w->setIsReversed (! w->getIsReversed());
            });
            {
                te::Clip::Ptr keepM (wac);
                m.addItem (String (juce::CharPointer_UTF8 ("Match to Reference\xe2\x80\xa6  (tune to a reference vocal)")), [this, keepM] { if (onMatchReference) onMatchReference (*keepM); });
            }
            // a clip edited in the old built-in pitch editor (it left the DAW, 2026-11-08) plays its render; this puts
            // the untouched recording back (the render file stays where it is)
            if (const auto orig = wac->state.getProperty ("mspitchOriginal").toString(); orig.isNotEmpty() && File (orig).existsAsFile()
                                                                                         && wac->getOriginalFile() != File (orig))
                m.addItem ("Back to the Original Recording (before the pitch edit)", [wac, orig]
                {
                    wac->edit.getUndoManager().beginNewTransaction ("Original recording");
                    wac->state.setProperty (te::IDs::source, orig, &wac->edit.getUndoManager());
                    wac->sourceMediaChanged();
                    wac->edit.restartPlayback();
                });
            if (wac->hasAnyTakes() && wac->getNumTakes (true) > 1)
            {
                PopupMenu takes;
                auto names = wac->getTakeDescriptions();
                for (int i = 0; i < names.size(); ++i)
                    takes.addItem (names[i], true, TrackHelpers::currentTake (*wac) == i, [wac, i] { TrackHelpers::selectTake (*wac, i); });
                takes.addSeparator();
                te::Clip::Ptr keepC (wac);
                takes.addItem (String (juce::CharPointer_UTF8 ("Comp Takes\xe2\x80\xa6  (pick the best parts)")), [this, keepC] { if (onCompTakes) onCompTakes (*keepC); });
                takes.addItem ("Explode Takes to New Tracks", [wac] { wac->unpackTakes (true); });
                takes.addItem ("Delete Unused Takes", [wac] { wac->deleteAllUnusedTakes (false); });
                m.addSubMenu ("Takes", takes);
            }
            PopupMenu ch;
            auto cur = wac->getActiveChannelConfiguration();
            auto addCh = [&] (const String& name, te::ChannelConfiguration cfg)
            {
                ch.addItem (name, true, cur == cfg, [wac, cfg] { wac->setActiveChannelConfiguration (cfg); });
            };
            addCh ("Stereo", te::ChannelConfiguration::stereo());
            addCh ("Mono", te::ChannelConfiguration::mono());
            addCh ("Left only", te::ChannelConfiguration::left());
            addCh ("Right only", te::ChannelConfiguration::right());
            addCh ("Swap L / R", te::ChannelConfiguration::stereo().reversed());
            m.addSubMenu ("Channels (mono / stereo)", ch);
            {
                te::WaveAudioClip::Ptr w = wac;
                // (2026-12-24) only what is known already: reading 90 s of the file here kept the menu waiting
                Warp::Info info;
                const bool analysed = Warp::known (wac->getOriginalFile(), info) || ! Tools::background();
                if (analysed) info = Warp::analyse (project.engine, wac->getOriginalFile());
                PopupMenu wm;
                if (! analysed)
                    wm.addItem ("Analyse Tempo and Key" + String (CharPointer_UTF8 ("\xe2\x80\xa6")), [safe = Component::SafePointer<ClipView> (this), f = wac->getOriginalFile(), &engine = project.engine]
                    {
                        Tools::background() ("Listening to " + f.getFileName(), [f, &engine] { Warp::analyse (engine, f); }, [safe] { if (safe != nullptr) safe->showMenu(); });
                    });
                else wm.addSectionHeader ("Detected: " + (Warp::describe (info).isNotEmpty() ? Warp::describe (info) : String ("nothing")));
                wm.addItem ("Follow Project Tempo", info.bpm > 0 && ! info.oneShot, wac->getAutoTempo(), [this, w, info]
                {
                    w->edit.getUndoManager().beginNewTransaction ("Follow tempo");
                    if (w->getAutoTempo()) { w->setAutoTempo (false); w->state.removeProperty ("maxSampleBpm", &w->edit.getUndoManager()); }
                    else Warp::followTempo (*w, info);
                    repaint();
                });
                auto keySet = project.getEdit().state.hasProperty ("maxKey");
                wm.addItem ("Follow Project Key" + (keySet ? String() : String (" (set the project key first)")), info.root >= 0 && keySet,
                            wac->state.hasProperty ("maxSampleKey") && ! wac->state.hasProperty ("maxFollowChords"), [this, w, info]
                {
                    w->edit.getUndoManager().beginNewTransaction ("Follow key");
                    Warp::followKey (*w, info); repaint();
                });
                auto hasChords = Chords::list (project.getEdit(), false).getNumChildren() > 0;
                wm.addItem ("Follow Chord Track (cut at chord changes)", info.root >= 0 && hasChords, false, [w, info]
                {
                    w->edit.getUndoManager().beginNewTransaction ("Follow chords");
                    Warp::followChords (*w, info);
                });
                wm.addSeparator();
                for (auto pct : { 100, 50 })
                    wm.addItem ("Warp Transients to Grid " + String (pct) + "% (no cuts)", [this, w, pct]
                    {
                        w->edit.getUndoManager().beginNewTransaction ("Warp to grid");
                        Warp::warpToGrid (*w, view.gridBeats, pct / 100.0f); repaint();
                    });
                wm.addItem ("Clear Warp Markers", wac->getWarpTime(), false, [this, w]
                {
                    w->getWarpTimeManager().removeAllMarkers(); w->setWarpTime (false); StretchMarkers::setPins (*w, {}); repaint();
                });
                wm.addSeparator();
                wm.addItem ("Set Project Tempo from This Clip", info.bpm > 0, false, [this, info]
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Project tempo from clip");
                    TempoEdit::setBpm (project.getEdit(), *project.getEdit().tempoSequence.getTempo (0), info.bpm);   // (review Q1)
                });
                wm.addItem ("Set Project Key from This Clip", info.root >= 0, false, [this, info]
                {
                    auto& um = project.getEdit().getUndoManager();       // (2026-12-26, ui-31: a step, as in the Signature lane)
                    um.beginNewTransaction ("Project key from clip");
                    project.getEdit().state.setProperty ("maxKey", Warp::keyName (info.root, info.minor), &um);
                });
                PopupMenu sm;
                auto mode = wac->getTimeStretchMode();
                for (auto& ch : StretchModes::all())
                {
                    auto md = ch.mode;
                    sm.addItem (ch.name, true, mode == md, [w, md] { w->edit.getUndoManager().beginNewTransaction ("Stretch mode"); w->setTimeStretchMode (md); });
                }
                wm.addSubMenu ("Pitch Shift / Time Stretch Mode", sm);
                m.addSubMenu ("Warp & Follow", wm);
            }
            m.addItem ((ExternalEditors::name (0).isEmpty() ? String ("Open in external editor") : "Open in " + ExternalEditors::name (0)) + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")), [this] { if (onExternalEdit) onExternalEdit (*clip); });       // (2026-12-26, arrange-45: it opened the double-click's editor)
        }
        if (itemMenu)
        {
            m.addSeparator();
            m.addSectionHeader ("CLIP");
            auto im = itemMenu();
            for (PopupMenu::MenuItemIterator it (im); it.next();)
            {
                auto& item = it.getItem();
                if (item.isSeparator) m.addSeparator();
                else if (item.isSectionHeader) m.addSectionHeader (item.text);
                else m.addItem (item);
            }
        }
        m.addSeparator();
        m.addItem ("Delete", [] { MessageManager::callAsync ([] { if (deleteSelected) deleteSelected(); }); });       // (arrange-10: all selected, with Ripple)
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
};

//==============================================================================
// The arrange grid: bars, beats and (zoomed in) the chosen grid division. Drawn behind
// every lane and in the empty space under the last track.
inline void paintArrangeGrid (Graphics& g, Project& project, const ArrangeView& view, int width, int height, bool overClips)
{
    auto& c = P();
    // (user 2026-11-12 23:50) over the clips too: the same lines in a dark ink, so they read on any clip colour
    // (user 2026-11-13 22:06) over the clips a little dimmer: 0.30 / 0.24 / 0.13 / 0.07 -> 0.18 / 0.14 / 0.08 / 0.04
    // (user 2026-12-22 13:14: "the grid as in Logic") light, thin lines, the same ones over the lanes and the clips: a bar
    // #363636 on the #141414 canvas, the same white a little weaker over a clip
    // (user 2026-12-22 19:26) over a clip the lines are dark again: light ones made stripes of light on it
    auto ink = [&] (float lane, float over) { return overClips ? Colours::black.withAlpha (over) : Colours::white.withAlpha (lane); };
    // the cycle, faintly, over the tracks
    if (! overClips)
    {
        auto& tr = project.getEdit().getTransport();
        auto l = tr.getLoopRange();
        if (tr.looping.get() && l.getLength().inSeconds() > 0.01)
        {
            auto x1 = (float) view.secToX (l.getStart().inSeconds()), x2 = (float) view.secToX (l.getEnd().inSeconds());
            auto col = c.mode2;
            g.setColour (col.withAlpha (0.05f)); g.fillRect (x1, 0.0f, x2 - x1, (float) height);
            g.setColour (col.withAlpha (0.28f)); g.fillRect (x1, 0.0f, 1.0f, (float) height); g.fillRect (x2 - 1.0f, 0.0f, 1.0f, (float) height);
        }
    }
    auto& ts = project.getEdit().tempoSequence;
    auto endSec = view.xToSec (width);
    auto startBar = jmax (0, ts.toBarsAndBeats (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).bars);
    auto bpb = ts.getTimeSigAt (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).numerator.get();
    auto beatPx = view.pxPerSec * 60.0 / jmax (1.0, ts.getTempoAt (te::TimePosition::fromSeconds (jmax (0.0, view.startSec))).getBpm());
    auto div = view.gridBeats;
    // zoomed far out the bar lines would stand a pixel or two apart (a grey haze): only every 2nd / 4th / 8th...
    // bar then, so they never come closer than ~14 px, and every 4th of those a little stronger
    const double barPx = beatPx * jmax (1, bpb);
    int barStep = 1;
    while (barPx * barStep < 14.0 && barStep < 4096) barStep *= 2;
    startBar -= startBar % barStep;
    for (int bar = startBar; ; bar += barStep)
    {
        auto t = ts.toTime (te::tempo::BarsAndBeats { bar, {} }).inSeconds();
        if (t > endSec) break;
        g.setColour (ink (0.145f, 0.14f));
        g.fillRect (view.pixelX (t), 0, 1, height);
        // (2026-12-26, arrange-11) this bar's own signature: the lines are the places a drag snaps to
        const auto& sig = ts.getTimeSigAt (te::TimePosition::fromSeconds (t + 1.0e-6));
        const int beatsHere = jmax (1, sig.numerator.get());
        const double divHere = jmax (1.0 / 256.0, div * jmax (1, sig.denominator.get()) * 0.25);
        if (barStep == 1 && beatPx > 14)
            for (int b = 1; b < beatsHere; ++b)
            {
                auto bt = ts.toTime (te::tempo::BarsAndBeats { bar, te::BeatDuration::fromBeats (b) }).inSeconds();
                g.setColour (ink (0.075f, 0.07f));
                g.fillRect (view.pixelX (bt), 0, 1, height);
            }
        // the grid division (1/8 ... 1/128) once it is far enough apart to read
        if (barStep == 1 && divHere < 1.0 && beatPx * divHere >= 7.0)
            for (double b = divHere; b < beatsHere - 1.0e-6; b += divHere)
            {
                if (std::abs (b - std::round (b)) < 1.0e-6) continue;
                auto bt = ts.toTime (te::tempo::BarsAndBeats { bar, te::BeatDuration::fromBeats (b) }).inSeconds();
                g.setColour (ink (0.04f, 0.0f));
                g.fillRect (view.pixelX (bt), 0, 1, height);
            }
    }
}

struct ArrangeGridArea : public Component
{
    std::function<void (Graphics&)> painter;
    std::function<void (const MouseEvent&)> onClick;      // the empty space under the last track
    void paint (Graphics& g) override { if (painter) painter (g); }
    void mouseDown (const MouseEvent& e) override { if (onClick) onClick (e); }
};

//==============================================================================
//==============================================================================
// Overlapping clips on one track (user 2026-11-19 00:21 / 00:24, design/overlap_layers.png): with "Layer" on (the default)
// clips may sit over each other on a track and all of them play; where they overlap the lane splits into rows (the
// earliest-starting clip on top), a clip alone keeps the full height. Off ("Cut under"): a clip moved onto another cuts
// the part under it away, as before.
namespace ClipRows
{
    inline bool layer() { return Prefs::flag ("clips.layer"); }
    // each clip's row and the number of rows of its overlap group
    struct Row { int row = 0, rows = 1; };
    // two clips joined by a crossfade are one line, not two layers: they overlap just as far as the one fades out and the other in
    inline bool crossfaded (te::Clip& a, te::Clip& b)
    {
        auto* l = dynamic_cast<te::AudioClipBase*> (&a); auto* r = dynamic_cast<te::AudioClipBase*> (&b);
        if (l == nullptr || r == nullptr) return false;
        const double over = a.getPosition().getEnd().inSeconds() - b.getPosition().getStart().inSeconds();
        return over > 0.0 && b.getPosition().getEnd() > a.getPosition().getEnd()
            && l->getFadeOut().inSeconds() > over - 0.002 && r->getFadeIn().inSeconds() > over - 0.002;
    }
    inline std::map<const te::Clip*, Row> assign (const Array<te::Clip*>& in)
    {
        std::map<const te::Clip*, Row> out;
        auto v = in;
        std::sort (v.begin(), v.end(), [] (te::Clip* a, te::Clip* b)
        {
            const auto sa = a->getPosition().getStart(), sb = b->getPosition().getStart();
            return sa != sb ? sa < sb : a->itemID.getRawID() < b->itemID.getRawID();
        });
        const double eps = 1.0e-6;
        for (int i = 0; i < v.size();)
        {
            double groupEnd = v[i]->getPosition().getEnd().inSeconds();
            int j = i + 1;
            while (j < v.size() && v[j]->getPosition().getStart().inSeconds() < groupEnd - eps
                   && ! (crossfaded (*v[j - 1], *v[j]) && groupEnd <= v[j - 1]->getPosition().getEnd().inSeconds() + eps)) {       // (2026-12-26, c3-10: not while a longer clip lies over both)
                groupEnd = jmax (groupEnd, v[j]->getPosition().getEnd().inSeconds()); ++j; }
            std::vector<double> rowEnd; std::vector<te::Clip*> rowLast;
            for (int k = i; k < j; ++k)
            {
                const double st = v[k]->getPosition().getStart().inSeconds();
                int r = 0;
                while (r < (int) rowEnd.size() && rowEnd[(size_t) r] > st + eps && ! crossfaded (*rowLast[(size_t) r], *v[k])) ++r;      // (a crossfaded pair is one line)
                if (r == (int) rowEnd.size()) { rowEnd.push_back (0); rowLast.push_back (nullptr); }
                rowLast[(size_t) r] = v[k];
                rowEnd[(size_t) r] = v[k]->getPosition().getEnd().inSeconds();
                out[v[k]].row = r;
            }
            for (int k = i; k < j; ++k) out[v[k]].rows = (int) rowEnd.size();
            i = j;
        }
        return out;
    }
}

class TrackLane : public Component, private te::ValueTreeAllEventListener, private AsyncUpdater, private Timer
{
public:
    LitState lit;
    TrackLane (Project& p, ArrangeView& v, te::Track::Ptr t) : project (p), view (v), track (t)
    {
        track->state.addListener (this);
        rebuild();
        startTimerHz (15);
    }
    ~TrackLane() override { stopTimer(); track->state.removeListener (this); }

    te::Track* getTrack() const { return track.get(); }
    std::function<void (ClipView&)> configureClip;

    void paint (Graphics& g) override
    {
        auto& c = P();
        bool folder = dynamic_cast<te::FolderTrack*> (track.get()) != nullptr;
        // the selected track's lane a shade lighter, as its header is
        const bool isSel = project.selectedTrack.get() == track.get();
        lit.painted (isSel);
        g.fillAll (isSel ? c.lane.brighter (0.045f) : folder ? c.lane.brighter (0.03f) : c.lane);

        paintArrangeGrid (g, project, view, getWidth(), getHeight());
        g.setColour (Colours::white.withAlpha (0.06f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        if (folder)
        {
            // summary of child clips
            // (overlapping child clips are merged first, so the summary stays one soft tone)
            const float ownH = (float) (getHeight() - ArrangeView::automationHeight (*track));
            if (auto f = dynamic_cast<te::FolderTrack*> (track.get()))
            {
                std::vector<std::pair<double, double>> spans;
                for (auto sub : f->getAllSubTracks (true))
                    if (auto ct = dynamic_cast<te::ClipTrack*> (sub))
                        for (auto cl : ct->getClips())
                            spans.push_back ({ cl->getPosition().getStart().inSeconds(), cl->getPosition().getEnd().inSeconds() });
                std::sort (spans.begin(), spans.end());
                std::vector<std::pair<double, double>> merged;
                for (auto& sp : spans)
                    if (! merged.empty() && sp.first <= merged.back().second + 1.0e-6) merged.back().second = jmax (merged.back().second, sp.second);
                    else merged.push_back (sp);
                auto col = TrackHelpers::colourOf (*track);
                for (auto& [a, b] : merged)
                {
                    const float x1 = std::round ((float) view.secToX (a)), x2 = std::round ((float) view.secToX (b));
                    g.setColour (col.interpolatedWith (c.lane, 0.72f));
                    g.fillRoundedRectangle (x1, 2.0f, x2 - x1 - 1.0f, ownH - 5.0f, 4.0f);
                }
                // (2026-12-22) what is inside: a thin row for every track of the folder, its clips in their own colours
                std::vector<te::ClipTrack*> subs;
                for (auto sub : f->getAllSubTracks (true)) if (auto ct = dynamic_cast<te::ClipTrack*> (sub); ct != nullptr && ! ct->getClips().isEmpty()) subs.push_back (ct);
                const float room = ownH - 13.0f;
                const int n = jmin ((int) subs.size(), (int) (room / 3.0f));
                for (int i = 0; i < n; ++i)
                {
                    const float y1 = 6.0f + std::floor (room * (float) i / (float) n), y2 = 6.0f + std::floor (room * (float) (i + 1) / (float) n);
                    for (auto cl : subs[(size_t) i]->getClips())
                    {
                        const auto p = cl->getPosition();
                        const float x1 = std::round ((float) view.secToX (p.getStart().inSeconds())), x2 = std::round ((float) view.secToX (p.getEnd().inSeconds()));
                        if (x2 < 0.0f || x1 > (float) getWidth()) continue;
                        g.setColour (ClipLook::body (TrackHelpers::clipColour (*cl), cl->isMuted(), false).interpolatedWith (c.lane, 0.42f));
                        g.fillRect (x1 + 3.0f, y1, jmax (1.0f, x2 - x1 - 7.0f), jlimit (2.0f, 8.0f, y2 - y1 - 1.0f));
                    }
                }
            }
        }
    }

    void resized() override { layoutClips(); }

    void layoutClips()
    {
        if (track->isFolderTrack()) repaint();       // (2026-12-26, control-30: the folder's small picture of its clips stayed as it was after a move or Undo in it)
        auto baseH = getHeight() - ArrangeView::automationHeight (*track);
        std::map<const te::Clip*, ClipRows::Row> rows;
        if (ClipRows::layer()) { Array<te::Clip*> cs; for (auto* cv : clips) cs.add (&cv->getClip()); rows = ClipRows::assign (cs); }
        for (auto* cv : clips)
        {
            auto pos = cv->getClip().getPosition();
            // (user 2026-12-24 20:14) both ends on the pixel of their own time: the width was cut by itself, so clips that touch
            // stood 0, 1 or 2 px apart
            const int x1 = view.pixelX (pos.getStart().inSeconds()), x2 = view.pixelX (pos.getEnd().inSeconds());
            const auto it = rows.find (&cv->getClip());
            const int nr = it != rows.end() ? it->second.rows : 1, r = it != rows.end() ? it->second.row : 0;
            const float rh = (float) (baseH - 7) / (float) nr;
            cv->setBounds (x1, 3 + (int) std::round (r * rh), jmax (3, x2 - x1), jmax (6, (int) std::round (rh) - (nr > 1 ? 2 : 0)));
        }
        // clips that follow each other without a pause are drawn joined; a pause too short for a pixel still shows as one
        {
            std::vector<ClipView*> v (clips.begin(), clips.end());
            std::sort (v.begin(), v.end(), [] (ClipView* a, ClipView* b) { return a->getClip().getPosition().getStart() < b->getClip().getPosition().getStart(); });
            std::vector<ClipView::Edges> ed (v.size());
            for (size_t i = 0; i + 1 < v.size(); ++i)
            {
                if (v[i]->getY() != v[i + 1]->getY() || v[i]->getHeight() != v[i + 1]->getHeight()) continue;
                const double pause = (v[i + 1]->getClip().getPosition().getStart() - v[i]->getClip().getPosition().getEnd()).inSeconds();
                if (std::abs (pause) < 0.002) { ed[i].joinedRight = true; ed[i + 1].joinedLeft = true; }
                else if (pause > 0 && v[i]->getRight() >= v[i + 1]->getX()) ed[i].pauseRight = true;
            }
            for (size_t i = 0; i < v.size(); ++i) v[i]->setEdges (ed[i]);
        }

        // automation lane under the clips
        bool shown = ArrangeView::automationHeight (*track) > 0;
        if (shown && autoLane == nullptr) { autoLane = std::make_unique<AutomationLane> (project, view, *track); addAndMakeVisible (*autoLane); }
        if (! shown) autoLane = nullptr;
        if (autoLane != nullptr) { autoLane->setBounds (0, baseH, getWidth(), getHeight() - baseH); autoLane->repaint(); }
    }

    // the clips changed (split, cut, added, deleted): the views of clips that are still there are kept as they are
    // (their waveforms stay drawn), only new clips get a new view - nothing flashes
    void rebuild()
    {
        OwnedArray<ClipView> old;
        old.swapWith (clips);
        if (auto ct = dynamic_cast<te::ClipTrack*> (track.get()))
            for (auto c : ct->getClips())
            {
                ClipView* cv = nullptr;
                for (int i = 0; i < old.size(); ++i)
                    if (&old[i]->getClip() == c) { cv = old.removeAndReturn (i); break; }
                if (cv == nullptr)
                {
                    cv = new ClipView (project, view, c);
                    addAndMakeVisible (cv);
                }
                // (every time: a lane makes its first clip views before the arrange window has given it configureClip -
                // those clips had no callbacks, so dragging them to another track did nothing)
                if (configureClip) configureClip (*cv);
                clips.add (cv);
            }
        old.clear();
        layoutClips();
        for (auto* cv : clips) cv->repaint();
    }

    // drag on empty lane space = marquee selection (across tracks); click = locate
    std::function<Array<te::Track*> (int fromScreenY, int toScreenY)> tracksBetween;

    void paintOverChildren (Graphics& g) override
    {
        // (user 2026-11-12 23:50) the bar / beat lines over the clips too (faint dark ink), so the waveforms read against the grid
        {
            RectangleList<int> over;
            for (auto* ch : getChildren())
                if (ch->isVisible() && dynamic_cast<ClipView*> (ch) != nullptr) over.add (ch->getBounds().reduced (1, 1));
            if (! over.isEmpty() && Prefs::choice ("grid.clips") == 1)
            {
                Graphics::ScopedSaveState ss (g);
                if (g.reduceClipRegion (over)) paintArrangeGrid (g, project, view, getWidth(), getHeight(), true);
            }
        }
        if (drawA >= 0)
        {
            auto x1 = (float) view.secToX (jmin (drawA, drawB)), x2 = (float) view.secToX (jmax (drawA, drawB));
            auto r = Rectangle<float> (x1, 2.0f, x2 - x1, (float) jmin (getHeight(), view.baseHeightOf (*track)) - 4.0f);
            auto col = TrackHelpers::colourOf (*track);
            g.setColour (col.withAlpha (0.35f)); g.fillRoundedRectangle (r, 4.0f);
            g.setColour (col); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.5f);
            g.setColour (Colours::white.withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText ("MIDI", r.reduced (6, 2), Justification::topLeft);
        }
        if (view.hasMarquee() && view.marqueeTracks.count (track->itemID))
        {
            auto x1 = (float) view.secToX (view.marqueeStart), x2 = (float) view.secToX (view.marqueeEnd);
            const float top = view.marqueeAuto ? (float) view.baseHeightOf (*track) : 0.0f;       // (2026-12-26, arrange-38: a range on the automation line only)
            auto r = Rectangle<float> (x1, top, x2 - x1, (float) getHeight() - top);
            g.setColour (P().accent.withAlpha (0.18f)); g.fillRect (r);
            g.setColour (P().accent.withAlpha (0.8f));
            g.fillRect (r.removeFromLeft (1.0f)); g.fillRect (Rectangle<float> (x2 - 1.0f, top, 1.0f, (float) getHeight() - top));
        }
    }

    double snappedSec (int x, bool alwaysSnap = false) const
    {
        auto sec = jmax (0.0, view.xToSec (x));
        if (! alwaysSnap && (! view.snap || ModifierKeys::getCurrentModifiers().isCommandDown() || ModifierKeys::getCurrentModifiers().isShiftDown())) return sec;
        auto& ts = project.getEdit().tempoSequence;
        auto b = ts.toBeats (te::TimePosition::fromSeconds (sec)).inBeats();
        return ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, b))).inSeconds();
    }

    // Cmd + drag on empty lane space: draw a new MIDI region (on the grid)
    double drawA = -1, drawB = -1;
    // (2026-12-26, arrange-17) instruments only: Cmd + drag on an audio track is the rubber band that adds to the selection
    bool canDrawMidi() const { return dynamic_cast<te::AudioTrack*> (track.get()) != nullptr && TrackHelpers::roleOf (*track) != "bus" && TrackHelpers::isInstrumentTrack (*track); }

    std::function<void (Rectangle<int>, bool additive, bool done)> onBand;
    bool banding = false, gaveUp = false;

    int laneSpecial = 0;            // (307) the mouse action of this click / drag
    void mouseUp (const MouseEvent&) override
    {
        HeldDrag::end();
        if (gaveUp) { gaveUp = false; laneSpecial = 0; return; }
        if (laneSpecial != 0) { laneSpecial = 0; return; }
        if (banding) { banding = false; if (onBand) onBand ({}, false, true); return; }
        if (drawA < 0) return;
        auto a = jmin (drawA, drawB), b = jmax (drawA, drawB);
        drawA = drawB = -1;
        repaint();
        auto at = dynamic_cast<te::AudioTrack*> (track.get());
        if (at == nullptr || b - a < 0.01 || frozenSaid (at)) return;
        project.getEdit().getUndoManager().beginNewTransaction ("New MIDI region");
        if (auto mc = at->insertMIDIClip ({ te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) }, nullptr))
        {
            mc->setColour (TrackHelpers::colourOf (*at));
            project.getSelection().selectOnly (mc.get());
        }
    }

    void mouseDrag (const MouseEvent& e0) override
    {
        if (laneSpecial != 0 || gaveUp) return;
        if (e0.mods.isPopupMenu()) return;
        // (2026-12-26, arrange-35) the lanes scroll at their edges; the press is a time and a row, not a pixel
        const auto e = view.edgeScrolled (MouseActions::withMods (e0, MouseActions::resolve ("lane", e0.mods).mods), *this, true, ! (e0.mods.isCommandDown() && canDrawMidi()));
        if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 4) return;
        const int downX = roundToInt (view.pressX()), downScreenX = getScreenX() + downX, downScreenY = e.getMouseDownScreenY() - view.scrolledSincePress();
        if (e.mods.isCommandDown() && canDrawMidi())
        {
            auto a = snappedSec (downX, true), b = snappedSec (e.x, true);
            if (std::abs (b - a) < 1.0e-4)      // at least one grid step
            {
                auto& ts = project.getEdit().tempoSequence;
                const double at = ts.toBeats (te::TimePosition::fromSeconds (a)).inBeats();
                auto beat = e.x >= downX ? at + view.stepBeats (ts, at) : at - view.stepBeats (ts, jmax (0.0, at - 0.001));
                b = ts.toTime (te::BeatPosition::fromBeats (jmax (0.0, beat))).inSeconds();
            }
            drawA = a; drawB = b;
            setMouseCursor (MouseCursor::CrosshairCursor);
            repaint();
            return;
        }
        // a plain drag on empty space: the rubber band (selects the clips it touches);
        // ⌥ (Option) + drag: a time range across the tracks (for cutting / deleting / looping a section)
        if (! e.mods.isAltDown() && onBand)
        {
            onBand (Rectangle<int>::leftTopRightBottom (jmin (downScreenX, e.getScreenX()), jmin (downScreenY, e.getScreenY()),
                                                        jmax (downScreenX, e.getScreenX()) + 1, jmax (downScreenY, e.getScreenY()) + 1),
                    e.mods.isShiftDown() || e.mods.isCommandDown(), false);
            banding = true;
            return;
        }
        auto a = snappedSec (downX), b = snappedSec (e.x);
        view.marqueeAuto = false;
        view.marqueeStart = jmin (a, b);
        view.marqueeEnd = jmax (a, b);
        view.marqueeTracks.clear();
        if (tracksBetween)
            for (auto t : tracksBetween (downScreenY, e.getScreenY())) view.addMarqueeTrack (*t);       // (2026-12-26, arrange-34)
        else
            view.addMarqueeTrack (*track);
        project.getEdit().state.setProperty ("maxMarqueeStart", view.marqueeStart, nullptr); project.getEdit().state.setProperty ("maxMarqueeEnd", view.marqueeEnd, nullptr);
        if (auto* p = getParentComponent()) p->repaint();
        for (auto* sib : getParentComponent()->getChildren()) sib->repaint();
    }

    // the main window pastes (at the playhead) - set once by it
    static inline std::function<void()> onPaste;
    static inline std::function<bool()> clipsOnClipboard;       // (2026-12-26, arrange-18)

    // right-click on an empty spot of a lane
    void showLaneMenu (int x)
    {
        auto& ed = project.getEdit();
        auto& ts = ed.tempoSequence;
        const double sec = jmax (0.0, view.xToSec (x));
        const auto [barNo, bar, barEnd] = Tools::barAt (ts, te::TimePosition::fromSeconds (sec));      // (2026-12-24: the bars of the time signature, not always 4 beats)
        const auto barT = ts.toTime (te::BeatPosition::fromBeats (bar));
        PopupMenu m;
        m.addSectionHeader (track->getName() + String (CharPointer_UTF8 (" \xc2\xb7 bar ")) + String (barNo));
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
        {
            const bool inst = TrackHelpers::findInstrument (at) != nullptr;
            m.addItem ("New MIDI Clip Here (1 bar)", inst, false, [this, at, bar = bar, barEnd = barEnd]
            {
                if (frozenSaid (at)) return;
                auto& ts2 = project.getEdit().tempoSequence;
                project.getEdit().getUndoManager().beginNewTransaction ("New MIDI clip");
                if (auto mc = at->insertMIDIClip ({ ts2.toTime (te::BeatPosition::fromBeats (bar)), ts2.toTime (te::BeatPosition::fromBeats (barEnd)) }, nullptr))
                    mc->setColour (TrackHelpers::colourOf (*at));
            });
        }
        m.addItem ("Paste here", onPaste != nullptr && (clipsOnClipboard == nullptr || clipsOnClipboard()), false, [this, barT]
        {
            project.getEdit().getTransport().setPosition (barT);
            if (onPaste) onPaste();
        });
        m.addItem ("Select All Clips on This Track", [this]
        {
            if (auto ct = dynamic_cast<te::ClipTrack*> (track.get()))
            {
                dropMarquee (project.getEdit(), view);
                project.getSelection().deselectAll();
                for (auto c : ct->getClips()) project.getSelection().addToSelection (c);
            }
        });
        m.addSeparator();
        m.addItem ("Move the Playhead Here", [this, sec] { project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (sec)); });
        m.addItem ("Add a Marker Here", [this, barT]
        {
            auto& e2 = project.getEdit();
            e2.getUndoManager().beginNewTransaction ("Add marker");
            auto& mm = e2.getMarkerManager();
            if (auto mk = mm.createMarker (-1, barT, {}, nullptr)) mk->setName ("Marker " + String (mm.getMarkers().size()));
        });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    // (307) the user's mouse actions for the empty area
    void mouseDown (const MouseEvent& e0) override
    {
        auto r = MouseActions::resolve ("lane", e0.mods);
        laneSpecial = r.special;
        gaveUp = false;
        if (! e0.mods.isPopupMenu())
            HeldDrag::begin (*this, [this, add = r.mods.isShiftDown() || r.mods.isCommandDown()]        // (2026-12-26, control-11) Esc: no rubber band, range or MIDI clip
            {
                gaveUp = true; drawA = drawB = -1;
                if (banding) { banding = false; if (onBand) onBand ({}, false, true); if (! add) project.getSelection().deselectAll(); }
                else dropMarquee (project.getEdit(), view);
                repaint();
            });
        if (r.special == MouseActions::nothing) return;
        if (r.special == MouseActions::playFromHere)
        {
            project.selectTrack (track.get());
            auto& tr = project.getEdit().getTransport();
            tr.setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e0.x))));
            project.wakeForPlay(); tr.play (false);
            return;
        }
        mouseDownStd (MouseActions::withMods (e0, r.mods));
    }

    void mouseDownStd (const MouseEvent& e)
    {
        drawA = drawB = -1;
        banding = false;
        view.press (e.position.x);
        setMouseCursor (MouseCursor::NormalCursor);
        if (e.mods.isPopupMenu()) { project.selectTrack (track.get()); showLaneMenu (e.x); return; }
        project.selectTrack (track.get());
        if (! (e.mods.isShiftDown() || e.mods.isCommandDown())) project.getSelection().deselectAll();
        dropMarquee (project.getEdit(), view);
        // (as in Logic: the playhead moves from the ruler or by dragging it; a click here selects)
        if (Prefs::flag ("edit.clickLocates"))
            project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
        if (auto at = dynamic_cast<te::AudioTrack*> (track.get()))
            if (TrackHelpers::findInstrument (at) != nullptr)
                project.routeMidiTo (at);
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        // double click in an empty instrument lane: create a 1-bar MIDI clip
        auto at = dynamic_cast<te::AudioTrack*> (track.get());
        if (at == nullptr) return;
        if (TrackHelpers::findInstrument (at) == nullptr) return;       // (an audio track got an empty MIDI clip)
        if (frozenSaid (at)) return;
        auto& ts = project.getEdit().tempoSequence;
        project.getEdit().getUndoManager().beginNewTransaction ("New MIDI clip");
        const auto [barNo, b, bEnd] = Tools::barAt (ts, te::TimePosition::fromSeconds (view.xToSec (e.x)));
        ignoreUnused (barNo);
        auto start = ts.toTime (te::BeatPosition::fromBeats (b));
        auto end = ts.toTime (te::BeatPosition::fromBeats (bEnd));
        if (auto mc = at->insertMIDIClip ({ start, end }, nullptr))
            mc->setColour (TrackHelpers::colourOf (*at));
    }

    void refreshAsync() { triggerAsyncUpdate(); }
    void repaintClips() { for (auto* c : clips) c->repaint(); }
    const OwnedArray<ClipView>& getClipViews() const { return clips; }
    double lastLoopKey = -2.0;

    // which clips are under the playhead right now (they light up)
    void timerCallback() override
    {
        if (! UI::inView (*this)) return;      // (291) behind the mixer: nothing to follow
        auto& tr = project.getEdit().getTransport();
        // the cycle band behind the clips follows the cycle
        auto loopKey = tr.looping.get() ? tr.getLoopRange().getStart().inSeconds() * 7.0 + tr.getLoopRange().getEnd().inSeconds() : -1.0;
        if (loopKey != lastLoopKey) { lastLoopKey = loopKey; repaint(); }
        // (playing clips used to light up; switched off on request - only the track icon glows now)
        bool on = ClipView::debugPlaying;
        auto pos = tr.getPosition();
        for (auto* cv : clips)
            cv->setPlaying (on && cv->getClipRef().getPosition().time.contains (pos));
    }

private:
    Project& project;
    ArrangeView& view;
    te::Track::Ptr track;
    OwnedArray<ClipView> clips;
    std::unique_ptr<AutomationLane> autoLane;

    void handleAsyncUpdate() override { PerfLog::Activity act ("rebuilding a track lane"); rebuild(); }
    void valueTreeChanged() override {}
    void valueTreeChildAdded (ValueTree& p, ValueTree& c) override
    {
        if (te::Clip::isClipState (c)) triggerAsyncUpdate();
        else if (isWarp (p) || isWarp (c)) repaintClipsSoon();         // stretch markers added (also by Undo / Redo)
    }
    void valueTreeChildRemoved (ValueTree& p, ValueTree& c, int) override
    {
        if (te::Clip::isClipState (c)) triggerAsyncUpdate();
        else if (isWarp (p) || isWarp (c)) repaintClipsSoon();
    }
    static bool isWarp (const ValueTree& v)
    {
        return v.hasType (te::IDs::WARPMARKERS) || v.hasType (te::IDs::WARPMARKER) || v.hasType (te::IDs::WARPTIME);
    }
    // one repaint for a burst of changes (an Undo of a Flex edit touches several markers)
    bool repaintPending = false;
    void repaintClipsSoon()
    {
        if (repaintPending) return;
        repaintPending = true;
        MessageManager::callAsync ([sp = SafePointer<TrackLane> (this)] { if (sp) { sp->repaintPending = false; sp->repaintClips(); } });
    }
    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    {
        if (te::Clip::isClipState (v))
        {
            if (i == te::IDs::start || i == te::IDs::length || i == te::IDs::offset) layoutClipsAsync();
            else for (auto* c : clips) c->repaint();
        }
        else if (v.getParent().hasType (te::IDs::SEQUENCE) || v.hasType (te::IDs::NOTE))
            for (auto* c : clips) c->repaint();
        else if (isWarp (v) || isWarp (v.getParent()))
            repaintClipsSoon();                                         // a stretch marker moved (also by Undo / Redo)
    }

    void layoutClipsAsync()
    {
        MessageManager::callAsync ([sp = SafePointer<TrackLane> (this)] { if (sp) sp->layoutClips(); });
    }
};

//==============================================================================
class PlayheadOverlay : public Component, private Timer
{
public:
    PlayheadOverlay (Project& p, ArrangeView& v) : project (p), view (v)
    {
        // only the playhead line itself takes the mouse: grab it and drag it anywhere (the rest clicks through)
        setInterceptsMouseClicks (true, false);
        setMouseCursor (MouseCursor::LeftRightResizeCursor);
        startTimerHz (60);
    }

    // where the song is now, smoothed: the engine's position moves in audio blocks (every 5 - 20 ms), so frame by
    // frame it would stutter; between its updates the time runs on with the clock, small differences are eased out
    double smoothPosition()
    {
        auto& tr = project.getEdit().getTransport();
        const double eng = tr.getPosition().inSeconds();
        const double now = Time::getMillisecondCounterHiRes() * 0.001;
        if (! tr.isPlaying() || estTime <= 0.0) { est = eng; estTime = now; return eng; }
        const double rate = tr.isPlaying() ? 1.0 : 0.0;
        double pred = est + (now - estTime) * rate;
        if (std::abs (pred - eng) > 0.08) pred = eng;                // a jump (loop, locate): take it
        else pred += (eng - pred) * 0.08;                             // drift: eased out over a few frames
        est = pred; estTime = now;
        return pred;
    }
    // the playhead's x in Scroll in Play: the middle of the lanes once the song gets there
    std::function<void (double)> onScrollInPlay;

    bool hitTest (int x, int y) override
    {
        auto px = view.secToX (project.getEdit().getTransport().getPosition().inSeconds());
        return std::abs ((double) x - px) <= 4.0 && ! (yields && yields (x, y));
    }
    // (2026-12-26, control-2) what lies right under the line and is worked on there goes first: a clip's edge (after a split at the playhead, after
    // Return: the trim moved the playhead instead), an automation point. Set by the arrange
    std::function<bool (int, int)> yields;
    double grab = 0.0;              // px between the mouse and the line at the press: it is moved from where it is, a click alone does not move it
    // (2026-12-26, c3-6) a right-click on the line is one on what lies under it
    std::function<Component* (int, int)> under;
    Component::SafePointer<Component> menuOf;
    void mouseDown (const MouseEvent& e) override
    {
        menuOf = e.mods.isPopupMenu() && under ? under (e.x, e.y) : nullptr;
        if (menuOf != nullptr) { menuOf->mouseDown (e.getEventRelativeTo (menuOf)); return; }
        auto& tr = project.getEdit().getTransport();
        grab = view.secToX (tr.getPosition().inSeconds()) - e.x;
        Playback::scrub (tr, true);
    }
    void mouseDrag (const MouseEvent& e0) override
    {
        if (menuOf != nullptr || ! reallyDragged (e0)) return;
        const auto e = view.edgeScrolled (e0, *this, true, false);
        project.getEdit().getTransport().setPosition (view.playheadAt (project.getEdit(), e.x + grab, e.mods));
        repaint();
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (menuOf != nullptr) { auto c = std::exchange (menuOf, nullptr); c->mouseUp (e.getEventRelativeTo (c)); return; }
        Playback::scrub (project.getEdit().getTransport(), false);
    }

    void paint (Graphics& g) override
    {
        auto x = (float) view.secToX (shownPos);
        if (x < 0 || x > getWidth()) return;
        PlayheadLook::line (g, x, 0.0f, (float) getHeight());        // (steady: it blinked while stopped)
    }

    std::function<void (double)> onFollow;

private:
    Project& project;
    ArrangeView& view;
    float lastX = -1;
    double est = 0.0, estTime = 0.0, shownPos = 0.0;
    // every frame of the screen (not a timer): the line and Scroll in Play move with the display
    VBlankAttachment vblank { this, [this] { frame(); } };

    void frame()
    {
        auto& tr = project.getEdit().getTransport();
        if (! tr.isPlaying()) return;                                  // (stopped: the timer below)
        shownPos = smoothPosition();
        if (view.scrollInPlay && onScrollInPlay) onScrollInPlay (shownPos);
        auto x = (float) view.secToX (shownPos);
        if (std::abs (x - lastX) > 0.05f || view.scrollInPlay)
        {
            repaint ((int) jmin (x, lastX) - 4, 0, (int) std::abs (x - lastX) + 10, getHeight());
            lastX = x;
        }
    }

    void timerCallback() override
    {
        auto& tr = project.getEdit().getTransport();
        if (tr.isPlaying()) { if (! view.scrollInPlay) followPage(); return; }     // (playing: frame() moves it)
        view.followHeld = false;
        shownPos = tr.getPosition().inSeconds();
        estTime = 0.0;
        auto x = (float) view.secToX (shownPos);
        if (std::abs (x - lastX) > 0.2f)
        {
            repaint ((int) jmin (x, lastX) - 4, 0, (int) std::abs (x - lastX) + 10, getHeight());
            lastX = x;
        }
    }
    // Follow Playhead (without Scroll in Play): a page further when the playhead gets near the right edge
    void followPage()
    {
        auto x = (float) view.secToX (shownPos);
        const bool out = x > getWidth() * 0.85f || x < 0;
        if (! out) view.followHeld = false;                                          // (control-7: it is back in the view)
        // (control-7) not while the mouse holds something: the page turned away under a trim or a fade
        if (view.autoScroll && ! view.followHeld && onFollow && out && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) onFollow (shownPos);
    }
};

//==============================================================================
class ArrangeComponent : public Component,
                         public FileDragAndDropTarget,
                         public DragAndDropTarget,
                         private te::ValueTreeAllEventListener,
                         private AsyncUpdater,
                         private ChangeListener,
                         private ScrollBar::Listener
{
public:
    ArrangeComponent (Project& p) : project (p), ruler (p, view), playhead (p, view), tempoTrack (p, view), chordLane (p, view), arrangerLane (p, view),
                                    markerLane (p, view), sigLane (p, view), globalHeads (p)
    {
        // the global tracks (GlobalTracks.h): bar, lane names, lanes
        addAndMakeVisible (globalBar);
        addChildComponent (globalHeads);
        addChildComponent (markerLane);
        addChildComponent (sigLane);
        globalBar.onChanged = [this] { globalChanged(); };
        globalHeads.onChanged = [this] { globalChanged(); };
        globalHeads.tempoRange = [this] { return tempoTrack.shownRange(); };
        globalHeads.onAdd = [this] (int lane)
        {
            const double t = project.getEdit().getTransport().getPosition().inSeconds();
            if (lane == GlobalLanes::arrange) arrangerLane.addAt (t);
            else if (lane == GlobalLanes::markers) markerLane.addAt (t);
            else if (lane == GlobalLanes::signature) sigLane.addAt (t);
            else if (lane == GlobalLanes::chords) chordLane.addMenu();
        };
        // a clip dragged over a global lane: the lane under it, lit
        GlobalDrop::laneAt = [this] (Point<int> sp)
        {
            Component* lc[] = { &arrangerLane, &markerLane, &sigLane, &tempoTrack, &chordLane };
            for (int i = 0; i < GlobalLanes::numLanes; ++i)
                if (lc[i]->isVisible() && lc[i]->getScreenBounds().expanded (0, 2).contains (sp)) return i;
            return -1;
        };
        GlobalDrop::hover = [this] (int lane) { globalLit = lane; repaint(); };
        showTempo = GlobalLanes::shown (GlobalLanes::tempo);
        showChords = GlobalLanes::shown (GlobalLanes::chords);
        showArranger = GlobalLanes::shown (GlobalLanes::arrange);
        TempoEdit::trackShown = showTempo && GlobalLanes::isOpen();
        addAndMakeVisible (ruler);
        addAndMakeVisible (zoomSliders);
        // Word Stretch on / off (⌘F): stretch markers right on the waveform
        addAndMakeVisible (bar);
        zoomSliders.toFront (false);                     // (it stands on the bar)
        addChildComponent (flexB);                       // (its place is in the bar now)
        flexB.setButtonText ("Stretch");
        flexB.setClickingTogglesState (true);
        flexB.setToggleState (Settings::get().getBoolValue ("flexView", false), dontSendNotification);
        flexB.setTooltip (String (juce::CharPointer_UTF8 ("Word Stretch (\xe2\x8c\x98" "F): click a word on the waveform and drag it onto the beat - only that word stretches. "
                                                          "A click alone pulls it onto the nearest grid line. Shift = off the grid, double-click a marker = remove.")));
        flexB.setColour (TextButton::buttonOnColourId, P().accent);
        flexB.setColour (TextButton::textColourOnId, Colours::white);
        flexB.onClick = [this] { Prefs::S().set ("flexView", flexB.getToggleState()); repaintClips(); };
        addChildComponent (scrollPlayB);
        scrollPlayB.setToggleState (view.scrollInPlay, dontSendNotification);
        scrollPlayB.onClick = [this] { setScrollInPlay (scrollPlayB.getToggleState()); };
        // a click in the empty space under the tracks: nothing selected any more, the playhead goes there
        laneArea.onClick = [this] (const MouseEvent& e)
        {
            if (e.mods.isPopupMenu())
            {
                // right-click under the tracks: a new track, or paste
                PopupMenu m;
                m.addItem (String (CharPointer_UTF8 ("Add a Track\xe2\x80\xa6")), [this] { if (onAddTrack) onAddTrack (&addTrackButton); });
                m.addItem ("Paste at the Playhead", TrackLane::onPaste != nullptr, false, [] { if (TrackLane::onPaste) TrackLane::onPaste(); });
                m.showMenuAsync (PopupMenu::Options().withMousePosition());
                return;
            }
            project.getSelection().deselectAll();
            dropMarquee (project.getEdit(), view);
            if (Prefs::flag ("edit.clickLocates"))
                project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
            repaint();
        };
        zoomSliders.zoomH = [this] (double f) { zoomAroundPlayhead (f); };
        zoomSliders.maxTrackH = [this] { return laneArea.getHeight(); };
        addChildComponent (tempoTrack);
        addChildComponent (chordLane);
        addChildComponent (arrangerLane);
        arrangerLane.onStatus = [this] (const String& m) { if (onStatus) onStatus (m); };
        ruler.onStatus = [this] (const String& m) { if (onStatus) onStatus (m); };
        addAndMakeVisible (headerArea);
        addAndMakeVisible (laneArea);
        laneArea.painter = [this] (Graphics& g)
        {
            g.fillAll (P().lane);
            paintArrangeGrid (g, project, view, laneArea.getWidth(), laneArea.getHeight());
            // (user 2026-12-22 14:17: "the grid looks like cells there") the rows go on under the last track, a track's height each
            g.setColour (Colours::white.withAlpha (0.06f));
            for (int y = totalHeight - view.scrollY + jmax (28, view.defaultTrackH); y < laneArea.getHeight(); y += jmax (28, view.defaultTrackH))
                if (y > 0) g.fillRect (0, y - 1, laneArea.getWidth(), 1);
            if (lanes.isEmpty())        // (2026-12-26, design-39)
            {
                g.setColour (P().text2); g.setFont (FontOptions (UI::fs (13.0f)));
                g.drawText ("Drop audio or stems here, or press + for a track", laneArea.getLocalBounds(), Justification::centred);
            }
        };
        addAndMakeVisible (playhead);
        addAndMakeVisible (hScroll);
        addAndMakeVisible (vScroll);
        headerArea.addAndMakeVisible (addTrackButton);
        addTrackButton.setTooltip ("Add track (audio, instrument, bus, folder)");
        hScroll.addListener (this);
        vScroll.addListener (this);
        hScroll.setAutoHide (false);
        view.addChangeListener (this);
        project.selectionChanged.addChangeListener (this);
        project.addChangeListener (this);
        ThemeManager::get().addChangeListener (this);
        playhead.onFollow = [this] (double t)
        {
            view.startSec = jmax (0.0, t - jmin (2.0, laneArea.getWidth() * 0.1 / view.pxPerSec));       // (2026-12-26, arrange-5: zoomed in, 2 s were wider than the window)
            view.changed();
        };
        playhead.yields = [this] (int x, int y)
        {
            auto* c = laneArea.getComponentAt (x, y);
            for (auto* p = c; p != nullptr && p != &laneArea; p = p->getParentComponent())
            {
                if (dynamic_cast<AutomationLane*> (p) != nullptr) return true;
                if (dynamic_cast<ClipView*> (p) != nullptr && Prefs::flag ("edit.clickLocates")) return true;      // (2026-12-26, c3-6) every click puts the line under the mouse: the double-click and the menu are the clip's
                if (dynamic_cast<ClipView*> (p) != nullptr) { const int in = p->getLocalPoint (&laneArea, Point<int> (x, y)).x; return in < 9 || in > p->getWidth() - 9; }
            }
            return false;
        };
        // Scroll in Play: the playhead in the middle of the lanes, the song under it moves every frame; until the
        // song gets to the middle the view stays at its start (the playhead walks to the middle first)
        playhead.onScrollInPlay = [this] (double t)
        {
            const double half = laneArea.getWidth() * 0.5 / view.pxPerSec;
            double want = jmax (0.0, t - half);
            bool arrived = false;
            // (2026-12-26, user) scrolled away while playing: the view waits as with Follow. The playhead back in it, it walks to the middle and the
            // song glides on; right of the middle when the swipe ends: the view comes to it, softly
            if (view.followHeld)
            {
                const double x = view.secToX (t), w = laneArea.getWidth();
                if (x < w * 0.5 - 1.0 && ! (x >= 0.0 && view.startSec <= 0.0)) return;
                if (x > w || Time::getMillisecondCounter() - view.lookedAt < 400 || ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) return;
                view.followHeld = false;
                glideOff = view.startSec - want; arrived = true;
            }
            const auto ms = Time::getMillisecondCounter();
            if (ms - glidedAt > 200 && glidedAt != 0 && ! arrived) glideOff = 0.0;          // (stopped on the way: the next start is not late)
            glidedAt = ms;
            if (glideOff != 0.0) { glideOff *= 0.85; if (std::abs (glideOff) * view.pxPerSec < 0.5) glideOff = 0.0; want = jmax (0.0, want + glideOff); }
            if (std::abs (want - view.startSec) * view.pxPerSec < 0.5) return;       // (under half a pixel: nothing visible moves yet - the whole arrange was laid out again for it)
            view.startSec = want;
            scrollNow();
        };
        playhead.under = [this] (int x, int y) { return laneArea.getComponentAt (x, y); };
        addTrackButton.onClick = [this] { if (onAddTrack) onAddTrack (&addTrackButton); };
        view.onEdge = [this] (Point<int> now, Point<int> down, bool h, bool v) { edgeScroll (now, down, h, v); };
        attach();
    }

    ~ArrangeComponent() override
    {
        GlobalDrop::laneAt = nullptr; GlobalDrop::hover = nullptr;
        detach();
        ThemeManager::get().removeChangeListener (this);
        project.removeChangeListener (this);
        project.selectionChanged.removeChangeListener (this);
    }

    ArrangeView view;
    std::function<void (Component*)> onAddTrack;
    std::function<void (te::Clip&)> onOpenClip;
    std::function<void (te::Clip&)> onClipProperties;
    std::function<void (te::Clip&)> onCompTakes;
    std::function<void (te::Clip&)> onMatchReference;
    std::function<void (te::Clip&)> onAddClipFx;
    std::function<void (te::Clip&)> onExternalEdit;
    std::function<void (const String&)> onStatus;

    // a clip held over a global lane: the lane lit, and what letting go does
    int globalLit = -1;
    void paintOverChildren (Graphics& g) override
    {
        if (globalLit < 0) return;
        Component* lc[] = { &arrangerLane, &markerLane, &sigLane, &tempoTrack, &chordLane };
        auto r = lc[globalLit]->getBounds().toFloat();
        const auto col = GlobalLanes::colour (globalLit);
        g.setColour (col.withAlpha (0.22f)); g.fillRect (r);
        g.setColour (col); g.drawRect (r, 2.0f);
        const char* what[] = { "Let go: find the song's parts (Verse, Chorus ...)", "Let go: a marker at the clip's start",
                               "Let go: the clip's key becomes the project key", "Let go: the clip's tempo, from this bar on",
                               "Let go: the clip's chords onto the chord track" };
        g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
        const auto text = String (what[globalLit]);
        const float tw = GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 24.0f;
        Rectangle<float> pill (r.getX() + 10.0f, r.getCentreY() - 10.0f, tw, 20.0f);
        g.setColour (Colour (0xee101014)); g.fillRoundedRectangle (pill, 10.0f);
        g.setColour (Colours::white); g.drawText (text, pill, Justification::centred);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (P().lane);
        g.setColour (P().ruler);
        g.fillRect (0, Bar::H, headerW, rulerH);
        if (globalBottom > 0) { g.setColour (Colour (0xff0a0a0a)); g.fillRect (0, globalBottom - 3, getWidth(), 3); }
        g.setColour (P().line);
        g.fillRect (headerW - 1, 0, 1, getHeight());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto barR = r.removeFromTop (Bar::H);
        // (2026-12-26, design-2) a narrow bar has no room for the zoom sliders: they lay on its buttons
        const bool sliders = barR.getWidth() >= 620;
        zoomSliders.setVisible (sliders);
        bar.right = sliders ? barR.getWidth() - 184 : barR.getWidth();
        bar.setBounds (barR);
        zoomSliders.setBounds (barR.removeFromRight (184).withTrimmedRight (10).reduced (0, 5));
        auto top = r.removeFromTop (rulerH);
        top.removeFromLeft (headerW);
        ruler.setBounds (top.withTrimmedRight (2));
        // the global tracks, above the first track, in a fixed order (design/global_tracks_B.png)
        {
            globalBar.headerW = headerW;
            globalBar.setBounds (r.removeFromTop (GlobalLanes::barH));
            // (2026-12-26, app-8-13) an editor below and no room left for a track: the global lanes are folded until it closes
            int lanesH = 3 + 12;
            for (int i = 0; i < GlobalLanes::numLanes; ++i) if (GlobalLanes::shown (i)) lanesH += GlobalLanes::height (i);
            lanesFolded = editorBelow && r.getHeight() - lanesH < 60;
            const bool open = GlobalLanes::isOpen() && ! lanesFolded;
            Component* laneComps[] = { &arrangerLane, &markerLane, &sigLane, &tempoTrack, &chordLane };
            globalHeads.rows.clear();
            const int top = r.getY();
            for (int i = 0; i < GlobalLanes::numLanes; ++i)
            {
                const bool on = open && GlobalLanes::shown (i);
                laneComps[i]->setVisible (on);
                if (! on) continue;
                auto lr = r.removeFromTop (GlobalLanes::height (i));
                globalHeads.rows.push_back ({ i, lr.getY() - top, lr.getHeight() });
                laneComps[i]->setBounds (lr.withTrimmedLeft (headerW));
            }
            globalHeads.setVisible (! globalHeads.rows.empty());
            globalHeads.setBounds (0, top, headerW, r.getY() - top);
            if (! globalHeads.rows.empty()) r.removeFromTop (3);          // a dark gap before the tracks
            globalBottom = r.getY();
            globalHeads.repaint();
        }
        Rectangle<int> hScrollArea;
        vScroll.setBounds (r.removeFromRight (12));
        if (hScrollArea.isEmpty()) hScrollArea = r.removeFromBottom (12);
        hScroll.setBounds (hScrollArea.withTrimmedLeft (headerW).withTrimmedRight (hScrollArea.getBottom() > r.getBottom() ? 12 : 0));
        headerArea.setBounds (r.removeFromLeft (headerW));
        laneArea.setBounds (r);
        playhead.setBounds (laneArea.getBounds());
        layoutTracks();
    }

    float trackHAccum = 0.0f;
    Wheel::Swipe swipe;             // (2026-12-26, control-3 / 4 / 5)
    Wheel::Pixels wheelY;
    static constexpr double pxMost = 2000.0;
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        // Settings > Editing > Mouse wheel: "Zoom" swaps the plain wheel and Cmd + wheel
        const bool wheelZooms = Settings::get().getIntValue ("view.wheel", 0) == 1;
        swipe.next (e, w);
        const bool alt = swipe.mods.isAltDown(), cmd = swipe.mods.isCommandDown(), shift = swipe.mods.isShiftDown();
        const bool vertical = swipe.vertical;
        const float way = swipe.along (w);
        if (alt && vertical)
        {
            // Option + swipe up / down: track height (vertical zoom), in fine steps (Magic Mouse sends tiny deltas)
            trackHAccum += w.deltaY * 120.0f;
            if (std::abs (trackHAccum) >= 1.0f)
            {
                const int oldH = view.defaultTrackH;
                view.setAllHeights (view.defaultTrackH + (int) trackHAccum, jmax (220, laneArea.getHeight()));
                trackHAccum -= (float) (int) trackHAccum;
                // the track under the mouse stays under the mouse
                auto my = e.getEventRelativeTo (&laneArea).y;
                view.scrollY = jmax (0, (int) std::round ((view.scrollY + my) * (double) view.defaultTrackH / (double) oldH) - my);
                // never past the end of the list (one short song: the track flew off the top and the list looked empty)
                int total = 0;
                for (auto* l : lanes) if (auto* tr = l->getTrack()) total += view.heightOf (*tr);
                view.scrollY = jlimit (0, jmax (0, total + 70 - laneArea.getHeight()), view.scrollY);
            }
        }
        else if (alt || cmd != (wheelZooms && ! shift && vertical))
        {
            // Option + swipe left / right, or Cmd + wheel: horizontal zoom around the mouse, continuous — every small
            // Magic Mouse / trackpad delta zooms a little (exponential, so in and out feel the same at any zoom)
            auto mx = (double) e.getEventRelativeTo (&laneArea).x;
            auto anchor = view.xToSec (mx);
            view.pxPerSec = jlimit (0.5, pxMost, view.pxPerSec * std::exp ((double) way * ArrangeView::zoomSpeed()));
            view.startSec = jmax (0.0, anchor - mx / view.pxPerSec);
            holdFollow (true);
        }
        else if (shift || ! vertical)
        {
            view.startSec = jmax (0.0, view.startSec - (std::abs (way) > 0.0f ? way : Wheel::amount (w)) * 400.0 / view.pxPerSec);
            holdFollow();
        }
        else
        {
            const int by = wheelY.take (w.deltaY * 300.0);          // (control-3: each move was cut to whole pixels by itself, a slow swipe did nothing)
            if (by == 0) return;
            view.scrollY = jlimit (0, jmax (0, totalHeight + vScrollExtra - laneArea.getHeight()), view.scrollY - by);       // (2026-12-26, arrange-23: to the "+" under the last track, as the scroll bar)
        }
        view.changed();
    }
    // (2026-12-26, control-6) two fingers apart / together on the trackpad: the time zoom around the mouse (it did nothing)
    void mouseMagnify (const MouseEvent& e, float scale) override
    {
        if (! (scale > 0.0f)) return;
        const auto mx = (double) e.getEventRelativeTo (&laneArea).x;
        const auto anchor = view.xToSec (mx);
        view.pxPerSec = jlimit (0.5, pxMost, view.pxPerSec * scale);
        view.startSec = jmax (0.0, anchor - mx / view.pxPerSec);
        holdFollow (true);
        view.changed();
    }
    // (2026-12-26, control-7) playing with Follow on, the user looks somewhere else: the view stays there until the playhead is back in it,
    // the song is stopped, or a key moves the playhead (it was pulled back at once)
    void holdFollow (bool zoomed = false)
    {
        auto& tr = project.getEdit().getTransport();
        if (! (view.autoScroll || view.scrollInPlay) || ! tr.isPlaying()) return;
        const double x = view.secToX (tr.getPosition().inSeconds());
        if (view.scrollInPlay)          // (2026-12-26, user) every scroll by hand holds it: the next frame pulled the view back. A zoom stays around the playhead
        {
            if (zoomed && ! view.followHeld) return;
            view.lookedAt = Time::getMillisecondCounter(); glideOff = 0.0;
            const bool out = x < 0.0 || x > laneArea.getWidth();
            if (! view.followHeld) saidHeld = false;
            view.followHeld = true;
            if (! out || std::exchange (saidHeld, true)) return;
        }
        else
        {
            if (view.followHeld || (x >= 0.0 && x <= laneArea.getWidth() * 0.85)) return;
            view.followHeld = true;
        }
        if (onStatus) onStatus ("The view stays here while playing; it follows again when the playhead is back in it");
    }
    double glideOff = 0.0;          // Scroll in Play on its way back to the playhead: how far the view still is from it (seconds)
    bool saidHeld = false; uint32 glidedAt = 0;
    // (2026-12-26, control-8) a key moved the playhead, or picked a clip, out of sight: the view goes there
    void revealTime (double sec, double endSec = -1.0)
    {
        view.followHeld = false; glideOff = 0.0;
        const double w = laneArea.getWidth(), x = view.secToX (sec), x2 = endSec > sec ? view.secToX (endSec) : x;
        if (w < 10.0 || (view.scrollInPlay && project.getEdit().getTransport().isPlaying())) return;
        if (x2 >= (endSec > sec ? 8.0 : 0.0) && x <= w - 8.0) return;       // (some of it shows)
        view.startSec = jmax (0.0, sec - w * 0.1 / view.pxPerSec);
        view.changed();
    }

    // File drop from Finder / Media browser
    bool isInterestedInFileDrag (const StringArray&) override { return true; }
    void filesDropped (const StringArray& files, int x, int y) override { hideDropGhost(); dropFiles (files, x, y); }
    void fileDragMove (const StringArray&, int x, int y) override { showDropGhost (x, y); }
    void fileDragExit (const StringArray&) override { hideDropGhost(); }
    void itemDragMove (const SourceDetails& d) override { showDropGhost (d.localPosition.x, d.localPosition.y); }
    void itemDragExit (const SourceDetails&) override { hideDropGhost(); }

    // (2026-12-26, arrange-35) the mouse of a drag within 24 px of the lanes' edge, or past it: the view moves on, faster the further out. Only when
    // the drag went towards that edge (a press close to it does nothing by itself). While it is held there the drag is sent again by itself
    uint32 lastEdgeMs = 0;
    void edgeScroll (Point<int> now, Point<int> down, bool horizontal, bool vertical)
    {
        const auto a = laneArea.getScreenBounds();
        constexpr int zone = 24, meant = 8;
        auto past = [] (int p, int from, int lo, int hi) { return p > hi - zone && p - from > meant ? p - (hi - zone) : p < lo + zone && from - p > meant ? p - (lo + zone) : 0; };
        const bool gliding = view.scrollInPlay && ! view.followHeld && project.getEdit().getTransport().isPlaying();       // (the song glides by itself)
        const int px = horizontal && ! gliding ? past (now.x, down.x, a.getX(), a.getRight()) : 0;
        const int py = vertical ? past (now.y, down.y, a.getY(), a.getBottom()) : 0;
        if (px == 0 && py == 0) return;
        const auto ms = Time::getMillisecondCounter();
        const double dt = ms - lastEdgeMs > 100 ? 0.016 : (double) (ms - lastEdgeMs) * 0.001;
        lastEdgeMs = ms;
        auto speed = [] (int p) { return (p > 0 ? 1.0 : -1.0) * jmin (2400.0, 120.0 + 20.0 * std::abs (p)); };      // px a second
        const double start = view.startSec; const int scroll = view.scrollY;
        if (px != 0) view.startSec = jmax (0.0, view.startSec + speed (px) * dt / view.pxPerSec);
        if (py != 0)
        {
            edgeRest += speed (py) * dt;                       // (whole pixels; the rest is kept for the next time)
            const int whole = (int) edgeRest; edgeRest -= whole;
            view.scrollY = jlimit (0, jmax (0, totalHeight + vScrollExtra - laneArea.getHeight()), view.scrollY + whole);
        }
        if (view.startSec != start || view.scrollY != scroll) { layoutTracks(); UiPulse::poke(); }
        Component::beginDragAutoRepeat (33);
    }
    double edgeRest = 0.0;

    // (2026-12-26, arrange-24) the time a drop at x means: on the grid (Shift: free), never before the part that shows
    te::TimePosition dropTime (int x)
    {
        auto& ts = project.getEdit().tempoSequence;
        const auto t = te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (jmax (0, x - laneArea.getX()))));
        if (! view.snap || ModifierKeys::getCurrentModifiers().isShiftDown()) return t;
        return ts.toTime (te::BeatPosition::fromBeats (view.snapBeats (ts, ts.toBeats (t).inBeats())));
    }
    // (2026-12-26, arrange-37) where a dragged file will land: a line at the time on the track under the mouse (under the last track: a new one)
    void showDropGhost (int x, int y)
    {
        auto* t = dynamic_cast<te::AudioTrack*> (trackAtY (y));
        const int li = t != nullptr ? laneIndexOf (t) : -1;
        const int x0 = view.pixelX (dropTime (x).inSeconds());
        const auto row = li >= 0 ? lanes[li]->getBounds() : Rectangle<int> (0, totalHeight - view.scrollY, laneArea.getWidth(), jmax (28, view.defaultTrackH));
        dropGhost.boxes.clear();
        dropGhost.boxes.push_back ({ x0, row.getY() + 2, 90, row.getHeight() - 4 });
        if (dropGhost.getParentComponent() == nullptr) laneArea.addAndMakeVisible (dropGhost);
        dropGhost.setBounds (laneArea.getLocalBounds());
        dropGhost.toFront (false);
        dropGhost.setVisible (true);
        dropGhost.repaint();
    }
    void hideDropGhost() { dropGhost.setVisible (false); }

    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mediafile") || d.description.toString().startsWith ("maxchoice:"); }
    void itemDropped (const SourceDetails& d) override
    {
        hideDropGhost();
        if (d.description.toString().startsWith ("maxchoice:"))          // (tools-65) a plug-in or a preset out of the browser
        {
            if (auto drop = std::exchange (TrackHelpers::browserDrop(), nullptr)) drop (trackAtY (d.localPosition.y), -1, false);
            return;
        }
        StringArray files;
        if (auto desc = d.description.toString(); desc.startsWith ("mediafile:"))
            files = StringArray::fromLines (desc.fromFirstOccurrenceOf ("mediafile:", false, false));
        if (auto* ft = dynamic_cast<FileTreeComponent*> (d.sourceComponent.get()))
            for (int i = 0; i < ft->getNumSelectedFiles(); ++i)
                files.add (ft->getSelectedFile (i).getFullPathName());
        dropFiles (files, d.localPosition.x, d.localPosition.y);
    }

    te::Track* trackAtY (int y)
    {
        if (y < laneArea.getY() || y >= laneArea.getBottom()) return nullptr;       // (2026-12-26, arrange-24: a track scrolled away behind the ruler took the file)
        for (auto* l : lanes)
            if (y >= l->getY() + laneArea.getY() && y < l->getBottom() + laneArea.getY())
                return l->getTrack();
        return nullptr;
    }

    // H / G: zoom keeping the playhead where it is on screen
    void zoomAroundPlayhead (double factor)
    {
        auto play = project.getEdit().getTransport().getPosition().inSeconds();
        auto x = view.secToX (play);
        if (x < 0 || x > laneArea.getWidth()) x = laneArea.getWidth() * 0.5;
        auto anchor = view.xToSec (x);
        view.pxPerSec = jlimit (0.5, pxMost, view.pxPerSec * factor);
        view.startSec = jmax (0.0, anchor - x / view.pxPerSec);
        holdFollow();
        view.changed();
    }

    // Shift+W: a stretch marker on the audio clip under the mouse, or at the playhead on the selected clip
    void addStretchMarkerAtMouse()
    {
        auto free = ModifierKeys::getCurrentModifiers().isAltDown();
        if (auto* under = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
        {
            auto* cv = dynamic_cast<ClipView*> (under);
            if (cv == nullptr) cv = under->findParentComponentOfClass<ClipView>();
            if (cv != nullptr && isParentOf (cv))
            {
                auto p = cv->getMouseXYRelative();
                if (frozenSaid (cv->getClipRef().getTrack())) return;          // (2026-12-26, c2-6)
                if (dynamic_cast<te::WaveAudioClip*> (&cv->getClipRef()) == nullptr) { if (onStatus) onStatus ("Stretch markers go into audio clips only"); return; }      // (app-8-9)
                cv->addStretchMarkerAt ((float) p.x, free);
                return;
            }
        }
        auto play = project.getEdit().getTransport().getPosition().inSeconds();
        bool any = false;
        for (auto* lane : lanes)
            for (auto* cv : lane->getClipViews())
                if (project.getSelection().isSelected (&cv->getClipRef()))
                {
                    if (frozenSaid (cv->getClipRef().getTrack())) { any = true; continue; }
                    auto pos = cv->getClipRef().getPosition();
                    if (pos.time.contains (te::TimePosition::fromSeconds (play)) && dynamic_cast<te::WaveAudioClip*> (&cv->getClipRef()) != nullptr)
                    { cv->addStretchMarkerAt ((float) ((play - pos.getStart().inSeconds()) * view.pxPerSec), free); any = true; }
                }
        if (! any && onStatus) onStatus ("Put the mouse on an audio clip, or the playhead into the selected one");       // (2026-12-26, app-8-9)
    }

    void zoomTracks (double factor)
    {
        view.setAllHeights ((int) std::round (view.defaultTrackH * factor), jmax (220, laneArea.getHeight()));
        view.changed();
    }

    void repaintClips() { for (auto* l : lanes) l->repaintClips(); }

    void zoomToFit()
    {
        auto len = jmax (8.0, project.getEdit().getLength().inSeconds());
        view.startSec = 0;
        view.pxPerSec = jmax (0.5, (laneArea.getWidth() - 20) / len);      // (never 0 or negative: a very narrow window)
        view.changed();
    }

    // shows this time range across the arrange area (with a little air on both sides)
    void zoomToRange (double start, double end)
    {
        auto len = jmax (0.25, end - start);
        auto pad = len * 0.04;
        view.pxPerSec = jlimit (0.5, pxMost, (laneArea.getWidth() - 20) / (len + 2 * pad));       // (2026-12-26, control-9: the same limits as every other zoom; a long song did not fit, and the next wheel jumped)
        view.startSec = jmax (0.0, start - pad);
        view.changed();
    }

    // (2026-12-26, mixer-27) the menu of a track's header, opened from the mixer; false when it has no header (hidden here)
    bool showTrackMenu (te::Track& t, Component& from, std::function<void()> renameThere)
    {
        for (auto* h : headers) if (h->getTrack() == &t) { h->showMenuFrom (from, std::move (renameThere)); return true; }
        return false;
    }
    void scrollToTrack (te::Track* t)
    {
        for (auto* l : lanes)
            if (l->getTrack() == t)
            {
                auto top = l->getY() + view.scrollY;
                if (top < view.scrollY) view.scrollY = top;
                else if (top + l->getHeight() > view.scrollY + laneArea.getHeight()) view.scrollY = top + l->getHeight() - laneArea.getHeight();
                view.changed();
            }
    }

private:
    Project& project;
    Ruler ruler;

    //==============================================================================
    // The arrange's own bar (user 2026-12-22 14:21): its menus, the views of the tracks, the tool, snap and zoom. What a button
    // does is the main window's business (run / ticked / menu are set there), so every one is also a normal command.
    class Bar : public Component, public SettableTooltipClient, private Timer
    {
        UiPulse::Follower pulseFollower { *this };
    public:
        std::function<void (const String&)> run;
        std::function<bool (const String&)> ticked;
        std::function<PopupMenu (const String&)> menu;
        std::function<String()> gridText;
        static constexpr int H = 34;
        Bar() { setRepaintsOnMouseActivity (true); }
        void visibilityChanged() override { if (isVisible()) startTimerHz (6); else stopTimer(); }
        int right = 0;                      // where the zoom sliders begin

        void resized() override { layout(); }
        void paint (Graphics& g) override
        {
            auto& c = P();
            g.fillAll (c.bg1);
            g.setColour (c.bg0); g.fillRect (0, getHeight() - 1, getWidth(), 1);
            const auto mouse = getMouseXYRelative();
            for (auto& gr : groups) { g.setColour (c.bg3); g.fillRoundedRectangle (gr.toFloat(), 6.0f); }
            for (auto& it : items)
            {
                const bool on = ticked && ! it.isMenu && ticked (it.id);
                const bool hot = isMouseOver() && it.r.contains (mouse);
                if (on) { g.setColour (c.accent); g.fillRoundedRectangle (it.r.toFloat(), 6.0f); }
                else if (hot) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (it.r.toFloat(), 6.0f); }
                if (it.line && ! on) { g.setColour (Colours::black.withAlpha (0.35f)); g.fillRect (it.r.getX(), it.r.getY() + 5, 1, it.r.getHeight() - 10); }
                g.setColour (on ? Colours::white : hot ? Colours::white : c.text);
                auto r = it.r;
                if (it.isMenu)
                {
                    const auto a = r.removeFromRight (20).toFloat();
                    Path p; p.startNewSubPath (a.getX() + 4.0f, a.getCentreY() - 1.5f); p.lineTo (a.getX() + 7.5f, a.getCentreY() + 2.0f); p.lineTo (a.getX() + 11.0f, a.getCentreY() - 1.5f);
                    g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
                    g.setFont (FontOptions (UI::fs (12.0f)));
                    g.drawText (it.id == "grid" && gridText ? gridText() : it.text, r.withTrimmedLeft (10), Justification::centredLeft, false);
                }
                else g.strokePath (icon (it.id), PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded),
                                   AffineTransform::translation ((float) r.getCentreX() - 9.0f, (float) r.getCentreY() - 9.0f));
            }
            if (snapLabel > 0) { g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f))); g.drawText ("Snap:", snapLabel, 0, 40, getHeight() - 1, Justification::centredRight); }
        }
        void mouseDown (const MouseEvent& e) override
        {
            for (auto& it : items)
                if (it.r.contains (e.getPosition()))
                {
                    if (it.isMenu) { if (menu) menu (it.id).showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (it.r))); }
                    else if (run && ! e.mods.isPopupMenu()) run (it.id);
                    repaint();
                    return;
                }
        }
        void mouseMove (const MouseEvent& e) override
        {
            for (auto& it : items) if (it.r.contains (e.getPosition())) { setTooltip (it.tip); return; }
            setTooltip ({});
        }

    private:
        struct Item { String id, text, tip; bool isMenu, line; Rectangle<int> r; };
        std::vector<Item> items;
        std::vector<Rectangle<int>> groups;
        int snapLabel = 0;
        String last;
        void timerCallback() override
        {
            String k; if (ticked) for (auto& it : items) if (! it.isMenu) k << (ticked (it.id) ? "1" : "0");
            if (gridText) k << gridText();
            if (k != last) { last = k; repaint(); }
        }
        void layout()
        {
            items.clear(); groups.clear(); snapLabel = 0;
            const int y = 5, h = getHeight() - 11;
            auto group = [&] (int x, std::vector<Item> list)
            {
                const int x0 = x;
                for (size_t i = 0; i < list.size(); ++i)
                {
                    auto it = list[i];
                    const int w = it.isMenu ? GlyphArrangement::getStringWidthInt (Font (FontOptions (UI::fs (12.0f))), it.text) + 34 : 32;
                    it.r = { x, y, w, h }; it.line = i > 0; x += w;
                    items.push_back (it);
                }
                groups.push_back ({ x0, y, x - x0, h });
                return x + 8;
            };
            int x = group (8, { { "edit", "Edit", "", true, false, {} }, { "functions", "Functions", "", true, false, {} }, { "view", "View", "", true, false, {} } });
            // (2026-12-26, left-7) snap is always there: with the browser open on a small screen the playhead's two buttons give way first,
            // then automation / Word Stretch, then the global tracks (all of them are in the View and Track menus and have keys)
            const int pair = 32 * 2 + 8, snapW = 32 + GlyphArrangement::getStringWidthInt (Font (FontOptions (UI::fs (12.0f))), "1/16 bars") + 34 + 4;
            const int pairs = jlimit (0, 3, ((right > 0 ? right : getWidth()) - x - snapW) / pair);
            if (pairs > 0) x = group (x, { { "globals", "", "Global tracks: tempo, chords, markers... on / off (Shift+G)", false, false, {} }, { "tall", "", "Tall tracks / normal tracks", false, false, {} } });
            if (pairs > 1) x = group (x, { { "automation", "", "Automation on the tracks", false, false, {} }, { "stretch", "", String (CharPointer_UTF8 ("Word Stretch (\xe2\x8c\x98" "F): drag a word onto the beat")), false, false, {} } });
            if (pairs > 2) x = group (x, { { "follow", "", "The view follows the playhead (F)", false, false, {} }, { "scroll", "", "Scroll in Play: the playhead stays in the middle, the song glides under it. Scrolled away, the view waits until the playhead is back in it", false, false, {} } });
            // (2026-12-26, design-3) snap with the grid first: he needs it more often than the tools. What finds no place goes in this
            // order: more, the Cmd tool, the tool, the two fits, snap
            int end = right > 0 ? right : getWidth();
            auto textW = [] (const String& t) { return GlyphArrangement::getStringWidthInt (Font (FontOptions (UI::fs (12.0f))), t) + 34; };
            if (const int gw = 32 + textW ("1/16 bars"); end - x >= gw + 4)
            {
                if (end - x > gw + 46 + 72 + 100) { snapLabel = x; x += 46; }          // ("Snap:" only where there is room)
                x = group (x, { { "snap", "", "Snap to the grid on / off", false, false, {} }, { "grid", "1/16 bars", "The grid", true, false, {} } });
            }
            if (end - x >= 72)      // from the right: the zoom sliders' place, the two fits
            {
                end -= 72;
                group (end, { { "fitsel", "", "Zoom to the selection", false, false, {} }, { "fitall", "", "The whole song on the screen", false, false, {} } });
            }
            const String cmdTool (CharPointer_UTF8 ("\xe2\x8c\x98 tool")), more (CharPointer_UTF8 ("\xe2\x8b\xaf"));
            if (end - x >= textW ("Pointer") + 8) x = group (x, { { "tool", "Pointer", "The tool: Smart (the place on a clip picks the job) or a plain pointer", true, false, {} } }); else return;
            if (end - x >= textW (cmdTool) + 8) x = group (x, { { "cmdtool", cmdTool, "What a drag on a clip does while Cmd is held", true, false, {} } }); else return;
            if (end - x >= textW (more) + 8) group (x, { { "more", more, "How clips and tracks behave", true, false, {} } });
        }
        static Path icon (const String& id)
        {
            const char* d = id == "globals" ? "M3 4h12M3 7.500h12M3 11h5M3 14h5M11 11h4M11 14h4" : id == "tall" ? "M3 3.500h12v4.500h-12zM3 10h12v4.500h-12z"
                          : id == "automation" ? "M2 13h3l6-8h5M5 13m-1.5 0a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0 -3 0"
                          : id == "stretch"    ? "M3 4v10l5-5zM15 4v10l-5-5z"
                          : id == "follow"     ? "M9 3v12M3 9h3M4.5 7L6.500 9l-2 2M15 9h-3M13.500 7l-2 2 2 2"
                          : id == "scroll"     ? "M9 3v12M6 9H2M4 7L2 9l2 2M16 9h-4"
                          : id == "snap"       ? "M9 3v5M5.600 5.200a5 5 0 1 0 6.800 0"
                          : id == "fitsel"     ? "M4 3h10M4 15h10M9 5.500v7M7 7.500l2-2 2 2M7 10.500l2 2 2-2"
                                               : "M3 4v10M15 4v10M5.500 9h7M7.500 7l-2 2 2 2M10.500 7l2 2-2 2";
            return Drawable::parseSVGPath (d);
        }
    };

    // top right, like Logic: waveform zoom. Drag up / down = bigger / smaller, click = on / off, double-click = reset
    // Logic-style zoom: a horizontal (time) and a vertical (track height) slider at the top right
    struct ZoomSliders : public Component, public SettableTooltipClient, private ChangeListener
    {
        ZoomSliders (ArrangeView& v) : view (v) { view.addChangeListener (this); }
        ~ZoomSliders() override { view.removeChangeListener (this); }
        std::function<void (double factor)> zoomH;       // zooms around the playhead
        std::function<int()> maxTrackH;

        static constexpr double pxMin = 0.5, pxMax = 2000.0;
        double hPos() const { return std::log (view.pxPerSec / pxMin) / std::log (pxMax / pxMin); }
        double vPos() const { return jlimit (0.0, 1.0, std::log (view.defaultTrackH / 28.0) / std::log (maxH() / 28.0)); }
        int maxH() const { return maxTrackH ? jmax (220, maxTrackH()) : 220; }

        Rectangle<float> part (int i) const
        {
            auto r = getLocalBounds().toFloat();
            auto w = r.getWidth() / 2.0f;
            return Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced (3.0f, 0.0f);
        }
        Rectangle<float> trackOf (int i) const { auto p = part (i); return p.withTrimmedLeft (14.0f); }

        void paint (Graphics& g) override
        {
            auto& c = P();
            for (int i = 0; i < 2; ++i)
            {
                auto p = part (i);
                // icon: <-> or a stack of lanes
                auto ic = p.removeFromLeft (12.0f).withSizeKeepingCentre (11.0f, 11.0f);
                g.setColour (c.text2);
                if (i == 0)
                {
                    Path a; a.startNewSubPath (ic.getX(), ic.getCentreY()); a.lineTo (ic.getRight(), ic.getCentreY());
                    g.strokePath (a, PathStrokeType (1.2f));
                    Path h; h.addTriangle (ic.getX(), ic.getCentreY(), ic.getX() + 3.5f, ic.getCentreY() - 3.0f, ic.getX() + 3.5f, ic.getCentreY() + 3.0f);
                    h.addTriangle (ic.getRight(), ic.getCentreY(), ic.getRight() - 3.5f, ic.getCentreY() - 3.0f, ic.getRight() - 3.5f, ic.getCentreY() + 3.0f);
                    g.fillPath (h);
                }
                else
                    for (int k = 0; k < 3; ++k) g.fillRoundedRectangle (ic.getX() + 1.0f, ic.getY() + 1.0f + (float) k * 3.6f, ic.getWidth() - 2.0f, 2.2f, 1.0f);
                auto t = trackOf (i);
                auto line = t.withSizeKeepingCentre (t.getWidth() - 8.0f, 3.0f);
                g.setColour (c.bg0); g.fillRoundedRectangle (line, 1.5f);
                auto v = (float) (i == 0 ? hPos() : vPos());
                g.setColour (c.neutralFill); g.fillRoundedRectangle (line.withWidth (line.getWidth() * v), 1.5f);
                auto x = line.getX() + line.getWidth() * v;
                g.setColour (Colours::white); g.fillEllipse (x - 5.0f, line.getCentreY() - 5.0f, 10.0f, 10.0f);
                g.setColour (Colours::black.withAlpha (0.35f)); g.drawEllipse (x - 5.0f, line.getCentreY() - 5.0f, 10.0f, 10.0f, 1.0f);
            }
        }

        void set (int i, float x)
        {
            auto t = trackOf (i).reduced (4.0f, 0.0f);
            auto v = jlimit (0.0, 1.0, (double) ((x - t.getX()) / t.getWidth()));
            if (i == 0)
            {
                auto target = pxMin * std::pow (pxMax / pxMin, v);
                if (zoomH) zoomH (target / view.pxPerSec);
            }
            else
            {
                view.setAllHeights ((int) std::round (28.0 * std::pow (maxH() / 28.0, v)), maxH());
                view.changed();
            }
        }
        void mouseDown (const MouseEvent& e) override { active = e.position.x < getWidth() / 2.0f ? 0 : 1; set (active, e.position.x); }
        void mouseDrag (const MouseEvent& e) override { set (active, e.position.x); }
        void mouseDoubleClick (const MouseEvent& e) override
        {
            if (e.position.x < getWidth() / 2.0f) { if (zoomH) zoomH (40.0 / view.pxPerSec); }
            else { view.defaultTrackH = 62; view.heights.clear(); view.changed(); }
        }
        void mouseMove (const MouseEvent& e) override
        {
            setTooltip (e.position.x < getWidth() / 2.0f ? "Horizontal zoom (Cmd + Left / Right, Cmd + wheel, two fingers apart / together). Double-click: reset"
                                                          : "Vertical zoom: track height (Cmd + Up / Down, Option + wheel). Double-click: reset");
        }
        void changeListenerCallback (ChangeBroadcaster*) override { repaint(); }
        ArrangeView& view;
        int active = 0;
    };
    ZoomSliders zoomSliders { view };
public:
    Bar bar;
private:
    TextButton flexB;
    // Scroll in Play on / off (the icon: the playhead with the song moving under it)
    struct ScrollPlayButton : public Button
    {
        ScrollPlayButton() : Button ("Scroll in Play") { setClickingTogglesState (true); setTooltip ("Scroll in Play: while playing, the playhead stays in the middle and the song glides under it. Scrolled away, the view waits until the playhead is back in it"); }
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = getToggleState();
            g.setColour (on ? P().accent : P().bg3.withAlpha (over ? 1.0f : 0.8f)); g.fillRoundedRectangle (r, 5.0f);
            auto ink = on ? Colour (0xff1a1a1a) : P().text2;
            if (down) ink = ink.withAlpha (0.7f);
            g.setColour (ink);
            const float cx = r.getCentreX(), cy = r.getCentreY();
            g.fillRect (cx - 0.75f, r.getY() + 4.0f, 1.5f, r.getHeight() - 8.0f);          // the playhead
            Path a;                                                                       // the song moving left
            a.startNewSubPath (cx - 4.0f, cy); a.lineTo (cx - 9.0f, cy);
            a.startNewSubPath (cx - 7.0f, cy - 2.5f); a.lineTo (cx - 9.5f, cy); a.lineTo (cx - 7.0f, cy + 2.5f);
            a.startNewSubPath (cx + 9.0f, cy); a.lineTo (cx + 4.0f, cy);
            g.strokePath (a, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    } scrollPlayB;
public:
    // a scroll this frame: every view listener now (not on the next message - that would lag a frame behind)
    void scrollNow()
    {
        const auto t0 = Time::getMillisecondCounterHiRes();
        view.sendSynchronousChangeMessage();
        scrollCost = scrollCost * 0.9 + (Time::getMillisecondCounterHiRes() - t0) * 0.1;
    }
public:
    double scrollCost = 0.0;            // ms a scroll takes (averaged; tests)
    void setScrollInPlay (bool on)
    {
        view.scrollInPlay = on; view.followHeld = false; glideOff = 0.0;
        if (Prefs::flag ("view.scrollInPlay") != on) Prefs::S().set ("view.scrollInPlay", on);
        scrollPlayB.setToggleState (on, dontSendNotification);
    }
private:
public:
    void syncFlexButton() { flexB.setToggleState (Settings::get().getBoolValue ("flexView", false), dontSendNotification); }
private:
    Component headerArea;
    ArrangeGridArea laneArea;     // the grid continues under the last track
    PlayheadOverlay playhead;
    TempoTrack tempoTrack;
public:
    ChordLane chordLane;
    ArrangerLane arrangerLane;
    MarkerLane markerLane;
    SignatureLane sigLane;
    GlobalBar globalBar;
    GlobalHeads globalHeads;
    int globalBottom = 0;
    // a lane switched on from a menu or a command: on, and the global tracks open
    void setGlobalLane (int lane, bool b) { GlobalLanes::setShown (lane, b); if (b) GlobalLanes::setOpen (true); globalChanged(); }
    void toggleGlobal()
    {
        GlobalLanes::setOpen (! GlobalLanes::isOpen()); globalChanged();
        if (GlobalLanes::isOpen() && lanesFolded && onStatus) onStatus ("The global tracks have no room until the editor below is closed");
    }
    bool editorBelow = false, lanesFolded = false;          // (app-8-13) set by the main window before it gives the arrange its place
    void globalChanged()
    {
        showTempo = GlobalLanes::shown (GlobalLanes::tempo);
        showChords = GlobalLanes::shown (GlobalLanes::chords);
        showArranger = GlobalLanes::shown (GlobalLanes::arrange);
        TempoEdit::trackShown = showTempo && GlobalLanes::isOpen();
        ruler.repaint(); globalBar.repaint();
        resized(); repaint();
    }
    bool showArranger = false;
    void setShowArranger (bool b) { setGlobalLane (GlobalLanes::arrange, b); }
public:
    bool showTempo = false;
    void setShowTempo (bool b) { setGlobalLane (GlobalLanes::tempo, b); }
    void showColourPaletteForSelected()
    {
        for (auto* h : headers)
            if (h->getTrack() == project.selectedTrack.get()) { h->showPalette(); return; }
    }
    bool showChords = false;
    void setShowChords (bool b) { setGlobalLane (GlobalLanes::chords, b); }
    // (Quick Look picture) where the tracks end, in this component: below the last one there is only empty space
    int tracksBottom() const { return laneArea.getY() + totalHeight - view.scrollY; }
    int lanesLeft() const    { return laneArea.getX(); }
    int lanesWidth() const   { return laneArea.getWidth(); }
private:
    ScrollBar hScroll { false }, vScroll { true };
    UI::FlatButton addTrackButton { "+" };
    OwnedArray<TrackHeader> headers;
public:
    void refreshKeyTips() { for (auto* h : headers) h->refreshKeyTips(); }          // (2026-12-26, app-8-16)
    void debugTrackMenu (int i) { if (isPositiveAndBelow (i, headers.size())) headers[i]->debugMenu(); }
private:
    OwnedArray<TrackLane> lanes;
    ValueTree watched;
    int totalHeight = 0, vScrollExtra = 0;
    static constexpr int headerW = 340, rulerH = 42;

    void attach()
    {
        detach();
        if (project.getEditPtr() == nullptr) return;
        watched = project.getEdit().state;
        watched.addListener (this);
        if (shownEdit != project.getEditPtr()) { shownEdit = project.getEditPtr(); readView(); }
        rebuildTracks();
    }

    // (2026-12-26, arrange-14) the heights, the closed folders, the zoom and the place belong to the project: read when another one is shown
    // (they stayed from the project before), written into it right before it is saved (not an edit: no undo, no "unsaved" mark)
    void readView()
    {
        auto& e = project.getEdit();
        view.heights.clear(); view.collapsed.clear(); view.clearMarquee();
        view.scrollY = (int) e.state.getProperty ("maxViewScroll", 0);
        view.startSec = (double) e.state.getProperty ("maxViewStart", 0.0);
        view.pxPerSec = (double) e.state.getProperty ("maxViewZoom", view.pxPerSec);
        for (auto* t : te::getAllTracks (e))
        {
            if (const int h = t->state.getProperty ("maxHeight", 0); h >= 28) view.heights[t->itemID] = h;
            if ((bool) t->state.getProperty ("maxClosed", false)) view.collapsed.insert (t->itemID);
        }
        view.scrollY = jmax (0, view.scrollY);
        view.sanitise();
        view.sendChangeMessage();
    }

public:
    te::Edit* shownEdit = nullptr;          // the edit the view belongs to (cleared before it goes)
    void storeView()
    {
        if (project.getEditPtr() == nullptr || shownEdit != project.getEditPtr()) return;
        auto& e = project.getEdit();
        const bool wasClean = ! e.hasChangedSinceSaved();
        e.state.setProperty ("maxViewScroll", view.scrollY, nullptr);
        e.state.setProperty ("maxViewStart", view.startSec, nullptr);
        e.state.setProperty ("maxViewZoom", view.pxPerSec, nullptr);
        for (auto* t : te::getAllTracks (e))
        {
            if (auto it = view.heights.find (t->itemID); it != view.heights.end()) t->state.setProperty ("maxHeight", it->second, nullptr);
            else t->state.removeProperty ("maxHeight", nullptr);
            if (view.collapsed.count (t->itemID) != 0) t->state.setProperty ("maxClosed", true, nullptr);
            else t->state.removeProperty ("maxClosed", nullptr);
        }
        if (wasClean) e.resetChangedStatus();
    }
    void detach()
    {
        if (watched.isValid()) watched.removeListener (this);
        watched = {};
        headers.clear(); lanes.clear();
    }

    // a new track was made from a dropped audio file (the AI names / colours it)
    std::function<void (te::AudioTrack&)> onTrackFromDrop;

    // several files at once: asks how to place them (like Reaper's "Insert Multiple Media Items")
    enum class MultiDrop { separateTracks = 0, sequential = 1, lanes = 2, drumKit = 3, sampler = 4 };

    struct MultiDropPanel : public Component
    {
        MultiDropPanel (std::function<void (int)> done) : onDone (std::move (done))
        {
            const char* labels[] = { "Same time position on separate tracks", "Sequential time positions on a single track",
                                     "Same time position in fixed lanes on a single track (takes)",
                                     "A Drum Kit track: one sound per key (from C1)",
                                     "A Sampler track: the first sound played across the keys" };
            auto last = Settings::get().getIntValue ("dropMulti", 0);
            for (int i = 0; i < 5; ++i)
            {
                auto* b = opts.add (new ToggleButton (labels[i]));
                b->setRadioGroupId (41);
                b->setToggleState (i == last, dontSendNotification);
                addAndMakeVisible (b);
            }
            for (auto* b : { &ok, &cancel }) addAndMakeVisible (b);
            ok.onClick = [this] { finish (true); };
            cancel.onClick = [this] { finish (false); };
            ok.setButtonText ("OK"); cancel.setButtonText ("Cancel");
            setSize (440, 224);
        }
        void paint (Graphics& g) override { g.fillAll (P().bg2); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (18, 14);
            for (auto* b : opts) { b->setBounds (r.removeFromTop (26)); r.removeFromTop (2); }
            auto row = r.removeFromBottom (28);
            cancel.setBounds (row.removeFromRight (90));
            row.removeFromRight (8);
            ok.setBounds (row.removeFromRight (90));
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::returnKey) { finish (true); return true; }
            if (k == KeyPress::escapeKey) { finish (false); return true; }
            return false;
        }
        void finish (bool accepted)
        {
            int choice = -1;
            if (accepted)
                for (int i = 0; i < opts.size(); ++i) if (opts[i]->getToggleState()) choice = i;
            if (choice >= 0) Settings::get().setValue ("dropMulti", choice);
            auto cb = onDone;
            if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0);
            if (cb && choice >= 0) MessageManager::callAsync ([cb, choice] { cb (choice); });
        }
        std::function<void (int)> onDone;
        OwnedArray<ToggleButton> opts;
        UI::FlatButton ok { "OK" }, cancel { "Cancel" };
    };

    // (2026-12-26, ideas-B 1) a folder: a song's stems and MIDI, on new tracks from the project's start (SongFolder.h)
    void dropSongFolder (const StringArray& paths)
    {
        auto say = [this] (const String& t) { if (onStatus) onStatus (t); };
        auto& edit = project.getEdit();
        if (edit.getTransport().isRecording()) { say ("Stop the recording first"); return; }
        auto plan = SongFolder::read (project.engine, paths);
        const int n = (int) (plan.audio.size() + plan.midi.size());
        if (plan.empty()) { say ("No audio or MIDI in that folder (or its Stems / MIDI folders)"); return; }
        if (n > SongFolder::mostFiles) { say (String (n) + " files are not one song (up to " + String (SongFolder::mostFiles) + "): use the Browser"); return; }
        auto put = [sp = Component::SafePointer<ArrangeComponent> (this), plan, serial = project.editSerial] (bool mute, bool tempo)
        {
            if (sp == nullptr || sp->project.getEditPtr() == nullptr || sp->project.editSerial != serial) return;
            if (sp->project.getEdit().getTransport().isRecording()) { if (sp->onStatus) sp->onStatus ("Stop the recording first"); return; }
            te::AudioTrack* first = nullptr; StringArray notes;
            const auto msg = SongFolder::place (sp->project.getEdit(), plan, mute, tempo, notes, &first);
            if (first != nullptr) sp->project.selectTrack (first);
            if (sp->onStatus) sp->onStatus (msg);
            sp->repaintClips(); sp->repaint();
            if (! notes.isEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Song Folder", notes.joinIntoString ("\n\n").substring (0, 1500),
                                                                         {}, nullptr, ModalCallbackFunction::create ([] (int) {}));       // (with a callback it does not wait inside the drop)
        };
        bool mute = false;
        const auto ask = SongFolder::question (edit, plan, mute);
        if (ask.isEmpty()) { put (false, SongFolder::oldTracks (edit, false).isEmpty()); return; }
        AlertWindow::showYesNoCancelBox (MessageBoxIconType::QuestionIcon, "Song Folder", ask, mute ? "Mute Them" : "Set " + SongFolder::bpmText (plan.bpm), mute ? "Leave Them" : "Keep the Tempo", "Cancel", nullptr,
            ModalCallbackFunction::create ([put, mute] (int r) { if (r == 1) put (mute, true); else if (r == 2) put (false, false); }));
    }

    void dropFiles (const StringArray& files, int x, int y)
    {
        if (SongFolder::hasFolder (files)) { dropSongFolder (files); return; }
        auto& edit = project.getEdit();
        StringArray audio, midi;
        for (auto& path : files)
        {
            if (File (path).hasFileExtension ("mid;midi")) midi.add (path);
            else if (te::AudioFile (edit.engine, File (path)).isValid()) audio.add (path);
        }
        const auto t = dropTime (x);
        te::Track::Ptr target (dynamic_cast<te::AudioTrack*> (trackAtY (y)));
        if (const int skipped = files.size() - audio.size() - midi.size(); skipped > 0 && onStatus)       // (2026-12-26, arrange-37)
            onStatus (String (skipped) + (skipped == 1 ? " file" : " files") + " skipped: not audio or MIDI");
        // (2026-12-26, ideas-B) MIDI and audio together: two questions stood on top of each other. The audio's comes when the MIDI's is answered (or closed)
        auto audioNow = [sp = Component::SafePointer<ArrangeComponent> (this), audio, target, t, serial = project.editSerial]
        {
            if (sp == nullptr || audio.isEmpty() || sp->project.editSerial != serial) return;
            sp->dropAudio (audio, target != nullptr && target->state.getParent().isValid() ? target : te::Track::Ptr(), t);
        };
        if (midi.isEmpty() || ! dropMidi (midi, x, y, audioNow)) audioNow();
    }

    void dropAudio (const StringArray& audio, te::Track::Ptr target, te::TimePosition t)
    {
        if (audio.size() == 1 || forcedDropMode >= 0)
        {
            placeFiles (audio, target, t, (MultiDrop) jmax (0, forcedDropMode));
            return;
        }
        auto* panel = new MultiDropPanel ([sp = Component::SafePointer<ArrangeComponent> (this), audio, target, t] (int choice)
        {
            if (sp != nullptr) sp->placeFiles (audio, target, t, (MultiDrop) choice);
        });
        DialogWindow::LaunchOptions o;
        o.content.setOwned (panel);
        o.dialogTitle = "Insert Multiple Media Items";
        o.dialogBackgroundColour = P().bg2;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.componentToCentreAround = this;
        o.launchAsync();
    }

    // (2026-11-27) MIDI files: each one a clip at the drop position, on the instrument track under the pointer, else on a new
    // instrument track (its sound is then picked, as for any new instrument track)
    std::function<te::AudioTrack* (const String&)> onNewInstrumentTrack;
    std::function<te::AudioTrack* (const String&)> onNewPartTrack;       // (midi-24: the same without the search for its sound)
    int midiDropMode = -1;       // -1 ask when a file has several parts, 0 all on one track, 1 a track per part
    // (2026-12-26, midi-24) a file with several parts (piano, bass, drums ...) went onto one instrument
    bool askMidiParts (const StringArray& midi, int x, int y, std::function<void()> then)
    {
        size_t most = 0;
        for (auto& m : midi) if (const auto n = MidiImport::partsOf (File (m)).size(); n > most) most = n;
        if (most < 2) return false;
        PopupMenu menu;
        menu.addSectionHeader (String ((int) most) + " parts in this MIDI file");
        menu.addItem (2, "One track per part");
        menu.addItem (1, "All on one track");
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [sp = Component::SafePointer<ArrangeComponent> (this), midi, x, y, then] (int r)
        {
            if (sp == nullptr) return;
            if (r > 0) { const ScopedValueSetter<int> chosen (sp->midiDropMode, r - 1); sp->dropMidi (midi, x, y); }
            if (then) then();
        });
        return true;
    }
    int dropMidiParts (const File& f, double beat, String& msg)
    {
        int made = 0;
        for (auto& p : MidiImport::partsOf (f))
        {
            auto* trk = onNewPartTrack ? onNewPartTrack (p.name) : nullptr;
            if (trk == nullptr) continue;
            auto r = MidiImport::intoTrack (*trk, f, beat, 0, p.channel, p.name, p.track);
            if (r.clip != nullptr) { r.clip->setColour (TrackHelpers::colourOf (*trk)); ++made; }
            else msg = r.error;
        }
        if (made > 0) msg = f.getFileNameWithoutExtension() + ": " + String (made) + " parts on " + String (made) + " new tracks - give each its instrument";
        return made;
    }
    // true: it asks first, and calls `then` when that is done
    bool dropMidi (const StringArray& midi, int x, int y, std::function<void()> then = {})
    {
        if (midiDropMode < 0 && forcedDropMode < 0 && askMidiParts (midi, x, y, then)) return true;
        auto& edit = project.getEdit();
        if (auto* on = dynamic_cast<te::AudioTrack*> (trackAtY (y)); midiDropMode != 1 && on != nullptr && TrackHelpers::findInstrument (on) != nullptr && frozenSaid (on)) return false;
        edit.getUndoManager().beginNewTransaction ("Insert MIDI");
        const double beat = edit.tempoSequence.toBeats (dropTime (x)).inBeats();
        Array<te::Clip::Ptr> made;
        String msg;
        for (int i = 0; i < midi.size(); ++i)
        {
            File f (midi[i]);
            if (midiDropMode == 1 && MidiImport::partsOf (f).size() > 1) { dropMidiParts (f, beat, msg); continue; }
            auto* under = dynamic_cast<te::AudioTrack*> (trackAtY (y));
            te::AudioTrack* trk = (i == 0 && under != nullptr && TrackHelpers::findInstrument (under) != nullptr) ? under : nullptr;
            if (trk == nullptr && onNewInstrumentTrack) trk = onNewInstrumentTrack (f.getFileNameWithoutExtension());
            if (trk == nullptr) continue;
            auto r = MidiImport::intoTrack (*trk, f, beat);
            if (r.clip != nullptr)
            {
                made.add (te::Clip::Ptr (r.clip));
                r.clip->setColour (TrackHelpers::colourOf (*trk));
                msg = f.getFileNameWithoutExtension() + ": " + String (r.notes) + " notes, " + String (roundToInt (r.bars)) + " bars"
                      + (r.fileBpm > 0 ? ", the file's tempo is " + String (r.fileBpm, 1) + " BPM" : String());
            }
            else msg = r.error;
        }
        cutUnder (made, {});       // (2026-12-26, arrange-19)
        if (onStatus && msg.isNotEmpty()) onStatus (msg);
        repaintClips(); repaint();
        return false;
    }

    int forcedDropMode = -1;     // tests: skip the question

    // a new audio track after `after` (or at the end)
    te::AudioTrack* newAudioTrack (te::Track* after, const String& name)
    {
        auto& edit = project.getEdit();
        auto nt = after != nullptr ? edit.insertNewAudioTrack (te::TrackInsertPoint (*after, false), nullptr)
                                   : edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (nt == nullptr) return nullptr;
        nt->setName (name);
        TrackHelpers::addDefaultEq (edit, nt.get());
        nt->setColour (TrackPalette::forNewTrack (name, lanes.size()));
        return nt.get();
    }

    // what a dropped file is (its tempo, its key, what plays in it) is found on a background thread; only the result is
    // applied here. (2026-12-22, perf.log: this was the commonest stop of the window - the pitch tracker ran on the
    // interface thread after every insert.) Ids, not pointers: the project may be another one when it is done.
    std::function<void (const String& name, std::function<void()> work, std::function<void()> done)> runInBackground;
    std::function<void (const File&)> listenTo;          // AI::classify (it keeps what it heard)
    // (2026-12-26, ideas-B) audio of another tempo than the song's lay on the grid without a word: what the files of one drop sound like, said once when all
    // of them were listened to. Nothing is changed, no question
    struct DropTempo
    {
        struct Found { double bpm; bool named; };
        int left = 0;
        double at = 0;
        std::vector<Found> found;
        // the tempo they show: written in a name, else heard plainly in the only file or alike in two (half and double count as the same)
        double agreed (int files) const
        {
            for (auto& f : found) if (f.named) return f.bpm;
            for (auto& f : found)
            {
                int n = 0;
                for (auto& o : found) if (sameTempo (f.bpm, o.bpm)) ++n;
                if (n >= jmin (2, files)) return f.bpm;
            }
            return 0;
        }
        static bool sameTempo (double a, double b)
        {
            for (double k : { 0.5, 1.0, 2.0 }) if (std::abs (a * k / b - 1.0) < 0.015) return true;
            return false;
        }
        int files = 0;
    };
    std::shared_ptr<DropTempo> dropTempo_;

    void sayTempo (const DropTempo& d)
    {
        auto& edit = project.getEdit();
        const double bpm = d.agreed (d.files), song = edit.tempoSequence.getTempoAt (te::TimePosition::fromSeconds (d.at)).getBpm();
        if (bpm <= 0 || song <= 0 || DropTempo::sameTempo (bpm, song) || ! onStatus) return;
        onStatus ("The audio sounds like " + UI::tempoText (bpm) + " BPM, the song is at " + UI::tempoText (song) + ": left as it is");        // (the status line shows 70 letters)
    }

    void afterInsert (te::WaveAudioClip* clip, te::AudioTrack* madeTrack)
    {
        if (clip == nullptr) return;
        const auto clipID = clip->itemID;
        const auto trackID = madeTrack != nullptr ? madeTrack->itemID : te::EditItemID();
        const File file = clip->getOriginalFile();
        auto* editAtStart = project.getEditPtr();
        auto& engine = project.engine;
        const bool name = madeTrack != nullptr && Settings::get().getBoolValue ("ai.nameOnDrop", true);
        const bool follow = Warp::wouldAnalyseOnInsert (engine, file);
        auto tempo = dropTempo_;
        const bool tell = tempo != nullptr && te::AudioFile (engine, file).getLength() >= 4.0;
        if (tell) { ++tempo->left; ++tempo->files; }
        auto work = [&engine, file, name, follow, tell, hear = listenTo]
        {
            static std::mutex one;                          // ten files dropped at once: one after another
            std::lock_guard<std::mutex> g (one);
            if (name && hear) hear (file);                  // (both keep what they found: the calls below are quick)
            if (follow || tell) Warp::analyse (engine, file);
        };
        auto done = [sp = Component::SafePointer<ArrangeComponent> (this), clipID, trackID, editAtStart, follow, tell, tempo, file]
        {
            if (sp == nullptr || sp->project.getEditPtr() == nullptr || sp->project.getEditPtr() != editAtStart) return;
            auto& edit = sp->project.getEdit();
            if (auto at = dynamic_cast<te::AudioTrack*> (te::findTrackForID (edit, trackID)); at != nullptr && sp->onTrackFromDrop) sp->onTrackFromDrop (*at);
            // (called at every way out below: the last file of the drop says it)
            const ScopeGuard say { [&]
            {
                if (! tell) return;
                auto* wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, clipID));
                Warp::Info info;
                if (wc != nullptr && ! wc->getAutoTempo() && Warp::known (file, info) && info.bpm > 0
                    && (info.bpmFromName || (info.bpmSure >= Warp::plainTempo && ! Tools::voiceName (file.getFileNameWithoutExtension()))))
                    tempo->found.push_back ({ info.bpmFromName ? info.bpm : info.bpmHeard, info.bpmFromName });
                if (--tempo->left == 0) sp->sayTempo (*tempo);
            } };
            if (! follow) return;
            if (auto* wc = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, clipID)))
            {
                // still the insert's own undo step, unless something else was done meanwhile
                const auto last = edit.getUndoManager().getUndoDescription();
                if (last != "Insert media" && last != "AI: name tracks") edit.getUndoManager().beginNewTransaction ("Follow the tempo");
                auto msg = Warp::autoFollowOnInsert (*wc);
                if (msg.isNotEmpty() && sp->onStatus) sp->onStatus (msg);
            }
        };
        if (! name && ! follow && ! tell) return;
        if (runInBackground) runInBackground ("Listening to " + file.getFileName(), std::move (work), std::move (done));
        else { work(); MessageManager::callAsync (std::move (done)); }
    }

    void placeFiles (const StringArray& audio, te::Track::Ptr targetPtr, te::TimePosition t, MultiDrop mode)
    {
        auto& edit = project.getEdit();
        if (frozenSaid (targetPtr.get())) return;
        edit.getUndoManager().beginNewTransaction ("Insert media");
        dropTempo_ = std::make_shared<DropTempo>(); dropTempo_->at = t.inSeconds();
        const ScopeGuard endOfDrop { [this] { dropTempo_ = nullptr; } };
        auto* target = dynamic_cast<te::AudioTrack*> (targetPtr.get());
        if (mode == MultiDrop::drumKit || mode == MultiDrop::sampler)
        {
            Array<File> files; for (auto& a : audio) files.add (File (a));
            auto* t = mode == MultiDrop::drumKit ? SamplerTracks::makeKit (edit, files, target)
                                                 : SamplerTracks::makeChromatic (edit, files.getFirst(), target);
            if (t != nullptr) project.selectTrack (t);
            return;
        }
        auto insert = [&] (te::AudioTrack& trk, const File& f, te::TimePosition at) -> te::WaveAudioClip*
        {
            te::AudioFile af (edit.engine, f);
            auto clip = trk.insertWaveClip (f.getFileNameWithoutExtension(), f, { { at, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);
            if (clip == nullptr) return nullptr;
            clip->setColour (TrackHelpers::colourOf (trk));
            clip->setTimeStretchMode (te::TimeStretcher::defaultMode);
            cutUnder ({ te::Clip::Ptr (clip.get()) }, {});       // (2026-12-26, arrange-19: with layers off a dropped file cuts what is under it, as a moved clip does)
            return clip.get();
        };

        if (mode == MultiDrop::separateTracks)
        {
            // the first file on the track it was dropped on (or a new one), the others on new tracks under it
            te::Track* last = target;
            for (int i = 0; i < audio.size(); ++i)
            {
                File f (audio[i]);
                auto* trk = (i == 0 && target != nullptr) ? target : newAudioTrack (last, f.getFileNameWithoutExtension());
                if (trk == nullptr) continue;
                afterInsert (insert (*trk, f, t), trk == target ? nullptr : trk);
                last = trk;
            }
        }
        else
        {
            File first (audio[0]);
            bool made = target == nullptr;
            auto* trk = target != nullptr ? target : newAudioTrack (nullptr, first.getFileNameWithoutExtension());
            if (trk == nullptr) return;
            if (mode == MultiDrop::sequential)
            {
                auto at = t;
                for (int i = 0; i < audio.size(); ++i)
                {
                    auto* c = insert (*trk, File (audio[i]), at);
                    if (c == nullptr) continue;
                    at = c->getPosition().getEnd();
                    afterInsert (c, (i == 0 && made) ? trk : nullptr);
                }
            }
            else
            {
                // lanes: one clip that holds every file as a take (Comp takes picks the parts)
                double longest = 0;
                for (auto& p : audio) longest = jmax (longest, te::AudioFile (edit.engine, File (p)).getLength());
                auto clip = trk->insertWaveClip (first.getFileNameWithoutExtension(), first, { { t, te::TimeDuration::fromSeconds (longest) }, {} }, false);
                if (clip == nullptr) return;
                clip->setColour (TrackHelpers::colourOf (*trk));
                for (auto& p : audio) clip->addTake (File (p));
                TrackHelpers::selectTake (*clip, 0);
                cutUnder ({ te::Clip::Ptr (clip.get()) }, {});
                afterInsert (clip.get(), made ? trk : nullptr);
                if (onStatus) onStatus (String (audio.size()) + " takes in one clip: right-click it > Takes > Comp takes (or Shift+T to switch)");
            }
        }
    }

    void rebuildTracks()
    {
        // tracks that are still there keep their header and lane (with their clip views and waveforms): adding,
        // removing or moving one track no longer rebuilds all of them
        OwnedArray<TrackHeader> oldHeaders; OwnedArray<TrackLane> oldLanes;
        oldHeaders.swapWith (headers); oldLanes.swapWith (lanes);
        for (auto t : visibleTracks (project.getEdit(), view))
        {
            int reuse = -1;
            for (int i = 0; i < oldLanes.size(); ++i) if (oldLanes[i]->getTrack() == t) { reuse = i; break; }
            if (reuse >= 0 && reuse < oldHeaders.size() && oldHeaders[reuse]->getTrack() == t)
            {
                auto* h = headers.add (oldHeaders.removeAndReturn (reuse));
                lanes.add (oldLanes.removeAndReturn (reuse));
                h->resized(); h->repaint();          // its folder depth may have changed
                continue;
            }
            auto* h = headers.add (new TrackHeader (project, view, t));
            headerArea.addAndMakeVisible (h);
            h->onReorder = [this] (TrackHeader& hd, int sy, bool done) { reorderDrag (hd, sy, done); };
            auto* l = lanes.add (new TrackLane (project, view, t));
            l->tracksBetween = [this] (int y1, int y2)
            {
                Array<te::Track*> out;
                auto lo = jmin (y1, y2), hi = jmax (y1, y2);
                for (auto* ln : lanes)
                {
                    auto sb = ln->getScreenBounds();
                    if (sb.getBottom() > lo && sb.getY() <= hi) out.add (ln->getTrack());
                }
                return out;
            };
            l->onBand = [this] (Rectangle<int> r, bool add, bool done) { bandSelect (r, add, done); };
            l->configureClip = [this, l] (ClipView& cv)
            {
                cv.tracksBetween = l->tracksBetween;                                              // (2026-12-26, arrange-34)
                cv.onExternalEdit = [this] (te::Clip& c) { if (onExternalEdit) onExternalEdit (c); };      // (arrange-45)
                cv.onOpen = [this] (te::Clip& c) { if (onOpenClip) onOpenClip (c); };
                cv.onShowProperties = [this] (te::Clip& c) { if (onClipProperties) onClipProperties (c); };
                cv.onAddClipFx = [this] (te::Clip& c) { if (onAddClipFx) onAddClipFx (c); };
                cv.onCompTakes = [this] (te::Clip& c) { if (onCompTakes) onCompTakes (c); };
                cv.onMatchReference = [this] (te::Clip& c) { if (onMatchReference) onMatchReference (c); };
                cv.onTrackDelta = [this] (te::Clip& c, int screenY)
                {
                    int from = laneIndexOf (c.getTrack()), to = -1;
                    for (int i = 0; i < lanes.size(); ++i)
                    {
                        auto sb = lanes[i]->getScreenBounds();
                        if (screenY >= sb.getY() && screenY < sb.getBottom()) { to = i; break; }
                    }
                    if (to < 0 && ! lanes.isEmpty()) to = screenY < lanes.getFirst()->getScreenY() ? 0 : lanes.size() - 1;
                    return from < 0 || to < 0 ? 0 : to - from;
                };
                cv.onTrackPreview = [this] (Array<te::Clip::Ptr> clips, int delta) { showClipGhost (clips, delta); };
                cv.onMoveByTracks = [this] (Array<te::Clip::Ptr> clips, Array<te::Clip::Ptr> keep, int delta) { moveClipsByTracks (clips, delta, &keep); };
                cv.onMovedInTime = [this] (Array<te::Clip::Ptr> clips, Array<te::Clip::Ptr> keep) { cutUnder (clips, keep); };
            };
            l->rebuild();
            laneArea.addAndMakeVisible (l);
        }
        oldHeaders.clear(); oldLanes.clear();      // tracks that are gone (or hidden in a closed folder)
        layoutTracks();
    }

    int laneIndexOf (const te::Track* t) const
    {
        for (int i = 0; i < lanes.size(); ++i) if (lanes[i]->getTrack() == t) return i;
        return -1;
    }
    // the track a clip lands on, `delta` lanes away: an audio / instrument track (folders and the like are skipped over)
    te::AudioTrack* landingTrack (const te::Track* from, int delta) const
    {
        int i = laneIndexOf (from);
        if (i < 0) return nullptr;
        int target = jlimit (0, lanes.size() - 1, i + delta);
        const int step = delta > 0 ? 1 : -1;
        for (int k = target; k >= 0 && k < lanes.size(); k += step)
            if (auto at = dynamic_cast<te::AudioTrack*> (lanes[k]->getTrack())) return at;
        for (int k = target - step; k >= 0 && k < lanes.size() && k != i; k -= step)
            if (auto at = dynamic_cast<te::AudioTrack*> (lanes[k]->getTrack())) return at;
        return nullptr;
    }

    // while clips are dragged up / down: their outlines on the tracks they will land on
    struct ClipGhost : public Component
    {
        std::vector<Rectangle<int>> boxes;
        void paint (Graphics& g) override
        {
            for (auto& b : boxes)
            {
                auto r = b.toFloat().reduced (0.5f);
                g.setColour (P().accent.withAlpha (0.18f)); g.fillRoundedRectangle (r, 4.0f);
                g.setColour (P().accent.withAlpha (0.9f));  g.drawRoundedRectangle (r, 4.0f, 1.5f);
            }
        }
        bool hitTest (int, int) override { return false; }
    } clipGhost, dropGhost;

    // where each dragged clip lands, `delta` lanes away; empty when the move cannot be done.
    // (2026-12-22, the user: "dragging several items at once has a bug") a group keeps its shape: every clip moves
    // the same number of AUDIO tracks as the clicked one (clips[0]). Each clip used to look for its own landing
    // track, so with a folder / bus lane in the way two clips of different tracks landed on one track.
    std::vector<std::pair<te::Clip::Ptr, te::AudioTrack*>> planTracks (const Array<te::Clip::Ptr>& clips, int delta) const
    {
        std::vector<std::pair<te::Clip::Ptr, te::AudioTrack*>> plan;
        if (clips.isEmpty() || delta == 0) return plan;
        Array<te::AudioTrack*> audio;
        for (auto* l : lanes) if (auto at = dynamic_cast<te::AudioTrack*> (l->getTrack())) audio.add (at);
        auto audioIndex = [&] (te::Track* t) { return audio.indexOf (dynamic_cast<te::AudioTrack*> (t)); };
        int step = 0;
        if (clips.size() > 1)
        {
            auto* first = landingTrack (clips[0]->getTrack(), delta);
            const int from = audioIndex (clips[0]->getTrack());
            if (first == nullptr || from < 0) return plan;
            step = audio.indexOf (first) - from;
            int lo = INT_MAX, hi = INT_MIN;
            for (auto& c : clips) { const int i = audioIndex (c->getTrack()); if (i < 0) return plan; lo = jmin (lo, i); hi = jmax (hi, i); }
            step = jlimit (-lo, audio.size() - 1 - hi, step);
            if (step == 0) return plan;
        }
        for (auto& c : clips)
        {
            auto* t = clips.size() > 1 ? audio[audioIndex (c->getTrack()) + step] : landingTrack (c->getTrack(), delta);
            if (t == nullptr) return {};
            if (t != c->getTrack() && t->isFrozen (te::Track::anyFreeze)) return {};       // (2026-12-26, ui-17: it would not be heard there)
            plan.push_back ({ c, t });
        }
        return plan;
    }

    void showClipGhost (const Array<te::Clip::Ptr>& clips, int delta)
    {
        clipGhost.boxes.clear();
        delta = groupDelta (clips, delta);
        if (delta != 0)
            for (auto& [c, t] : planTracks (clips, delta))
                    if (auto li = laneIndexOf (t); li >= 0)
                    {
                        auto lb = lanes[li]->getBounds();
                        auto pos = c->getPosition();
                        auto x0 = view.pixelX (pos.getStart().inSeconds()), x1 = view.pixelX (pos.getEnd().inSeconds());
                        clipGhost.boxes.push_back ({ x0, lb.getY() + 2, jmax (4, x1 - x0), lb.getHeight() - 4 });
                    }
        if (clipGhost.getParentComponent() == nullptr) laneArea.addAndMakeVisible (clipGhost);
        clipGhost.setBounds (laneArea.getLocalBounds());
        clipGhost.toFront (false);
        clipGhost.setVisible (! clipGhost.boxes.empty());
        clipGhost.repaint();
    }

    // (2026-11-14, review W10) the group keeps its shape: the move is limited so that the top / bottom clip stays inside
    // the track list (each clip used to be clamped by itself, so clips piled up on the last track)
    int groupDelta (const Array<te::Clip::Ptr>& clips, int delta) const
    {
        int lo = INT_MAX, hi = INT_MIN;
        for (auto& c : clips) { const int i = laneIndexOf (c->getTrack()); if (i < 0) continue; lo = jmin (lo, i); hi = jmax (hi, i); }
        if (lo == INT_MAX) return 0;
        return jlimit (-lo, lanes.size() - 1 - hi, delta);
    }

    // (review W10 / B6) a clip that lands over another one wins: the part of the other clip under it is cut away (the
    // engine plays overlapping clips on one track together - both were heard). Since 2026-12-22 also after a move in time
    // only. `keep`: clips that lay over a moved one before the drag already (a crossfade) stay as they are.
    void cutUnder (const Array<te::Clip::Ptr>& clips, const Array<te::Clip::Ptr>& keep)
    {
        if (ClipRows::layer()) return;          // Layer (2026-11-19): the clips stay over each other and all play
        auto spared = [&] (te::Clip* o) { for (auto& m : clips) if (m.get() == o) return true; for (auto& k : keep) if (k.get() == o) return true; return false; };
        const double eps = 1.0e-4;
        for (auto& c : clips)
        {
            auto* t = dynamic_cast<te::ClipTrack*> (c->getTrack());
            if (t == nullptr) continue;
            const auto range = c->getPosition().time;
            Array<te::Clip::Ptr> others;
            for (auto* o : t->getClips()) if (! spared (o) && o->getPosition().time.overlaps (range)) others.add (o);
            for (auto& o : others)
                for (auto edge : { range.getStart(), range.getEnd() })
                    if (const auto p = o->getPosition().time; edge.inSeconds() > p.getStart().inSeconds() + eps && edge.inSeconds() < p.getEnd().inSeconds() - eps)
                    {
                        auto right = t->splitClip (*o, edge);
                        if (edge == range.getStart() && right != nullptr) o = right;     // the part from the cut on
                    }
            EdgeFades edgesHere (project.getEdit());        // (2026-12-26, app-2-1)
            Array<te::Clip::Ptr> covered;
            for (auto* o : t->getClips())
                if (! spared (o) && o->getPosition().getStart().inSeconds() >= range.getStart().inSeconds() - eps && o->getPosition().getEnd().inSeconds() <= range.getEnd().inSeconds() + eps) covered.add (o);
            for (auto& o : covered) o->removeFromParent();
            if (! covered.isEmpty()) edgesHere.settle();
        }
    }
    // (2026-12-26, ideas-A 1) a recorded audio take over older audio clips of its track: they are cut at its edges and the part under it
    // is muted, nothing is deleted. In the take's own undo step. MIDI and clips that are muted already stay as they are. Returns how
    // many pieces were muted
    int muteUnder (const Array<te::Clip::Ptr>& takes)
    {
        if (! ClipRows::layer() || ! Prefs::flag ("rec.muteUnder")) return 0;
        const double eps = 1.0e-4;
        int muted = 0;
        for (auto& c : takes)
        {
            auto* t = dynamic_cast<te::ClipTrack*> (c->getTrack());
            if (t == nullptr || dynamic_cast<te::WaveAudioClip*> (c.get()) == nullptr) continue;
            const auto range = c->getPosition().time;
            const double from = range.getStart().inSeconds(), to = range.getEnd().inSeconds();
            Array<te::Clip::Ptr> under;
            for (auto* o : t->getClips())
                if (const auto p = o->getPosition().time; dynamic_cast<te::WaveAudioClip*> (o) != nullptr && ! takes.contains (te::Clip::Ptr (o)) && ! o->isMuted()
                     && p.getEnd().inSeconds() > from + eps && p.getStart().inSeconds() < to - eps) under.add (o);
            for (auto& o : under)
            {
                if (const auto p = o->getPosition().time; from > p.getStart().inSeconds() + eps)
                {
                    te::Clip::Ptr right = t->splitClip (*o, range.getStart());
                    if (right == nullptr) { o = nullptr; continue; }
                    o = right;                                   // the part from the cut on
                }
                if (o->getPosition().getEnd().inSeconds() > to + 0.002 && t->splitClip (*o, range.getEnd()) == nullptr) o = nullptr;     // (cannot be cut: not muted beyond the take)
            }
            EdgeFades edgesHere (project.getEdit());             // (app-2-1: the cut edges beside a silent piece)
            for (auto& o : under) if (o != nullptr) { o->setMuted (true); ++muted; }
            if (! under.isEmpty()) edgesHere.settle();
        }
        return muted;
    }

    // (2026-12-26, app-2-8) the clips that lie over the given ones now: cutUnder's `keep` for a move that follows (a crossfade stays, as in a drag)
    static Array<te::Clip::Ptr> laidOver (const Array<te::Clip::Ptr>& clips)
    {
        Array<te::Clip::Ptr> keep;
        for (auto& c : clips)
            if (auto* ct = dynamic_cast<te::ClipTrack*> (c->getTrack()))
                for (auto* o : ct->getClips())
                    if (! clips.contains (te::Clip::Ptr (o)) && o->getPosition().time.overlaps (c->getPosition().time)) keep.addIfNotAlreadyThere (te::Clip::Ptr (o));
        return keep;
    }

    // movedKeep: the clips were moved in time just before (those that lay over them then); (2026-12-26, c3-5) that move cuts what is under it
    // also when there is no track to go to
    void moveClipsByTracks (const Array<te::Clip::Ptr>& clips, int deltaAsked, const Array<te::Clip::Ptr>* movedKeep = nullptr)
    {
        // all or nothing in one undo step with the time move (the drag already began "Move clips")
        // (2026-11-14, review W10) every clip's track is found first; if one has nowhere to land, none moves
        const int delta = groupDelta (clips, deltaAsked);
        if (delta == 0) { if (movedKeep != nullptr) cutUnder (clips, *movedKeep); return; }
        const auto plan = planTracks (clips, delta);
        if (plan.empty())
        {
            if (movedKeep != nullptr) cutUnder (clips, *movedKeep);
            if (clips.size() == 1) frozenSaid (landingTrack (clips[0]->getTrack(), delta));
            else if (onStatus) onStatus ("The clips stay on their tracks: there is no free row of tracks there (a frozen track takes none)");
            return;
        }
        // (2026-11-13) a Melodyne clip's edits are archived first: if the move builds its ARA reader again, the new
        // one restores them (a reused reader drops the archive as stale)
        EdgeFades edgesHere (project.getEdit());        // (2026-12-26, app-2-1)
        for (auto& [c, t] : plan)
            if (t != c->getTrack())
            {
                TrackHelpers::captureARAForCopy (*c);
                c->moveTo (*t);
                TrackHelpers::clearARACaptureLater (*c);       // (review H7: a move leaves no stale archive behind)
            }
        cutUnder (clips, {});
        edgesHere.settle();
        auto& sel = project.getSelection();
        sel.deselectAll();
        for (auto& c : clips) sel.addToSelection (c.get());
    }

    // rubber band: drag on empty lane space selects every clip the box touches (Shift / Cmd = add to the selection)
    struct Band : public Component
    {
        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (P().accent.withAlpha (0.12f)); g.fillRect (r);
            g.setColour (P().accent.withAlpha (0.8f));  g.drawRect (r, 1.0f);
        }
        bool hitTest (int, int) override { return false; }
    } band;
    Array<te::Clip*> bandBase;

    void bandSelect (Rectangle<int> screenRect, bool additive, bool done)
    {
        auto& sel = project.getSelection();
        if (done) { band.setVisible (false); bandBase.clear(); return; }
        if (! band.isVisible())
        {
            bandBase.clear();
            if (additive) for (auto c : sel.getItemsOfType<te::Clip>()) bandBase.add (c);
        }
        if (band.getParentComponent() == nullptr) laneArea.addAndMakeVisible (band);
        band.setBounds (laneArea.getLocalArea (nullptr, screenRect));
        band.toFront (false);
        band.setVisible (true);
        Array<te::Clip*> hit;
        for (auto* l : lanes)
            if (l->getScreenBounds().intersects (screenRect))
                for (auto* cv : l->getClipViews())
                    if (cv->getScreenBounds().intersects (screenRect)) hit.add (&cv->getClipRef());
        // only when it changed (a selection change repaints a lot)
        Array<te::Clip*> want (bandBase); for (auto* c : hit) want.addIfNotAlreadyThere (c);
        auto now = sel.getItemsOfType<te::Clip>();
        bool same = (int) now.size() == want.size();
        for (auto c : now) if (! want.contains (c)) same = false;
        if (same) return;
        sel.deselectAll();
        for (auto* c : want) sel.addToSelection (c);
    }

    // track reordering: a line shows where the dragged track(s) will land
    struct DropLine : public Component
    {
        void paint (Graphics& g) override
        {
            g.setColour (P().accent);
            g.fillRoundedRectangle (getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 3.0f), 1.5f);
            g.fillEllipse (0.0f, getHeight() / 2.0f - 4.0f, 8.0f, 8.0f);
        }
    } dropLine;

    // test (hook dragtest): a rubber band over two lanes, then a clip dragged one track down and released
    // (test, 2026-12-27) two chosen tracks dragged to the end while the list scrolls under the mouse
    int debugReorderTest (bool second = false)
    {
        int fails = 0;
        auto ok = [&] (bool good, const String& what) { std::cout << "REORDER " << (good ? "ok " : "FAIL ") << what << std::endl; if (! good) ++fails; };
        auto names = [this] { StringArray n; for (auto t : te::getAudioTracks (project.getEdit())) n.add (t->getName()); return n; };
        auto src = Desktop::getInstance().getMainMouseSource(); const auto t0 = Time::getCurrentTime();
        auto ev = [&] (TrackHeader& h, Point<int> p, Point<int> down, bool dragged) { return MouseEvent (src, p.toFloat(), ModifierKeys (ModifierKeys::leftButtonModifier), MouseInputSource::defaultPressure, 0, 0, 0, 0, &h, &h, t0, down.toFloat(), t0, 1, dragged); };
        auto go = [&] (int a, int b, const String& what)
        {
            auto all = te::getAudioTracks (project.getEdit());
            project.getSelection().deselectAll(); project.getSelection().addToSelection (all[a]); project.getSelection().addToSelection (all[b]);
            const StringArray two { all[a]->getName(), all[b]->getName() };
            TrackHeader* h = nullptr; for (auto* x : headers) if (x->getTrack() == all[a]) h = x;
            if (h == nullptr) { ok (false, "no header"); return; }
            const auto had = view.heights; const Point<int> down (h->getWidth() / 2, h->getHeight() - 12);
            h->mouseDown (ev (*h, down, down, false));
            h->mouseDrag (ev (*h, down.translated (0, 12), down, true));
            h->mouseDrag (ev (*h, down.translated (0, 60), down.translated (0, 9), true));                 // (scrolled: the press now lies on the lower edge)
            h->mouseDrag (ev (*h, down.translated (0, 5000), down.translated (0, 400), true));
            h->mouseUp (ev (*h, down.translated (0, 5000), down.translated (0, 400), true));
            ok (view.heights == had, what + ": no track changed its height");
            auto n = names(); n.removeRange (0, n.size() - 2);
            ok (n == two, what + ": both are the last ones (" + n.joinIntoString (", ") + ")");
        };
        if (! second) go (0, 1, "the first two"); else go (1, te::getAudioTracks (project.getEdit()).size() - 1, "one and the last one");
        std::cout << "REORDER done failed=" << fails << std::endl;
        return fails;
    }
    void debugDragTest()
    {
        if (lanes.size() < 3) { std::cout << "DRAGTEST too few tracks" << std::endl; return; }
        auto src = Desktop::getInstance().getMainMouseSource();
        auto now = Time::getCurrentTime();
        auto ev = [src, now] (Component* c, Point<int> p, Point<int> down, bool dragged, ModifierKeys mods = ModifierKeys (ModifierKeys::leftButtonModifier)) {
            return MouseEvent (src, p.toFloat(), mods, 1.0f, 0, 0, 0, 0, c, c, now, down.toFloat(), now, 1, dragged); };
        // 1) rubber band: from empty space right of the clips on lane A to the middle of lane B, back over the clips
        int a = -1;
        for (int i = 0; i + 1 < lanes.size() && a < 0; ++i)
            if (lanes[i]->getClipViews().size() > 0 && lanes[i + 1]->getClipViews().size() > 0) a = i;
        if (a < 0) { std::cout << "DRAGTEST no two lanes with clips" << std::endl; return; }
        auto* la = lanes[a];
        int right = 0; for (auto* cv : la->getClipViews()) right = jmax (right, cv->getRight());
        auto down = Point<int> (right + 60, la->getHeight() / 2);
        auto toScreenB = lanes[a + 1]->localPointToGlobal (Point<int> (right - 30, lanes[a + 1]->getHeight() / 2));
        auto endInA = la->getLocalPoint (nullptr, toScreenB);
        la->mouseDown (ev (la, down, down, false));
        la->mouseDrag (ev (la, endInA, down, true));
        la->mouseUp (ev (la, endInA, down, true));
        auto selected = project.getSelection().getItemsOfType<te::Clip>();
        String names; for (auto c : selected) names << c->getTrack()->getName() << ":" << String (c->getPosition().getStart().inSeconds(), 2) << " ";
        std::cout << "DRAGTEST band selected " << (int) selected.size() << " clips: " << names << std::endl;
        // 2) drag the first clip of lane A one lane down
        auto* cv = la->getClipViews()[0];
        te::Clip::Ptr moving (&cv->getClipRef());
        auto from = moving->getTrack()->getName();
        project.getSelection().deselectAll();
        auto d0 = Point<int> (cv->getWidth() / 2, cv->getHeight() - 6);
        auto targetScreen = lanes[a + 1]->localPointToGlobal (Point<int> (cv->getX() + cv->getWidth() / 2 + 3, lanes[a + 1]->getHeight() - 6));
        auto d1 = cv->getLocalPoint (nullptr, targetScreen);
        cv->mouseDown (ev (cv, d0, d0, false));
        cv->mouseDrag (ev (cv, d0 + Point<int> (0, 8), d0, true));
        cv->mouseDrag (ev (cv, d1, d0, true));
        std::cout << "DRAGTEST direct delta " << (cv->onTrackDelta ? cv->onTrackDelta (*moving, targetScreen.y) : -99) << " event screenY " << ev (cv, d1, d0, true).getScreenY() << std::endl;
        std::cout << "DRAGTEST ghost boxes while dragging " << (int) clipGhost.boxes.size() << " (mode " << cv->debugMode() << ", delta " << cv->debugDelta() << ", from y " << cv->getScreenY() << " to " << targetScreen.y << ")" << std::endl;
        { String lb; for (auto* l : lanes) lb << l->getTrack()->getName() << " " << l->getScreenY() << "-" << l->getScreenBounds().getBottom() << "; "; std::cout << "DRAGTEST lanes " << lb << std::endl; }
        cv->mouseUp (ev (cv, d1, d0, true));
        Timer::callAfterDelay (400, [this, moving, from, a, ev]
        {
            std::cout << "DRAGTEST clip moved from " << from << " to " << moving->getTrack()->getName() << std::endl;
            // 3) two selected clips (lanes a+1 and a+2, the last clip of each) dragged one track down together
            auto* l1 = lanes[a + 1]; auto* l2 = lanes[a + 2];
            if (l1->getClipViews().isEmpty() || l2->getClipViews().isEmpty()) { std::cout << "DRAGTEST DONE" << std::endl; return; }
            auto* c1 = l1->getClipViews().getLast(); auto* c2 = l2->getClipViews().getLast();
            te::Clip::Ptr p1 (&c1->getClipRef()), p2 (&c2->getClipRef());
            auto& sel = project.getSelection(); sel.deselectAll(); sel.addToSelection (p1.get()); sel.addToSelection (p2.get());
            auto t1 = p1->getTrack()->getName(), t2 = p2->getTrack()->getName();
            auto d0 = Point<int> (c1->getWidth() / 2, c1->getHeight() - 6);
            auto target = l2->localPointToGlobal (Point<int> (c1->getX() + c1->getWidth() / 2, l2->getHeight() - 6));
            auto d1 = c1->getLocalPoint (nullptr, target);
            c1->mouseDown (ev (c1, d0, d0, false));
            c1->mouseDrag (ev (c1, d0 + Point<int> (0, 8), d0, true));
            c1->mouseDrag (ev (c1, d1, d0, true));
            c1->mouseUp (ev (c1, d1, d0, true));
            Timer::callAfterDelay (400, [this, p1, p2, t1, t2, ev]
            {
                std::cout << "DRAGTEST group: " << t1 << " -> " << p1->getTrack()->getName() << ", " << t2 << " -> " << p2->getTrack()->getName() << std::endl;
                // 4) (0.1.154) both still selected: the right edge of one pulled in - both get shorter by the same amount
                for (auto* l : lanes)
                    for (auto* cv : l->getClipViews())
                        if (&cv->getClipRef() == p1.get())
                        {
                            auto& s2 = project.getSelection(); s2.deselectAll(); s2.addToSelection (p1.get()); s2.addToSelection (p2.get());
                            const double l1 = p1->getPosition().getLength().inSeconds(), l2 = p2->getPosition().getLength().inSeconds();
                            const double b1 = p1->getPosition().getStart().inSeconds(), b2 = p2->getPosition().getStart().inSeconds();
                            auto e0 = Point<int> (cv->getWidth() - 2, cv->getHeight() - 6), e1 = e0 - Point<int> (cv->getWidth() / 3, 0);
                            cv->mouseDown (ev (cv, e0, e0, false)); cv->mouseDrag (ev (cv, e1, e0, true)); cv->mouseUp (ev (cv, e1, e0, true));
                            const double d1 = p1->getPosition().getLength().inSeconds() - l1, d2 = p2->getPosition().getLength().inSeconds() - l2;
                            std::cout << "DRAGTEST trim end: " << d1 << " and " << d2 << (d1 < -0.01 && std::abs (d1 - d2) < 1e-3 ? " OK" : " FAILED") << std::endl;
                            auto s0 = Point<int> (2, cv->getHeight() - 6), s1 = s0 + Point<int> (cv->getWidth() / 4, 0);
                            cv->mouseDown (ev (cv, s0, s0, false)); cv->mouseDrag (ev (cv, s1, s0, true)); cv->mouseUp (ev (cv, s1, s0, true));
                            const double m1 = p1->getPosition().getStart().inSeconds() - b1, m2 = p2->getPosition().getStart().inSeconds() - b2;
                            std::cout << "DRAGTEST trim start: " << m1 << " and " << m2 << (m1 > 0.01 && std::abs (m1 - m2) < 1e-3 ? " OK" : " FAILED") << std::endl;
                            break;
                        }
                std::cout << "DRAGTEST DONE" << std::endl;
            });
        });
    }

    // test: Cmd-drag across the empty part of a track's lane (x pixels)
    void debugCmdDraw (const String& trackName, int x1, int x2)
    {
        for (auto* l : lanes)
            if (l->getTrack()->getName() == trackName)
            {
                auto src = Desktop::getInstance().getMainMouseSource();
                auto now = Time::getCurrentTime();
                auto mk = [src, now, l, x1] (int x, bool dragged) {
                    return MouseEvent (src, { (float) x, 10.0f }, ModifierKeys (ModifierKeys::commandModifier | ModifierKeys::leftButtonModifier), 1.0f, 0, 0, 0, 0,
                                       l, l, now, { (float) x1, 10.0f }, now, 1, dragged); };
                l->mouseDown (mk (x1, false));
                l->mouseDrag (mk (x2, true));
                l->repaint();
                Timer::callAfterDelay (600, [sp = SafePointer<Component> (l), mk, x2] {
                    if (auto* tl = dynamic_cast<TrackLane*> (sp.getComponent())) tl->mouseUp (mk (x2, true)); });
                return;
            }
    }

    void debugReorder (const String& from, const String& to)
    {
        TrackHeader* a = nullptr; TrackHeader* b = nullptr;
        for (auto* h : headers) { if (h->getTrack()->getName() == from) a = h; if (h->getTrack()->getName() == to) b = h; }
        if (a && b) reorderDrag (*a, b->getScreenY() + 3, true);
    }

    void reorderDrag (TrackHeader& hd, int screenY, bool finished)
    {
        // which header is under the pointer, and above or below its middle
        TrackHeader* target = nullptr; bool before = true;
        for (auto* h : headers)
        {
            auto sb = h->getScreenBounds();
            if (screenY < sb.getBottom()) { target = h; before = screenY < sb.getCentreY(); break; }
        }
        const bool pastEnd = target == nullptr;                             // (the free space under the last track)
        if (target == nullptr && ! headers.isEmpty()) { target = headers.getLast(); before = false; }
        if (! finished)
        {
            if (target == nullptr) return;
            auto y = before ? target->getY() : target->getBottom();
            if (dropLine.getParentComponent() == nullptr) headerArea.addAndMakeVisible (dropLine);
            dropLine.setBounds (2, y - 4, headerW - 4, 8);
            dropLine.toFront (false);
            return;
        }
        headerArea.removeChildComponent (&dropLine);
        if (screenY <= -1000000) return;                                    // (control-11: given up with Esc)
        if (target == nullptr) return;
        auto* dest = target->getTrack();
        // the tracks to move: the selection if the dragged one is in it, in arrange order
        Array<te::Track::Ptr> moving;
        auto sel = project.getSelection().getItemsOfType<te::Track>();
        bool dragSelected = sel.contains (hd.getTrack());
        for (auto t : te::getAllTracks (project.getEdit()))
            if (t == hd.getTrack() || (dragSelected && sel.contains (t)))
                if (t->isAudioTrack() || t->isFolderTrack())
                {
                    bool withFolder = false;       // (2026-12-24) a track inside a folder that moves too goes with it (it was taken out)
                    for (auto* p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) for (auto& m : moving) if (m.get() == p) withFolder = true;
                    if (! withFolder) moving.add (t);
                }
        if (moving.size() == 1 && target == &hd && ! pastEnd) return;
        // (user 2026-12-27 00:49) under the last track: the end of the project, also when that track is in a folder (into it: the lower half of its row)
        if (pastEnd) for (auto* p = dest->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) dest = p;
        // dropped on one of the tracks that move (the last one was chosen too: nothing happened): beside the nearest one that stays
        auto moves = [&moving] (te::Track* t)
        {
            for (auto& m : moving) { if (m.get() == t) return true; for (auto* p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) if (p == m.get()) return true; }
            return false;
        };
        if (moves (dest))
        {
            int at = headers.indexOf (target);
            TrackHeader* stays = nullptr; bool above = true;
            for (int i = at; --i >= 0 && stays == nullptr;) if (! moves (headers[i]->getTrack())) stays = headers[i];
            for (int i = at; ++i < headers.size() && stays == nullptr;) if (! moves (headers[i]->getTrack())) { stays = headers[i]; above = false; }
            if (stays == nullptr) return;
            target = stays; dest = stays->getTrack(); before = ! above;
            if (pastEnd) for (auto* p = dest->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) dest = p;
        }
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Move tracks");
        te::Track::Ptr anchor (dest);
        bool first = true;
        // (2026-12-26, ui-22) under an open folder's own row (the line is between it and its first track): inside, as the first one
        const int row = headers.indexOf (target);
        // (app4, gap) an empty folder has no first track: the lower half of its own row is inside, the free space below it is not
        bool empty = dest->isFolderTrack();
        for (auto* t : dest->getAllSubTracks (false)) empty = empty && ! t->isAudioTrack() && ! t->isFolderTrack();
        const bool inside = ! before && ! pastEnd && dest->isFolderTrack() && ((empty && screenY < target->getScreenBounds().getBottom())
                                                                  || (row + 1 < headers.size() && headers[row + 1]->getTrack()->getParentFolderTrack() == dest));
        for (auto& m : moving)
        {
            edit.moveTrack (m, first && inside ? te::TrackInsertPoint (dest, nullptr) : te::TrackInsertPoint (*anchor, first && before));
            anchor = m; first = false;
        }
        if (onStatus) onStatus ("Moved " + String (moving.size()) + (moving.size() == 1 ? " track" : " tracks"));
    }

    void layoutTracks()
    {
        int y = -view.scrollY;
        totalHeight = 0;
        for (int i = 0; i < lanes.size(); ++i)
        {
            auto h = view.heightOf (*lanes[i]->getTrack());
            headers[i]->setBounds (0, y, headerW, h);
            lanes[i]->setBounds (0, y, laneArea.getWidth(), h);
            lanes[i]->layoutClips();      // zoom / scroll change clip positions even when the lane size doesn't
            y += h; totalHeight += h;
        }
        laneArea.repaint();     // the grid under the last track follows zoom / scroll
        // "+" in the free space right under the last track
        addTrackButton.setBounds (Rectangle<int> (10, y + 8, headerW - 20, 30));
        vScrollExtra = 50;

        // (the limits always hold the view itself: Scroll in Play goes on past the end; and no notification - a
        // narrower limit would move the view back, which stopped Scroll in Play when zoomed out)
        auto editLen = jmax (jmax (60.0, project.getEdit().getLength().inSeconds() + 30.0), view.startSec + laneArea.getWidth() / view.pxPerSec);
        hScroll.setRangeLimits ({ 0.0, editLen }, dontSendNotification);
        hScroll.setCurrentRange (view.startSec, laneArea.getWidth() / view.pxPerSec, dontSendNotification);
        vScroll.setRangeLimits (0.0, jmax ((double) totalHeight + vScrollExtra, (double) laneArea.getHeight()));
        vScroll.setCurrentRange (view.scrollY, laneArea.getHeight(), dontSendNotification);
        for (auto* l : lanes) l->repaint();
        ruler.repaint();
        playhead.repaint();
    }

    void scrollBarMoved (ScrollBar* sb, double start) override
    {
        if (sb == &hScroll) { view.startSec = start; holdFollow(); }
        else view.scrollY = (int) start;
        layoutTracks();
    }

    void changeListenerCallback (ChangeBroadcaster* src) override
    {
        if (src == &project) { attach(); return; }
        if (src == &view)
        {
            // structural changes (collapse / heights) need a rebuild
            auto vis = visibleTracks (project.getEdit(), view);
            if (vis.size() != lanes.size()) rebuildTracks();
            else layoutTracks();
            return;
        }
        // (290) a selection: only what changed is drawn again - the headers and clips whose lit state differs (it was
        // every header, every lane and the whole arrange: 12-24 ms a click at 1600 x 1000)
        if (src == &project.selectionChanged)
        {
            for (auto* h : headers) if (h->lit.changed (h->wantSel())) h->repaint();
            for (auto* l : lanes) if (l->lit.changed (project.selectedTrack.get() == l->getTrack())) l->repaint();
            for (auto* l : lanes)
                for (auto* cv : l->getClipViews()) if (cv->lit.changed (cv->wantSel())) cv->repaint();
            return;
        }
        for (auto* h : headers) h->repaint();
        for (auto* l : lanes) l->repaint();
        repaint();
    }

    void handleAsyncUpdate() override { PerfLog::Activity act ("rebuilding the arrange tracks"); rebuildTracks(); }
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (ValueTree& v, const Identifier& i) override
    {
        if (i == TrackVis::hideArrange && te::TrackList::isTrack (v)) triggerAsyncUpdate();   // (302) shown / hidden
    }
    void valueTreeChildAdded (ValueTree&, ValueTree& c) override         { if (te::TrackList::isTrack (c)) triggerAsyncUpdate(); }
    void valueTreeChildRemoved (ValueTree&, ValueTree& c, int) override  { if (te::TrackList::isTrack (c)) triggerAsyncUpdate(); }
    // (only when tracks move: clips changing order inside a track - a split - must not rebuild every lane)
    void valueTreeChildOrderChanged (ValueTree& p, int a, int b) override
    {
        if (te::TrackList::isTrack (p.getChild (a)) || te::TrackList::isTrack (p.getChild (b))) triggerAsyncUpdate();
    }
};
