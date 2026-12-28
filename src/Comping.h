#pragma once
// included from Main.cpp

//==============================================================================
// Comping (Logic / Pro Tools style): every take of a loop-recorded clip in its own lane.
// Drag across a lane = that part of the song uses this take; click a lane = the whole
// piece under the mouse uses it. Pieces get 5 ms crossfades at the joins.
// The result is ordinary clips (each one remembers all takes), so it can still be edited.
// the TAKES list of a clip (read from its state)
inline ValueTree takesOf (const te::WaveAudioClip& c) { return c.state.getChildWithName (te::IDs::TAKES); }
inline ValueTree takesOf (const te::WaveAudioClip* c) { return takesOf (*c); }

class CompEditor : public Component, private Timer
{
public:
    CompEditor (Project& p, te::WaveAudioClip& clip) : project (p), track (dynamic_cast<te::ClipTrack*> (clip.getTrack()))
    {
        rangeStart = clip.getPosition().getStart().inSeconds();
        rangeEnd = clip.getPosition().getEnd().inSeconds();
        // the whole run of neighbouring pieces cut from the same recording
        if (track != nullptr)
            for (bool grew = true; grew;)
            {
                grew = false;
                for (auto c : track->getClips())
                    if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && sameTakes (*w, clip))
                    {
                        auto s = w->getPosition().getStart().inSeconds(), e = w->getPosition().getEnd().inSeconds();
                        // (2026-12-26, arrange-7) also over the 5 ms crossfade of an earlier comp's join
                        if (e > rangeStart - 1.0e-3 && e < rangeStart + joinMax && s < rangeStart) { rangeStart = s; grew = true; }
                        if (s < rangeEnd + 1.0e-3 && s > rangeEnd - joinMax && e > rangeEnd) { rangeEnd = e; grew = true; }
                    }
            }
        base = clip.getPosition().getOffset().inSeconds() - clip.getPosition().getStart().inSeconds();
        names = clip.getTakeDescriptions();
        auto takes = takesOf (clip);
        formats.registerBasicFormats();
        for (int i = 0; i < takes.getNumChildren() && i < 16; ++i)
        {
            auto f = te::SourceFileReference::findFileFromString (clip.edit, takes.getChild (i)[te::IDs::source].toString());
            auto* th = thumbs.add (new AudioThumbnail (256, formats, cache));
            if (f.existsAsFile()) th->setSource (new FileInputSource (f));
        }
        takesState = takes;
        setSize (900, headerH + jmax (1, thumbs.size()) * laneH + 40);
        startTimerHz (10);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        auto r = getLocalBounds();
        auto head = r.removeFromTop (headerH);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText ("Comp takes", head.reduced (12, 0).removeFromTop (22), Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText ("Drag across a take to use that part of it.  Click a take to use it for the whole piece.  Cmd+Z undoes.",
                    head.reduced (12, 0).withTrimmedTop (20).removeFromTop (16), Justification::centredLeft);

        // the comp: which take plays where
        auto comp = head.removeFromBottom (18).reduced (laneLeft, 2).withTrimmedLeft (0);
        comp.setX (laneLeft); comp.setWidth (getWidth() - laneLeft - 10);
        g.setColour (c.bg0); g.fillRoundedRectangle (comp.toFloat(), 3.0f);
        for (auto& piece : pieces())
        {
            auto x1 = timeToX (piece.start), x2 = timeToX (piece.end);
            g.setColour (laneColour (piece.take)); g.fillRoundedRectangle (Rectangle<float> (x1 + 1, (float) comp.getY(), x2 - x1 - 2, (float) comp.getHeight()), 3.0f);
            g.setColour (Colours::black.withAlpha (0.8f)); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText (piece.take >= 0 ? "Take " + String (piece.take + 1) : String ("original"), Rectangle<float> (x1, (float) comp.getY(), x2 - x1, (float) comp.getHeight()), Justification::centred);
        }

        for (int i = 0; i < thumbs.size(); ++i)
        {
            auto lane = laneRect (i);
            g.setColour (c.bg2); g.fillRect (lane);
            g.setColour (c.line); g.fillRect (lane.removeFromBottom (1));
            auto label = Rectangle<int> (0, lane.getY(), laneLeft, lane.getHeight());
            g.setColour (laneColour (i)); g.fillRect (label.removeFromLeft (4));
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            auto nm = names[i];
            if (nm.isEmpty() || nm.contains ("<")) nm = "Take " + String (i + 1);
            g.drawText (nm, label.reduced (8, 0), Justification::centredLeft, true);
            auto wave = lane.withLeft (laneLeft).withRight (getWidth() - 10);
            // where this take is in use: bright; elsewhere: dim
            for (auto& piece : pieces())
                if (piece.take == i)
                {
                    g.setColour (laneColour (i).withAlpha (0.18f));
                    g.fillRect (Rectangle<float> (timeToX (piece.start), (float) wave.getY(), timeToX (piece.end) - timeToX (piece.start), (float) wave.getHeight()));
                }
            g.setColour (laneColour (i).withAlpha (0.85f));
            thumbs[i]->drawChannels (g, wave.reduced (0, 4), base + rangeStart, base + rangeEnd, 1.0f);
        }
        if (dragLane >= 0 && dragA != dragB)
        {
            auto lane = laneRect (dragLane);
            auto a = timeToX (jmin (dragA, dragB)), b = timeToX (jmax (dragA, dragB));
            g.setColour (Colours::white.withAlpha (0.18f)); g.fillRect (Rectangle<float> (a, (float) lane.getY(), b - a, (float) lane.getHeight()));
            g.setColour (Colours::white); g.drawRect (UI::crisp (Rectangle<float> (a, (float) lane.getY(), b - a, (float) lane.getHeight()), 1.0f), 1.0f);
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        dragLane = laneAt (e.y);
        dragA = dragB = xToTime ((float) e.x);
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragLane < 0) return;
        dragB = xToTime ((float) e.x);
        repaint();
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (dragLane >= 0)
        {
            if (e.getDistanceFromDragStart() < 4)
            {
                // the whole piece under the mouse
                for (auto& p : pieces())
                    if (dragA >= p.start && dragA < p.end) { apply (dragLane, p.start, p.end); break; }
            }
            else apply (dragLane, jmin (dragA, dragB), jmax (dragA, dragB));
        }
        dragLane = -1;
        repaint();
    }

