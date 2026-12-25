#pragma once
// included from Main.cpp

//==============================================================================
// Audio editor: double-click an audio clip (Melodyne clips open Melodyne instead).
// A big view of the clip on the project's bars, with:
//  - the waveform as it plays (warped parts drawn where they play), transients as ticks
//  - warp markers: double-click = add (sticks to a nearby transient), drag = move (on the grid; Shift = free),
//    Option-click or right-click a marker = remove
//  - tools: Warp on / off, Warp to grid, Quantize, Follow tempo, Reverse, Normalize, gain and pitch steps,
//    stretch quality, Melodyne, external editor
// Cmd + wheel zooms, wheel scrolls.
class AudioEditor : public Component, private Timer
{
public:
    AudioEditor (Project& p) : project (p)
    {
        formats.registerBasicFormats();
        auto addB = [this] (UI::FlatButton& b, const String& tip, std::function<void()> fn)
        {
            addAndMakeVisible (b); b.setTooltip (tip); b.onClick = std::move (fn);
        };
        addB (warpB, "Warp markers on / off for this clip", [this] { withClip ("Warp", [] (te::WaveAudioClip& c) { c.setWarpTime (! c.getWarpTime()); }); });
        addB (gridB, "Move every transient onto the grid with warp markers (no cuts)", [this] { withClip ("Warp to grid", [this] (te::WaveAudioClip& c) { Warp::warpToGrid (c, gridBeats(), 1.0f); }); transients.clear(); });
        addB (quantB, "Audio quantize: cut at the hits and move them onto the grid", [this] { withClip ("Audio quantize", [this] (te::WaveAudioClip& c) { Tools::quantizeAudio (c, gridBeats(), 1.0f); }); transients.clear(); });
        addB (tempoB, "Follow the project tempo", [this] { withClip ("Follow tempo", [] (te::WaveAudioClip& c)
        {
            if (c.getAutoTempo()) c.setAutoTempo (false);
            else Warp::followTempo (c, Warp::analyse (c.edit.engine, c.getOriginalFile()));
        }); });
        addB (revB, "Reverse", [this] { withClip ("Reverse", [] (te::WaveAudioClip& c) { c.setIsReversed (! c.getIsReversed()); }); });
        addB (normB, "Normalize to -1 dB peak", [this] { withClip ("Normalize", [] (te::WaveAudioClip& c) { Tools::normaliseClip (c, -1.0f, false); }); });
        addB (gainDownB, "Clip gain -1 dB", [this] { withClip ("Clip gain", [] (te::WaveAudioClip& c) { c.setGainDB (c.getGainDB() - 1.0f); }); });
        addB (gainUpB, "Clip gain +1 dB", [this] { withClip ("Clip gain", [] (te::WaveAudioClip& c) { c.setGainDB (c.getGainDB() + 1.0f); }); });
        addB (pitchDownB, "Pitch -1 semitone", [this] { withClip ("Clip pitch", [] (te::WaveAudioClip& c) { c.setPitchChange (c.getPitchChange() - 1.0f); }); });
        addB (pitchUpB, "Pitch +1 semitone", [this] { withClip ("Clip pitch", [] (te::WaveAudioClip& c) { c.setPitchChange (c.getPitchChange() + 1.0f); }); });
        addB (melB, "Open this clip in Melodyne (ARA)", [this] { if (onMelodyne && clip != nullptr) onMelodyne (*clip); });
        addB (extB, "Open in the external editor (iZotope RX...)", [this] { if (clip != nullptr) ClipProperties::openInEditor (project, clip.get(), 0); });
        addB (closeB, "Close (Esc)", [this] { if (onClose) onClose(); });
        addAndMakeVisible (modeBox);
        for (int i = 0; i < (int) StretchModes::all().size(); ++i) modeBox.addItem (StretchModes::all()[(size_t) i].name, i + 1);
        modeBox.setTooltip ("Pitch shift / time stretch mode (Soloist = a single voice, no phasiness)");
        modeBox.onChange = [this]
        {
            auto i = modeBox.getSelectedId() - 1;
            if (isPositiveAndBelow (i, (int) StretchModes::all().size()))
                withClip ("Stretch mode", [m = StretchModes::all()[(size_t) i].mode] (te::WaveAudioClip& c) { c.setTimeStretchMode (m); });
        };
        setWantsKeyboardFocus (true);
        startTimerHz (20);
    }