    void debugApply (int take, double a, double b) { apply (take, a, b); }
    String debugPieces() const { String o; for (auto& p : pieces()) o << String (p.start, 2) << "-" << String (p.end, 2) << ":" << p.take << " "; return o; }

private:
    static constexpr int headerH = 64, laneH = 64, laneLeft = 110;
    static constexpr double joinMax = 0.0062;       // an overlap up to this is a comp's own crossfade (5 ms)
    Project& project;
    te::ClipTrack::Ptr track;
    double rangeStart = 0, rangeEnd = 1, base = 0;
    StringArray names;
    ValueTree takesState;
    AudioFormatManager formats;
    AudioThumbnailCache cache { 32 };
    OwnedArray<AudioThumbnail> thumbs;
    int dragLane = -1;
    double dragA = 0, dragB = 0;

    struct Piece { double start, end; int take; };

    static bool sameTakes (te::WaveAudioClip& a, te::WaveAudioClip& b)
    {
        auto ta = takesOf (a), tb = takesOf (b);
        if (! ta.isValid() || ! tb.isValid() || ta.getNumChildren() != tb.getNumChildren() || ta.getNumChildren() == 0) return false;
        for (int i = 0; i < ta.getNumChildren(); ++i)
            if (ta.getChild (i)[te::IDs::source] != tb.getChild (i)[te::IDs::source]) return false;
        return true;
    }

    std::vector<Piece> pieces() const
    {
        std::vector<Piece> out;
        if (track == nullptr) return out;
        for (auto c : track->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c))
            {
                auto s = w->getPosition().getStart().inSeconds(), e = w->getPosition().getEnd().inSeconds();
                if (e <= rangeStart + 1.0e-6 || s >= rangeEnd - 1.0e-6) continue;
                if (! sameTakesTree (takesOf (w))) continue;
                out.push_back ({ s, e, TrackHelpers::currentTake (*w) });
            }
        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.start < b.start; });
        // (2026-12-26, arrange-7) at a crossfaded join both pieces give the same place: the cut itself
        for (size_t i = 1; i < out.size(); ++i)
            if (const double o = out[i - 1].end - out[i].start; o > 0.0 && o <= joinMax) out[i].start = jmin (out[i - 1].end, out[i].end);
        return out;
    }

    // (2026-12-26, arrange-7) before a new edit the 5 ms overlaps of the joins go back to their cuts (each split left a 5 ms clip lying over its
    // neighbour); the slivers earlier versions left there go too. The joins get their crossfades again at the end of apply
    // (returned: the right piece of every join that was a crossfade)
    Array<te::WaveAudioClip::Ptr> foldJoins()
    {
        Array<te::WaveAudioClip::Ptr> cs, folded;
        for (auto c : track->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && sameTakesTree (takesOf (w))) cs.add (w);
        std::sort (cs.begin(), cs.end(), [] (auto& x, auto& y)
        {
            const auto a = x->getPosition().time, b = y->getPosition().time;
            return a.getStart() != b.getStart() ? a.getStart() < b.getStart() : a.getEnd() < b.getEnd();
        });
        te::WaveAudioClip::Ptr l;
        for (auto& r : cs)
        {
            if (l != nullptr)
            {
                const auto cut = l->getPosition().getEnd();
                const double o = (cut - r->getPosition().getStart()).inSeconds();
                if (o > 0.0 && o <= joinMax)
                {
                    if ((r->getPosition().getEnd() - cut).inSeconds() < 0.001) { r->removeFromParent(); continue; }
                    r->setStart (cut, true, false);
                    l->setFadeOut (te::TimeDuration()); r->setFadeIn (te::TimeDuration());
                    folded.add (r);
                }
            }
            l = r;
        }
        return folded;
    }

    bool sameTakesTree (const ValueTree& t) const
    {
        if (t.getNumChildren() != takesState.getNumChildren()) return false;
        for (int i = 0; i < t.getNumChildren(); ++i)
            if (t.getChild (i)[te::IDs::source] != takesState.getChild (i)[te::IDs::source]) return false;
        return true;
    }

    Rectangle<int> laneRect (int i) const { return { 0, headerH + i * laneH, getWidth(), laneH }; }
    int laneAt (int y) const { auto i = (y - headerH) / laneH; return y >= headerH && i < thumbs.size() ? i : -1; }
    float timeToX (double t) const { return (float) laneLeft + (float) ((t - rangeStart) / jmax (1.0e-6, rangeEnd - rangeStart)) * (float) (getWidth() - laneLeft - 10); }
    double xToTime (float x) const { return jlimit (rangeStart, rangeEnd, rangeStart + (double) (x - (float) laneLeft) / (double) jmax (1, getWidth() - laneLeft - 10) * (rangeEnd - rangeStart)); }

    static Colour laneColour (int i)
    {
        // (independent UI test 2026-11-12) vivid, no amber / yellow (the house rule): amber -> magenta, yellow -> lime
        const Colour cols[] = { Colour (0xff5b8cff), Colour (0xff48c25a), Colour (0xffd63ad0), Colour (0xffe85d86), Colour (0xff9d6be8), Colour (0xff2db7cc), Colour (0xff8fd93a), Colour (0xffff5a3c) };
        return cols[i % 8];
    }

    // split the pieces at a and b, the middle ones take `take`, short fades at the joins
    void apply (int take, double a, double b)
    {
        if (track == nullptr || b - a < 0.01) return;
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Comp");
        const auto folded = foldJoins();
        for (auto t : { a, b })
            for (auto c : track->getClips())
                if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && sameTakesTree (takesOf (w)))
                    if (w->getPosition().time.contains (te::TimePosition::fromSeconds (t)) && std::abs (w->getPosition().getStart().inSeconds() - t) > 1.0e-4)
                    { track->splitClip (*w, te::TimePosition::fromSeconds (t)); break; }
        std::vector<te::WaveAudioClip*> pieces;
        for (auto c : track->getClips())
            if (auto w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && sameTakesTree (takesOf (w)))
            {
                auto s = w->getPosition().getStart().inSeconds(), e = w->getPosition().getEnd().inSeconds();
                if (s >= a - 1.0e-4 && e <= b + 1.0e-4) TrackHelpers::selectTake (*w, take);
                pieces.push_back (w);
            }
        std::sort (pieces.begin(), pieces.end(), [] (auto* x, auto* y) { return x->getPosition().getStart() < y->getPosition().getStart(); });
        joinPieces (pieces, a, b, folded);
        // the joins: the same take on both sides plays straight through (no fades - they made a dip to silence);
        // where the take changes, the right piece starts 5 ms earlier and the two cross-fade over those 5 ms
        const auto xf = te::TimeDuration::fromSeconds (0.005);
        for (size_t i = 0; i + 1 < pieces.size(); ++i)
        {
            auto* l = pieces[i]; auto* r = pieces[i + 1];
            if (std::abs ((l->getPosition().getEnd() - r->getPosition().getStart()).inSeconds()) > 1.0e-4) continue;
            // (2026-12-26, code-15) elsewhere on the track only the joins folded above: fades made by hand there stay
            const double at = r->getPosition().getStart().inSeconds();
            if ((at < a - 1.0e-3 || at > b + 1.0e-3) && ! folded.contains (te::WaveAudioClip::Ptr (r))) continue;
            if (TrackHelpers::currentTake (*l) == TrackHelpers::currentTake (*r))      // (2026-12-24: the engine's own call is always -1 here, so no seam was cross-faded)
            {
                l->setFadeOut (te::TimeDuration()); r->setFadeIn (te::TimeDuration());
            }
            else
            {
                l->setFadeOut (xf);
                if (r->getPosition().getOffset() >= xf) r->setStart (r->getPosition().getStart() - xf, true, false);
                r->setFadeIn (xf);
            }
        }
        repaint();
    }

    // (2026-12-26, app-1-18) two clips that are one: the same take, gain and settings, the sound goes on without a gap
    static bool continues (te::WaveAudioClip& l, te::WaveAudioClip& r)
    {
        const auto p = l.getPosition(), q = r.getPosition();
        if (std::abs ((p.getEnd() - q.getStart()).inSeconds()) > 1.0e-4) return false;
        if (std::abs ((p.getStartOfSource() - q.getStartOfSource()).inSeconds()) > 1.0e-5) return false;
        if (l.isLooping() || r.isLooping() || l.getIsReversed() || r.getIsReversed()) return false;
        auto bare = [] (te::WaveAudioClip& c)
        {
            auto s = c.state.createCopy();
            for (auto& id : { te::IDs::id, te::IDs::start, te::IDs::length, te::IDs::offset, te::IDs::fadeIn, te::IDs::fadeOut, te::IDs::fadeInType, te::IDs::fadeOutType,
                              te::IDs::fadeInBehaviour, te::IDs::fadeOutBehaviour, Identifier ("maxNoFadeIn") }) s.removeProperty (id, nullptr);
            return s;
        };
        return bare (l).isEquivalentTo (bare (r));
    }
    // only where this edit cut (as the crossfades below): cuts made by hand elsewhere stay
    void joinPieces (std::vector<te::WaveAudioClip*>& pieces, double a, double b, const Array<te::WaveAudioClip::Ptr>& folded)
    {
        for (size_t i = 0; i + 1 < pieces.size();)
        {
            auto *l = pieces[i], *r = pieces[i + 1];
            const double at = r->getPosition().getStart().inSeconds();
            if (((at < a - 1.0e-3 || at > b + 1.0e-3) && ! folded.contains (te::WaveAudioClip::Ptr (r))) || ! continues (*l, *r)) { ++i; continue; }
            const auto end = r->getPosition().getEnd();
            const auto fade = r->getFadeOut(); const auto type = r->getFadeOutType(); const auto how = r->getFadeOutBehaviour();
            r->removeFromParent();
            l->setEnd (end, true);
            l->setFadeOut (fade); l->setFadeOutType (type); l->setFadeOutBehaviour (how);
            pieces.erase (pieces.begin() + (std::ptrdiff_t) i + 1);
        }
    }

    void timerCallback() override { repaint(); }
};