    std::function<void()> onClose;
    std::function<void (te::WaveAudioClip&)> onMelodyne;


    void setClip (te::WaveAudioClip* c)
    {
        clip = c;
        transients.clear();
        thumb = nullptr;
        if (clip != nullptr)
        {
            thumb = std::make_unique<AudioThumbnail> (512, formats, cache);
            thumb->setSource (new FileInputSource (clip->getOriginalFile()));
            // show the whole clip with a little room around it
            auto s = clip->getPosition().getStart().inSeconds(), e = clip->getPosition().getEnd().inSeconds();
            auto pad = (e - s) * 0.06;
            viewStart = jmax (0.0, s - pad); viewEnd = e + pad;
        }
        refreshButtons();
        repaint();
    }

    te::WaveAudioClip* getClip() const { return clip.get(); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (0, 0, getWidth(), 1);
        auto view = viewArea();
        g.setColour (c.lane); g.fillRect (view);
        if (clip == nullptr || thumb == nullptr)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText ("Double-click an audio clip to edit it here", view, Justification::centred);
            return;
        }
        auto& ts = project.getEdit().tempoSequence;

        // bars and grid
        {
            auto ruler = view.removeFromTop (rulerH);
            g.setColour (c.ruler); g.fillRect (ruler);
            auto b0 = (int) std::floor (ts.toBeats (te::TimePosition::fromSeconds (viewStart)).inBeats());
            auto b1 = (int) std::ceil (ts.toBeats (te::TimePosition::fromSeconds (viewEnd)).inBeats());
            auto pxPerBeat = (double) view.getWidth() / jmax (1, b1 - b0);
            for (auto& at : Tools::barsBetween (ts, b0, b1))         // (2026-12-26, midi-6: the bars of the time signature)
            for (int k = 0; at.start + k < at.end - 1.0e-6; ++k)
            {
                auto x = timeToX (ts.toTime (te::BeatPosition::fromBeats (at.start + k)).inSeconds());
                if (x < view.getX() - 40 || x > view.getRight()) continue;
                const bool bar = k == 0;
                if (! bar && pxPerBeat < 12) continue;
                g.setColour (bar ? c.line2 : c.line.withAlpha (0.6f));
                g.fillRect ((float) x, (float) view.getY(), 1.0f, (float) view.getHeight());
                if (bar)
                {
                    g.setColour (c.text2); g.setFont (FontOptions (UI::fs (10.0f)));
                    g.drawText (String (at.number), (int) x + 3, ruler.getY() + 2, 40, ruler.getHeight() - 4, Justification::centredLeft);
                }
            }
        }

        // the clip
        auto pos = clip->getPosition();
        auto cs = pos.getStart().inSeconds(), ce = pos.getEnd().inSeconds();
        auto col = TrackHelpers::clipColour (*clip);
        if (col.isTransparent()) if (auto t = clip->getTrack()) col = TrackHelpers::colourOf (*t);
        auto clipRect = Rectangle<float> ((float) timeToX (cs), (float) view.getY() + 2.0f, (float) (timeToX (ce) - timeToX (cs)), (float) view.getHeight() - 4.0f);
        // the clip as it looks in the arrange: its body in the track colour, the waveform in the same ink
        const bool muted = clip->isMuted();
        g.setColour (ClipLook::body (col, muted, false)); g.fillRoundedRectangle (clipRect, 5.0f);

        // waveform, segment by segment (between warp markers each part is drawn where it plays)
        if (thumb->isFullyLoaded())
        {
            Graphics::ScopedSaveState sss (g);
            g.reduceClipRegion (clipRect.toNearestInt());
            g.setColour (ClipLook::ink (col, muted));
            auto zoom = jlimit (0.0f, 32.0f, Decibels::decibelsToGain (clip->getGainDB(), -100.0f));
            auto file = clip->getOriginalFile();
            if (file != waveFile)
            {
                waveFile = file;
                auto& fm = project.engine.getAudioFileFormatManager().readFormatManager;
                waveReader.reset (fm.createReaderFor (file));
                wavePeaks = Peaks::Cache::get().find (file, fm);
            }
            auto drawWave = [&] (Rectangle<float> r, double a, double b)
            {
                // only the part on screen (zoomed far in a clip is very wide)
                auto vis = g.getClipBounds().toFloat();
                auto x0 = jmax (r.getX(), vis.getX()), x1 = jmin (r.getRight(), vis.getRight());
                if (x1 <= x0) return;
                auto ta = a + (b - a) * (x0 - r.getX()) / r.getWidth(), tb = a + (b - a) * (x1 - r.getX()) / r.getWidth();
                r = r.withX (x0).withWidth (x1 - x0);
                te::TimeRange range (te::TimePosition::fromSeconds (ta), te::TimePosition::fromSeconds (tb));
                if (thumb->getNumChannels() > 1 && r.getHeight() > 30)
                {
                    auto top = r.removeFromTop (r.getHeight() / 2);
                    drawWaveSmooth (g, *thumb, waveReader.get(), top, range, 0, zoom, wavePeaks.get());
                    drawWaveSmooth (g, *thumb, waveReader.get(), r, range, 1, zoom, wavePeaks.get());
                }
                else drawWaveSmooth (g, *thumb, waveReader.get(), r, range, 0, zoom, wavePeaks.get());
            };
            const double off = contentAtStart();
            auto speed = Tools::fileRate (*clip);
            auto drawPart = [&] (double srcA, double srcB, double tA, double tB)
            {
                auto r = Rectangle<float> ((float) timeToX (tA), clipRect.getY() + 3.0f, (float) (timeToX (tB) - timeToX (tA)), clipRect.getHeight() - 6.0f);
                if (r.getWidth() < 1.0f || srcB <= srcA) return;
                if (clip->getIsReversed())
                {
                    auto len = thumb->getTotalLength();
                    auto a = len - srcB, b = len - srcA;
                    Graphics::ScopedSaveState s2 (g);
                    g.addTransform (AffineTransform::scale (-1.0f, 1.0f, r.getCentreX(), 0.0f));
                    drawWave (r, a, b);
                }
                else drawWave (r, srcA, srcB);
            };
            // (2026-12-26, midi-18) a looped clip: round by round, each the loop's part of the file
            for (auto& r : rounds())
            {
                const double a = cs + r.from, b = cs + r.to;             // where this round plays
                if (timeToX (b) < view.getX() || timeToX (a) > view.getRight()) continue;
                Graphics::ScopedSaveState round (g);
                if (clip->isLooping()) g.reduceClipRegion (Rectangle<float> ((float) timeToX (a), clipRect.getY(), (float) (timeToX (b) - timeToX (a)), clipRect.getHeight()).getSmallestIntegerContainer());
                if (clip->getWarpTime() && clip->getWarpTimeManager().getMarkers().size() >= 2)
                {
                    // (midi-17) the markers' times are the file's: / speed, or the wave of a stretched clip stands beside its markers
                    auto& ms = clip->getWarpTimeManager().getMarkers();
                    for (int i = 0; i + 1 < ms.size(); ++i)
                        drawPart (ms[i]->sourceTime.inSeconds(), ms[i + 1]->sourceTime.inSeconds(),
                                  cs + ms[i]->warpTime.inSeconds() / speed - off + r.later, cs + ms[i + 1]->warpTime.inSeconds() / speed - off + r.later);
                }
                else drawPart ((r.from - r.later + off) * speed, (r.to - r.later + off) * speed, a, b);
                if (r.later > 0.0) { g.setColour (Colours::black.withAlpha (0.35f)); g.fillRect ((float) timeToX (a), clipRect.getY(), 1.0f, clipRect.getHeight()); g.setColour (ClipLook::ink (col, muted)); }
            }
        }
        else
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Reading the audio...", clipRect, Justification::centred);
        }

        // transients
        updateTransients();
        g.setColour (c.text.withAlpha (0.35f));
        for (auto h : transients)
        {
            auto x = (float) timeToX (cs + h);
            g.fillRect (x, clipRect.getY(), 1.0f, 6.0f);
        }

        // warp markers
        if (clip->getWarpTime())
        {
            auto& ms = clip->getWarpTimeManager().getMarkers();
            for (int i = 1; i < ms.size() - 1; ++i)
            {
                auto x = markerX (i);
                bool moved = std::abs (ms[i]->warpTime.inSeconds() - ms[i]->sourceTime.inSeconds()) > 0.001;
                auto mc = Colour (0xffff7a2e).withAlpha (moved ? 1.0f : 0.6f);
                if (i == dragMarker || i == hoverMarker) mc = mc.brighter (0.3f);
                g.setColour (mc.withAlpha (0.45f)); g.fillRect (x - 0.5f, clipRect.getY(), 1.5f, clipRect.getHeight());
                Path p; p.addTriangle (x - 6.0f, clipRect.getY(), x + 6.0f, clipRect.getY(), x, clipRect.getY() + 9.0f);
                g.setColour (mc); g.fillPath (p);
            }
        }

        // playhead
        auto ph = timeToX (project.getEdit().getTransport().getPosition().inSeconds());
        g.setColour (c.text); g.fillRect ((float) ph, (float) view.getY(), 1.0f, (float) view.getHeight());

        // hint
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText (clip->getWarpTime() ? "double-click: add a warp marker   drag a marker: move it (Shift: free)   Option-click: remove   Cmd+wheel: zoom"
                                        : "Warp is off: switch it on to stretch with markers   Cmd+wheel: zoom",
                    getLocalBounds().removeFromBottom (16).reduced (10, 0), Justification::centredLeft);
    }

    void resized() override
    {
        auto bar = getLocalBounds().removeFromTop (toolH).reduced (8, 5);
        auto place = [&bar] (Component& comp, int w) { comp.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (4); };
        closeB.setBounds (bar.removeFromRight (26));
        bar.removeFromLeft (200);                // the clip name is drawn here
        place (warpB, 54); place (gridB, 92); place (quantB, 70); place (tempoB, 92); bar.removeFromLeft (6);
        place (revB, 64); place (normB, 74); place (gainDownB, 44); place (gainUpB, 44); place (pitchDownB, 44); place (pitchUpB, 44); bar.removeFromLeft (6);
        place (modeBox, 130); bar.removeFromLeft (6);
        place (melB, 82);
        place (extB, jlimit (98, 170, GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f), Font::bold), extB.getButtonText()) + 22));
    }

    void paintOverChildren (Graphics& g) override
    {
        auto& c = P();
        auto bar = getLocalBounds().removeFromTop (toolH).reduced (12, 5);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        String t = clip != nullptr ? clip->getName() : String ("Audio editor");
        if (clip != nullptr)
        {
            Warp::Info info; Warp::known (clip->getOriginalFile(), info);       // (2026-12-24: only what is known; it read the file while drawing)
            g.drawText (t, bar.removeFromLeft (196).removeFromTop (16), Justification::centredLeft, true);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
            String sub;
            if (info.bpm > 0 && ! info.oneShot) sub << String (info.bpm, 1) << " BPM  ";
            if (info.root >= 0) sub << Warp::keyName (info.root, info.minor) << "  ";
            sub << String (clip->getGainDB(), 1) << " dB";
            if (std::abs (clip->getPitchChange()) > 0.01f) sub << "  " << (clip->getPitchChange() > 0 ? "+" : "") << String (clip->getPitchChange(), 0) << " st";
            g.drawText (sub, getLocalBounds().removeFromTop (toolH).reduced (12, 5).removeFromLeft (196).withTrimmedTop (16), Justification::centredLeft, true);
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        auto m = markerAt (e.position);
        if (m != hoverMarker) { hoverMarker = m; repaint(); }
        setMouseCursor (m >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }

    // (307) the user's mouse actions on a stretch marker (the keys read through the table, then the standard code)
    void mouseDown (const MouseEvent& e0) override
    {
        if (clip != nullptr && markerAt (e0.position) >= 0)
        {
            auto r = MouseActions::resolve ("marker", e0.mods);
            if (r.special == MouseActions::nothing) { dragMarker = -1; return; }
            mouseDownStd (MouseActions::withMods (e0, r.mods));
            return;
        }
        mouseDownStd (e0);
    }

    void mouseDownStd (const MouseEvent& e)
    {
        if (clip == nullptr) return;
        auto m = markerAt (e.position);
        if (m >= 0 && (e.mods.isAltDown() || e.mods.isPopupMenu()))
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Remove warp marker");
            clip->getWarpTimeManager().removeMarker (m);
            hoverMarker = -1; repaint();
            return;
        }
        dragMarker = m;
        if (m >= 0) project.getEdit().getUndoManager().beginNewTransaction ("Move warp marker");
        else if (viewArea().contains (e.getPosition()) && e.y > viewArea().getY() + rulerH)
            project.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, xToTime (e.x))));
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (clip == nullptr || dragMarker < 0) return;
        const double cs = clip->getPosition().getStart().inSeconds(), off = contentAtStart();
        auto t = snap (xToTime (e.x), MouseActions::resolve ("marker", e.mods).mods.isShiftDown());
        clip->getWarpTimeManager().moveMarker (dragMarker, te::TimePosition::fromSeconds ((t - cs + off) * Tools::fileRate (*clip)));
        repaint();
    }

    void mouseUp (const MouseEvent&) override { dragMarker = -1; repaint(); }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (clip == nullptr || ! viewArea().contains (e.getPosition())) return;
        auto cs = clip->getPosition().getStart().inSeconds(), off = clip->getPosition().getOffset().inSeconds();
        auto t = xToTime (e.x);
        if (t <= cs || t >= clip->getPosition().getEnd().inSeconds()) return;
        if (auto rs = rounds(); rs.empty() || t >= cs + rs.front().to) return;       // (midi-18: no markers in a loop's repeats)
        // stick to a transient within 30 ms
        double best = 0.03;
        for (auto h : transients) if (std::abs (cs + h - t) < best) { best = std::abs (cs + h - t); t = cs + h; }
        project.getEdit().getUndoManager().beginNewTransaction ("Add warp marker");
        const double loopShift = contentAtStart() - off;      // (a looped clip starts at its loop, not at its offset)
        // the marker sits on the audio that plays there now, and that audio is pulled at once to the
        // nearest grid line (a late / early word lands on the beat); Shift = stays where it is
        StretchMarkers::placeAndPull (*clip, t - cs + loopShift, snap (t, e.mods.isShiftDown()) - cs + loopShift);
        repaint();
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        auto span = viewEnd - viewStart;
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            auto at = xToTime (e.x);
            auto f = std::pow (0.85, w.deltaY * 4.0);
            auto ns = jlimit (0.05, 3600.0, span * f);
            viewStart = jmax (0.0, at - (at - viewStart) * ns / span);
            viewEnd = viewStart + ns;
        }
        else
        {
            auto d = -(w.deltaX != 0 ? w.deltaX : w.deltaY) * span * 0.3;
            viewStart = jmax (0.0, viewStart + d); viewEnd = viewStart + span;
        }
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::escapeKey) { if (onClose) onClose(); return true; }
        return false;
    }

private:
    static constexpr int toolH = 38, rulerH = 18;
    Project& project;
    te::WaveAudioClip::Ptr clip;
    AudioFormatManager formats;
    AudioThumbnailCache cache { 8 };
    std::unique_ptr<AudioThumbnail> thumb;
    File waveFile;                                       // the exact samples zoomed in, the peak file further out
    std::unique_ptr<AudioFormatReader> waveReader;
    std::shared_ptr<const Peaks::Data> wavePeaks;
    std::vector<double> transients;
    // (2026-12-24) the hits of the file are found once, on a background thread (paint read the whole clip, again and again
    // for a clip without hits); here only where they play in the clip
    void updateTransients()
    {
        if (clip == nullptr) return;
        auto& src = Tools::transientsWhenReady (*clip, [safe = Component::SafePointer<Component> (this)] { if (safe != nullptr) safe->repaint(); });
        const auto pos = clip->getPosition();
        const double off = contentAtStart(), len = pos.getLength().inSeconds(), rate = Tools::fileRate (*clip);
        const auto rs = rounds();
        transients.clear();
        if (clip->getIsReversed()) return;
        const bool warp = clip->getWarpTime();
        for (auto t : src)
        {
            const double h = (warp ? clip->getWarpTimeManager().sourceTimeToWarpTime (te::TimePosition::fromSeconds (t)).inSeconds() : t) / rate - off;
            for (auto& r : rs)
                if (h + r.later >= r.from && h + r.later <= jmin (len, r.to)) transients.push_back (h + r.later);
        }
    }

    // (2026-12-26, midi-18) the parts of the clip that play the file in one go, in seconds from the clip's start: one, or a round
    // of the loop each (later: how much later than the first round)
    struct Round { double from, to, later; };
    std::vector<Round> rounds() const
    {
        const double len = clip->getPosition().getLength().inSeconds(), ll = clip->isLooping() ? clip->getLoopRange().getLength().inSeconds() : 0.0;
        if (ll < 0.02) return { { 0.0, len, 0.0 } };
        std::vector<Round> out;
        const double f = std::fmod (jmax (0.0, clip->getPosition().getOffset().inSeconds()), ll);
        for (int k = 0; k * ll - f < len && k < 20000; ++k) out.push_back ({ jmax (0.0, k * ll - f), jmin (len, (k + 1) * ll - f), k * ll });
        return out;
    }
    // what plays at the clip's start, in seconds of its content
    double contentAtStart() const
    {
        const double off = clip->getPosition().getOffset().inSeconds(), ll = clip->isLooping() ? clip->getLoopRange().getLength().inSeconds() : 0.0;
        return ll < 0.02 ? off : clip->getLoopRange().getStart().inSeconds() + std::fmod (jmax (0.0, off), ll);
    }
    int64 lastSeen = 0;                          // (midi-19 / 41) the state the window was last drawn from
    double viewStart = 0, viewEnd = 10;
    int dragMarker = -1, hoverMarker = -1;
    UI::FlatButton warpB { "Warp" }, gridB { "Warp to grid" }, quantB { "Quantize" }, tempoB { "Follow tempo" },
                   revB { "Reverse" }, normB { "Normalize" }, gainDownB { "-1 dB" }, gainUpB { "+1 dB" },
                   pitchDownB { "-1 st" }, pitchUpB { "+1 st" }, melB { "Melodyne" }, extB { "Ext. editor" },
                   closeB { juce::CharPointer_UTF8 ("\xc3\x97") };
    ComboBox modeBox;

    double gridBeats() const { return getGrid ? getGrid() : 0.25; }
public:
    std::function<double()> getGrid;           // the arrange grid (beats)
private:

    Rectangle<int> viewArea() const { return getLocalBounds().withTrimmedTop (toolH).withTrimmedBottom (16).reduced (8, 0); }
    double timeToX (double t) const { auto v = viewArea(); return v.getX() + (t - viewStart) / jmax (1.0e-6, viewEnd - viewStart) * v.getWidth(); }
    double xToTime (int x) const { auto v = viewArea(); return viewStart + (double) (x - v.getX()) / jmax (1, v.getWidth()) * (viewEnd - viewStart); }

    float markerX (int i) const
    {
        auto& ms = clip->getWarpTimeManager().getMarkers();
        return (float) timeToX (clip->getPosition().getStart().inSeconds() + ms[i]->warpTime.inSeconds() / Tools::fileRate (*clip) - contentAtStart());
    }

    int markerAt (Point<float> p) const
    {
        if (clip == nullptr || ! clip->getWarpTime()) return -1;
        auto& ms = clip->getWarpTimeManager().getMarkers();
        for (int i = 1; i < ms.size() - 1; ++i)
            if (std::abs (markerX (i) - p.x) < 6.0f) return i;
        return -1;
    }

    double snap (double t, bool free) const
    {
        if (free) return t;
        auto& ts = project.getEdit().tempoSequence;
        // (2026-12-26, midi-6 / 7: the note value and the bars of the time signature)
        const auto at = te::TimePosition::fromSeconds (jmax (0.0, t));
        const double g = gridBeats(), step = g >= 4.0 - 1.0e-6 ? 0.0 : g * Tools::beatsPerQuarter (ts, at);
        return ts.toTime (te::BeatPosition::fromBeats (Tools::snapInBar (ts, ts.toBeats (at).inBeats(), step, false))).inSeconds();
    }

    void withClip (const String& what, std::function<void (te::WaveAudioClip&)> fn)
    {
        if (clip == nullptr) return;
        project.getEdit().getUndoManager().beginNewTransaction (what);
        fn (*clip);
        refreshButtons();
        repaint();
    }

    void refreshButtons()
    {
        bool has = clip != nullptr;
        for (auto* b : { &warpB, &gridB, &quantB, &tempoB, &revB, &normB, &gainDownB, &gainUpB, &pitchDownB, &pitchUpB, &melB, &extB })
            b->setEnabled (has);
        modeBox.setEnabled (has);
        if (! has) return;
        warpB.setToggleState (clip->getWarpTime(), dontSendNotification);
        tempoB.setToggleState (clip->getAutoTempo(), dontSendNotification);
        revB.setToggleState (clip->getIsReversed(), dontSendNotification);
        auto m = clip->getTimeStretchMode();
        int sel = 0;
        for (int i = 0; i < (int) StretchModes::all().size(); ++i) if (StretchModes::all()[(size_t) i].mode == m) sel = i + 1;
        modeBox.setSelectedId (sel, dontSendNotification);
    }

    void timerCallback() override
    {
        if (clip != nullptr && clip->getTrack() == nullptr) setClip (nullptr);        // deleted
        if (isShowing())
        {   // the button names the external editor chosen in the settings
            auto n = ExternalEditors::shortName (0);
            auto t = n.isEmpty() ? String ("Ext. editor") : n;
            if (extB.getButtonText() != t)
            {
                extB.setButtonText (t);
                extB.setTooltip (n.isEmpty() ? String ("Open in the external editor (choose one in the settings)") : "Open in " + ExternalEditors::name (0));
                resized();
            }
        }
        if (isShowing() && clip != nullptr)
        {
            refreshButtons();
            // redraw for the playhead while playing, and (2026-12-26, midi-19 / 41) when the clip, its place, the playhead or the
            // loaded picture is not what was drawn: Undo, a change in the arrange, "Reading the audio..."
            const auto pos = clip->getPosition();
            const int64 now = UI::treeHash (clip->state) * 31 + (int64) (pos.getStart().inSeconds() * 1.0e6) * 7 + (int64) (project.getEdit().getTransport().getPosition().inSeconds() * 1.0e4) * 131
                            + (int64) (Tools::fileRate (*clip) * 1.0e6) * 17 + (thumb != nullptr && thumb->isFullyLoaded() ? 1 : 0);
            if (now != lastSeen || project.getEdit().getTransport().isPlaying()) { lastSeen = now; repaint(); }
        }
    }
};
