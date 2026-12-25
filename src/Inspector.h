#pragma once
// included from Main.cpp (after Arrange.h: uses Warp, Tools, Chords)

//==============================================================================
// Region inspector on top of the left track panel: the selected clip(s) at a glance.
// Values are changed by dragging up/down, double-click types a number, choices open a
// menu. With several clips selected every change goes to all of them.
//   Region: Mute · Loop · Quantize · Q-Strength · Transpose · Fine Tune · Follow · Gain
//   More  : Delay · Fade In + curve · Fade Out + curve · Reverse · Channels · Velocity · info
class RegionInspector : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    static constexpr int headerH = 22, rowH = 19, minWidth = 176;

    RegionInspector (Project& p) : project (p) { startTimerHz (6); setRepaintsOnMouseActivity (true); }

    std::function<void()> onLayoutChanged;

    void releaseEdit() { clips.clear(); lastKey.clear(); dragRow = -1; }

    bool isOpen() const       { return true; }      // always open: region, or the selected track when no clip is selected
    bool isMoreOpen() const   { return Settings::get().getBoolValue ("regionInspectorMore", false); }

    int idealHeight() const
    {
        if (clips.empty())
            return headerH + (int) trackRows().size() * rowH + 6;
        return headerH + rowsFor (false).size() * rowH + rowH + (isMoreOpen() ? rowsFor (true).size() * rowH : 0) + 6;
    }

    //==============================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        auto r = getLocalBounds();
        auto head = r.removeFromTop (headerH);
        // section header (Logic's inspector): a chevron, "Track:" / "Clip:" in grey, the name in white,
        // the track's colour as a small glass tile with its icon
        g.setGradientFill (ColourGradient (c.bg2.brighter (0.05f), 0, (float) head.getY(), c.bg2, 0, (float) head.getBottom(), false));
        g.fillRect (head);
        g.setColour (Colours::black.withAlpha (0.35f)); g.fillRect (head.removeFromBottom (1));
        auto* tr = project.selectedTrack.get();
        if (tr == nullptr && clips.empty() && ! project.masterSelected) return;   // an empty project: nothing to show
        auto hr = head.reduced (8, 0);
        {
            Path chev; auto cx = (float) hr.getX() + 4.0f, cy = (float) hr.getCentreY();
            chev.startNewSubPath (cx - 3.5f, cy - 1.8f); chev.lineTo (cx, cy + 1.8f); chev.lineTo (cx + 3.5f, cy - 1.8f);
            g.setColour (c.text2); g.strokePath (chev, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
            hr.removeFromLeft (14);
        }
        if (tr != nullptr && clips.empty() && ! project.masterSelected)
        {
            TrackIcons::drawTile (g, TrackIcons::keyFor (*tr), hr.removeFromRight (16).withSizeKeepingCentre (16, 16).toFloat(), TrackHelpers::colourOf (*tr));
            hr.removeFromRight (6);
        }
        String kind = ! clips.empty() ? "Clip:" : "Track:";
        String name = ! clips.empty() ? (clips.size() == 1 ? clips[0]->getName() : String ((int) clips.size()) + " selected")
                                      : project.masterSelected ? String ("Master") : tr != nullptr ? tr->getName() : String ("-");
        g.setFont (FontOptions (UI::fs (11.5f)));
        g.setColour (c.text2);
        auto kw = (int) std::ceil (GlyphArrangement::getStringWidth (g.getCurrentFont(), kind)) + 5;
        g.drawText (kind, hr.removeFromLeft (kw), Justification::centredLeft);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        g.drawText (name, hr, Justification::centredLeft, true);
        auto drawRows = [&] (const std::vector<Row>& rows)
        {
            for (auto& row : rows)
            {
                auto rr = r.removeFromTop (rowH);
                bool hot = rr.contains (getMouseXYRelative()) && isMouseOver() && row.enabled;
                if (hot) { g.setColour (c.bg2.brighter (0.06f)); g.fillRect (rr); }
                auto split = labelWidth();
                g.setColour (row.enabled ? c.text2.withAlpha (0.85f) : c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (row.label + ":", rr.withWidth (split - 6), Justification::centredRight, true);
                auto vr = rr.withTrimmedLeft (split).withTrimmedRight (6);
                if (row.kind == Kind::toggle)
                {
                    // a macOS checkbox: dark inset box, blue with a white tick when on
                    auto box = vr.removeFromLeft (14).withSizeKeepingCentre (12, 12).toFloat();
                    const bool on = row.get() > 0.5;
                    g.setColour (on ? c.accent : Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (box, 3.0f);
                    g.setColour (on ? Colours::white.withAlpha (0.25f) : Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (box.reduced (0.5f), 3.0f, 0.8f);
                    if (on)
                    {
                        Path tick; tick.startNewSubPath (box.getX() + 2.8f, box.getCentreY()); tick.lineTo (box.getX() + 5.2f, box.getBottom() - 3.0f); tick.lineTo (box.getRight() - 2.6f, box.getY() + 3.0f);
                        g.setColour (Colours::white); g.strokePath (tick, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
                    }
                }
                else
                {
                    g.setColour (row.enabled ? c.text : c.text3);
                    g.setFont (FontOptions (UI::fs (11.0f)));
                    g.drawText (row.text(), vr, Justification::centredLeft, true);
                    if (row.kind == Kind::choice && row.enabled)
                    {
                        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.0f)));
                        g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x87\x95")), vr, Justification::centredRight);
                    }
                }
            }
        };
        if (clips.empty()) { drawRows (trackRows()); return; }
        drawRows (rowsFor (false));
        auto more = r.removeFromTop (rowH);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText (String (juce::CharPointer_UTF8 (isMoreOpen() ? "\xe2\x96\xbc More" : "\xe2\x96\xb6 More")), more.withTrimmedLeft (8), Justification::centredLeft);
        if (isMoreOpen()) drawRows (rowsFor (true));
    }

    void mouseDown (const MouseEvent& e) override
    {
        dragRow = -1;
        if (e.y < headerH) return;
        if (clips.empty())
        {
            auto rows = trackRows();
            auto i = (e.y - headerH) / rowH;
            if (! isPositiveAndBelow (i, (int) rows.size())) return;
            auto& rw = rows[(size_t) i];
            if (! rw.enabled) return;
            if (rw.kind == Kind::toggle) { begin (rw.label); rw.set (rw.get() > 0.5 ? 0.0 : 1.0); repaint(); return; }
            if (rw.kind == Kind::choice) { showChoices (rw); return; }
            if (e.mods.isCommandDown()) { startTyping (i, false, true); return; }
            dragRow = i; dragMore = false; dragTrack = true; dragStartValue = rw.get();
            begin (rw.label);
            return;
        }
        dragTrack = false;
        auto [row, more] = rowAt (e.y);
        if (row == -2) { Settings::get().setValue ("regionInspectorMore", ! isMoreOpen()); relayout(); return; }
        if (row < 0) return;
        auto rows = rowsFor (more);
        auto& rw = rows[(size_t) row];
        if (! rw.enabled) return;
        if (rw.kind == Kind::toggle) { begin (rw.label); rw.set (rw.get() > 0.5 ? 0.0 : 1.0); repaint(); return; }
        if (rw.kind == Kind::choice) { showChoices (rw); return; }
        if (e.mods.isCommandDown()) { startTyping (row, more, false); return; }
        dragRow = row; dragMore = more; dragStartValue = rw.get(); lastDragY = e.y;
        begin (rw.label);
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragRow < 0) return;
        auto rows = dragTrack ? trackRows() : rowsFor (dragMore);
        if (! isPositiveAndBelow (dragRow, (int) rows.size())) return;
        auto& rw = rows[(size_t) dragRow];
        auto steps = std::round ((e.getMouseDownY() - e.y) / (e.mods.isShiftDown() ? 12.0 : 4.0));
        auto v = jlimit (rw.min, rw.max, dragStartValue + steps * rw.step);
        if (v != rw.get()) { rw.set (v); repaint(); }
    }

    void mouseUp (const MouseEvent&) override { dragRow = -1; }

    // double-click = back to the default value (everywhere in Max Studio); ⌘-click = type a value
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (e.y < headerH) return;
        int row = -1; bool more = false;
        std::vector<Row> rows;
        if (clips.empty()) { rows = trackRows(); row = (e.y - headerH) / rowH; }
        else { auto rm = rowAt (e.y); row = rm.first; more = rm.second; rows = rowsFor (more); }
        if (! isPositiveAndBelow (row, (int) rows.size())) return;
        auto& rw = rows[(size_t) row];
        if (! rw.enabled || rw.kind == Kind::toggle) return;
        begin (rw.label);
        rw.set (defaultFor (rw.label, rw.min, rw.max));
        dragRow = -1;
        repaint();
    }

    static double defaultFor (const String& label, double mn, double mx)
    {
        if (label == "Q-Strength") return 100.0;
        return jlimit (mn, mx, 0.0);
    }

    void startTyping (int row, bool more, bool track)
    {
        auto rows = track ? trackRows() : rowsFor (more);
        if (! isPositiveAndBelow (row, (int) rows.size())) return;
        auto rw = rows[(size_t) row];
        if (rw.kind != Kind::number || ! rw.enabled) return;
        auto* ed = new TextEditor();
        addAndMakeVisible (ed);
        auto y = track ? headerH + row * rowH : rowY (row, more);
        ed->setBounds (labelWidth(), y, getWidth() - labelWidth() - 6, rowH);
        ed->setText (String (rw.get(), rw.step < 1.0 ? 1 : 0));
        ed->selectAll(); ed->grabKeyboardFocus();
        auto label = rw.label;
        auto commit = [this, ed, label, more, row, track]
        {
            auto rs = track ? trackRows() : rowsFor (more);
            if (isPositiveAndBelow (row, (int) rs.size()) && rs[(size_t) row].label == label)
            {
                begin (label);
                rs[(size_t) row].set (jlimit (rs[(size_t) row].min, rs[(size_t) row].max, ed->getText().getDoubleValue()));
            }
            MessageManager::callAsync ([ed] { delete ed; });
            repaint();
        };
        ed->onReturnKey = commit; ed->onFocusLost = commit;
        ed->onEscapeKey = [ed] { MessageManager::callAsync ([ed] { delete ed; }); };
    }

    void mouseMove (const MouseEvent&) override { repaint(); }

public:
    enum class Kind { toggle, number, choice };
    struct Row
    {
        String label;
        Kind kind = Kind::number;
        double min = 0, max = 1, step = 1;
        std::function<double()> get;
        std::function<void (double)> set;
        std::function<String()> text;
        StringArray choices;   // for Kind::choice, value = index
        bool enabled = true;
    };

    // (the Smart Inspector shows these rows in its own design, 2026-11-09: the old inspector is not shown any more)
    std::vector<Row> clipRowsNow (bool more) { syncSelection(); return rowsFor (more); }
    std::vector<Row> trackRowsNow() const { return trackRows(); }
    bool hasClips() { syncSelection(); return ! clips.empty(); }
    void beginEdit (const String& what) { begin (what); }
    void syncSelection()
    {
        std::vector<te::Clip::Ptr> now;
        if (project.getEditPtr() != nullptr)
            for (auto c : project.getSelection().getItemsOfType<te::Clip>()) now.push_back (c);
        clips = now;
    }

private:
    Project& project;
    std::vector<te::Clip::Ptr> clips;
    int dragRow = -1; bool dragMore = false, dragTrack = false; double dragStartValue = 0; int lastDragY = 0;
    String lastKey;

    int labelWidth() const { return jlimit (60, 100, (int) (getWidth() * 0.46f)); }

    void relayout() { repaint(); if (onLayoutChanged) onLayoutChanged(); }

    void begin (const String& what) { project.getEdit().getUndoManager().beginNewTransaction ("Clip: " + what); }

    int rowY (int row, bool more) const
    {
        auto y = headerH + row * rowH;
        if (more) y = headerH + (int) rowsFor (false).size() * rowH + rowH + row * rowH;
        return y;
    }

    // {-2 = "More" toggle, -1 = none, else row index}, more-section flag
    std::pair<int, bool> rowAt (int y) const
    {
        auto main = (int) rowsFor (false).size();
        auto i = (y - headerH) / rowH;
        if (y < headerH) return { -1, false };
        if (i < main) return { i, false };
        if (i == main) return { -2, false };
        if (! isMoreOpen()) return { -1, false };
        auto j = i - main - 1;
        return j < (int) rowsFor (true).size() ? std::pair<int, bool> { j, true } : std::pair<int, bool> { -1, false };
    }

    void showChoices (const Row& rw)
    {
        PopupMenu m;
        auto cur = (int) std::round (rw.get());
        for (int i = 0; i < rw.choices.size(); ++i)
            m.addItem (i + 1, rw.choices[i], true, i == cur);
        auto label = rw.label;
        auto set = rw.set;
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, set, label] (int r)
        {
            if (r <= 0) return;
            begin (label);
            set ((double) (r - 1));
            repaint();
        });
    }

    //==============================================================================
    template <typename T> std::vector<T*> all() const
    {
        std::vector<T*> out;
        for (auto& c : clips) if (auto x = dynamic_cast<T*> (c.get())) out.push_back (x);
        return out;
    }

    te::Clip& first() const { return *clips[0]; }

    static String signedText (double v, int decimals, const String& unit)
    {
        if (std::abs (v) < 0.0001) return "0" + unit;
        return (v > 0 ? "+" : "") + String (v, decimals) + unit;
    }

    // musical quantize values (2026-12-26, midi-7: a 1/8 is an eighth note in 6/8 too, whatever the engine's beat is)
    static const StringArray& qNames()  { return Tools::clipQuantNames(); }
    static double qPer (te::Clip& c)    { return Tools::beatsPerQuarter (c.edit.tempoSequence, c.getPosition().getStart()); }

    std::vector<Row> rowsFor (bool more) const
    {
        std::vector<Row> rows;
        if (clips.empty()) return rows;
        auto audio = all<te::WaveAudioClip>();
        auto midi = all<te::MidiClip>();
        auto* fa = audio.empty() ? nullptr : audio[0];
        auto* fm = midi.empty() ? nullptr : midi[0];
        auto& um = project.getEdit().getUndoManager();
        auto self = this;

        if (! more)
        {
            rows.push_back ({ "Mute", Kind::toggle, 0, 1, 1, [self] { return self->first().isMuted() ? 1.0 : 0.0; },
                              [self] (double v) { for (auto& c : self->clips) c->setMuted (v > 0.5); }, {} });
            rows.push_back ({ "Loop", Kind::toggle, 0, 1, 1, [self] { return self->first().isLooping() ? 1.0 : 0.0; },
                              [self] (double v)
                              {
                                  for (auto& c : self->clips)
                                  {
                                      if (v > 0.5 && ! c->isLooping())
                                      {
                                          // (2026-12-24) the loop is the part you see: from the clip's own start in its content, which becomes offset 0
                                          const auto pos = c->getPosition();
                                          auto* ac = dynamic_cast<te::AudioClipBase*> (c.get());
                                          if (ac != nullptr && ! ac->getAutoTempo())
                                              ac->setLoopRange ({ te::TimePosition::fromSeconds (jmax (0.0, pos.getOffset().inSeconds())), pos.getLength() });
                                          else
                                              c->setLoopRangeBeats ({ te::BeatPosition::fromBeats (jmax (0.0, c->getOffsetInBeats().inBeats())), te::BeatDuration::fromBeats (c->getLengthInBeats().inBeats()) });
                                          if (c->isLooping()) c->setOffset ({});
                                      }
                                      else if (v <= 0.5) c->disableLooping();
                                  }
                              }, {} });
            {
                Row q { "Quantize", Kind::choice, 0, 7, 1, {}, {}, {} };
                q.choices = qNames();
                q.get = [self, fm, fa]
                {
                    if (fm != nullptr) return (double) jmax (0, Tools::clipQuantIndex (*fm));
                    if (fa != nullptr) return (double) (int) fa->state.getProperty ("maxAudioQ", 0);
                    return 0.0;
                };
                q.set = [self] (double v)
                {
                    auto i = (int) v;
                    for (auto m : self->all<te::MidiClip>()) m->getQuantisation().setType (Tools::clipQuantType (i, qPer (*m)));
                    for (auto a : self->all<te::WaveAudioClip>())
                    {
                        a->state.setProperty ("maxAudioQ", i, &a->edit.getUndoManager());
                        if (i == 0) { a->getWarpTimeManager().removeAllMarkers(); a->setWarpTime (false); }
                        else Warp::warpToGrid (*a, Tools::clipQuantBeats (i, 1.0), (float) (double) a->state.getProperty ("maxAudioQStrength", 1.0));
                    }
                };
                q.text = [q, fm] { return fm != nullptr && Tools::clipQuantIndex (*fm) < 0 ? fm->getQuantisation().getType (false) : qNames()[(int) q.get()]; };
                rows.push_back (q);
            }
            {
                Row s { "Q-Strength", Kind::number, 0, 100, 5, {}, {}, {} };
                s.get = [fm, fa]
                {
                    if (fm != nullptr) return std::round (fm->getQuantisation().getProportion() * 100.0);
                    if (fa != nullptr) return std::round ((double) fa->state.getProperty ("maxAudioQStrength", 1.0) * 100.0);
                    return 100.0;
                };
                s.set = [self] (double v)
                {
                    for (auto m : self->all<te::MidiClip>()) m->getQuantisation().setProportion ((float) (v / 100.0));
                    for (auto a : self->all<te::WaveAudioClip>())
                    {
                        a->state.setProperty ("maxAudioQStrength", v / 100.0, &a->edit.getUndoManager());
                        if (int qi = a->state.getProperty ("maxAudioQ", 0); qi > 0) Warp::warpToGrid (*a, Tools::clipQuantBeats (qi, 1.0), (float) (v / 100.0));
                    }
                };
                s.text = [s] { return String ((int) s.get()) + " %"; };
                rows.push_back (s);
            }
            {
                Row t { "Transpose", Kind::number, -48, 48, 1, {}, {}, {} };
                t.get = [self, fa]
                {
                    if (fa != nullptr) return (double) std::round (fa->getPitchChange());
                    return (double) (int) self->first().state.getProperty ("maxTranspose", 0);
                };
                t.set = [self, &um] (double v)
                {
                    for (auto a : self->all<te::AudioClipBase>())
                    {
                        if (a->getTimeStretchMode() == te::TimeStretcher::disabled) a->setTimeStretchMode (StretchModes::preferredFor (*a));
                        auto fine = a->getPitchChange() - std::round (a->getPitchChange());
                        a->setPitchChange ((float) (v + fine));
                    }
                    for (auto m : self->all<te::MidiClip>())
                    {
                        int cur = m->state.getProperty ("maxTranspose", 0);
                        auto mv = (int) v - cur;
                        if (mv != 0)
                            for (auto n : m->getSequence().getNotes()) n->setNoteNumber (jlimit (0, 127, n->getNoteNumber() + mv), &um);
                        m->state.setProperty ("maxTranspose", (int) v, &um);
                    }
                };
                t.text = [t] { return signedText (t.get(), 0, ""); };
                rows.push_back (t);
            }
            {
                // (2026-12-26, ui-1) up to 49: at 50 the whole part was rounded up, and every move of a held drag added a semitone
                Row f { "Fine Tune", Kind::number, -49, 49, 1, {}, {}, {} };
                f.enabled = fa != nullptr;
                f.get = [fa] { return fa != nullptr ? std::round ((fa->getPitchChange() - std::round (fa->getPitchChange())) * 100.0) : 0.0; };
                f.set = [self] (double v)
                {
                    for (auto a : self->all<te::AudioClipBase>())
                    {
                        if (a->getTimeStretchMode() == te::TimeStretcher::disabled) a->setTimeStretchMode (StretchModes::preferredFor (*a));
                        a->setPitchChange ((float) (std::round (a->getPitchChange()) + v / 100.0));
                    }
                };
                f.text = [f] { return signedText (f.get(), 0, " ct"); };
                rows.push_back (f);
            }
            {
                Row fl { "Follow", Kind::choice, 0, 3, 1, {}, {}, {} };
                fl.enabled = fa != nullptr;
                fl.choices = { "Off", "Tempo", "Tempo + Key", "Tempo + Key + Chords" };
                fl.get = [fa]
                {
                    if (fa == nullptr) return 0.0;
                    if (fa->state.hasProperty ("maxFollowChords")) return 3.0;
                    if (fa->getAutoTempo() && fa->state.hasProperty ("maxSampleKey")) return 2.0;
                    return fa->getAutoTempo() ? 1.0 : 0.0;
                };
                fl.set = [self] (double v)
                {
                    // (2026-12-26, ui-9) a lower choice takes off what it does not have (only Off did); (ui-10) the file is read in the
                    // background, and only for a choice that needs to know it
                    Array<te::WaveAudioClip*> toRead;
                    for (auto a : self->all<te::WaveAudioClip>())
                    {
                        auto* undo = &a->edit.getUndoManager();
                        if (v > 1.5 || (v > 0.5 && ! a->getAutoTempo())) { toRead.add (a); continue; }
                        if (v < 0.5)
                        {
                            a->setAutoTempo (false);
                            a->state.removeProperty ("maxSampleBpm", undo);
                        }
                        Warp::dropKey (*a);
                    }
                    if (toRead.isEmpty()) return;
                    Warp::withInfo (self->project.getEdit(), toRead, "Clip: Follow", [v] (te::WaveAudioClip& a, const Warp::Info& info)
                    {
                        if (v < 1.5) Warp::dropKey (a);
                        else if (v < 2.5) a.state.removeProperty ("maxFollowChords", &a.edit.getUndoManager());
                        if (! a.getAutoTempo()) Warp::followTempo (a, info);
                        if (v > 1.5 && v < 2.5) Warp::followKey (a, info);
                        if (v > 2.5) Warp::followChords (a, info);
                    });
                };
                fl.text = [fl] { return fl.choices[(int) fl.get()]; };
                rows.push_back (fl);
            }
            {
                Row gn { "Gain", Kind::number, -100, 24, 0.5, {}, {}, {} };
                gn.get = [self, fa, fm]
                {
                    if (fa != nullptr) return (double) fa->getGainDB();
                    if (fm != nullptr) return (double) fm->getVolumeDb();
                    return 0.0;
                };
                gn.set = [self] (double v)
                {
                    for (auto a : self->all<te::AudioClipBase>()) a->setGainDB ((float) v);
                    for (auto m : self->all<te::MidiClip>()) m->setVolumeDb ((float) jmin (0.0, v));
                };
                gn.text = [gn] { return gn.get() <= -99.9 ? String ("-inf dB") : signedText (gn.get(), 1, " dB"); };
                rows.push_back (gn);
            }
            return rows;
        }

        // ---- More
        {
            Row d { "Delay", Kind::number, -500, 500, 1, {}, {}, {} };
            d.get = [self] { return (double) self->first().state.getProperty ("maxDelayMs", 0.0); };
            d.set = [self] (double v)
            {
                for (auto& c : self->clips)
                {
                    auto old = (double) c->state.getProperty ("maxDelayMs", 0.0);
                    auto start = c->getPosition().getStart().inSeconds() + (v - old) / 1000.0;
                    if (start < 0) continue;
                    c->setStart (te::TimePosition::fromSeconds (start), false, true);
                    c->state.setProperty ("maxDelayMs", v, &c->edit.getUndoManager());
                }
            };
            d.text = [d] { return signedText (d.get(), 0, " ms"); };
            rows.push_back (d);
        }
        auto curveNames = StringArray { "Linear", "Convex", "Concave", "S-Curve" };
        auto fadeRow = [&] (bool in)
        {
            Row f { in ? "Fade In" : "Fade Out", Kind::number, 0, 10000, 5, {}, {}, {} };
            f.enabled = fa != nullptr;
            f.get = [fa, in] { return fa == nullptr ? 0.0 : std::round ((in ? fa->getFadeIn() : fa->getFadeOut()).inSeconds() * 1000.0); };
            f.set = [self, in] (double v)
            {
                for (auto a : self->all<te::AudioClipBase>())
                {
                    auto len = a->getPosition().getLength().inSeconds();
                    auto other = (in ? a->getFadeOut() : a->getFadeIn()).inSeconds();
                    auto sec = jlimit (0.0, jmax (0.0, len - other), v / 1000.0);
                    if (in) a->setFadeIn (te::TimeDuration::fromSeconds (sec)); else a->setFadeOut (te::TimeDuration::fromSeconds (sec));
                }
            };
            f.text = [f] { return String ((int) f.get()) + " ms"; };
            rows.push_back (f);

            Row cv { "Curve", Kind::choice, 0, 3, 1, {}, {}, {} };
            cv.enabled = fa != nullptr;
            cv.choices = curveNames;
            cv.get = [fa, in] { return fa == nullptr ? 0.0 : (double) ((int) (in ? fa->getFadeInType() : fa->getFadeOutType()) - 1); };
            cv.set = [self, in] (double v)
            {
                auto t = (te::AudioFadeCurve::Type) ((int) v + 1);
                for (auto a : self->all<te::AudioClipBase>()) { if (in) a->setFadeInType (t); else a->setFadeOutType (t); }
            };
            cv.text = [cv] { return cv.choices[jlimit (0, 3, (int) cv.get())]; };
            rows.push_back (cv);
        };
        fadeRow (true);
        fadeRow (false);
        {
            Row rv { "Reverse", Kind::toggle, 0, 1, 1, {}, {}, {} };
            rv.enabled = fa != nullptr;
            rv.get = [fa] { return fa != nullptr && fa->getIsReversed() ? 1.0 : 0.0; };
            rv.set = [self] (double v) { for (auto a : self->all<te::AudioClipBase>()) a->setIsReversed (v > 0.5); };
            rows.push_back (rv);
        }
        {
            Row ch { "Channels", Kind::choice, 0, 3, 1, {}, {}, {} };
            ch.enabled = fa != nullptr;
            ch.choices = { "Stereo", "Mono", "Left", "Right" };
            ch.get = [fa]
            {
                if (fa == nullptr) return 0.0;
                auto c = fa->getActiveChannelConfiguration();
                if (c == te::ChannelConfiguration::mono()) return 1.0;
                if (c == te::ChannelConfiguration::left()) return 2.0;
                if (c == te::ChannelConfiguration::right()) return 3.0;
                return 0.0;
            };
            ch.set = [self] (double v)
            {
                te::ChannelConfiguration cfgs[] = { te::ChannelConfiguration::stereo(), te::ChannelConfiguration::mono(),
                                                    te::ChannelConfiguration::left(), te::ChannelConfiguration::right() };
                for (auto a : self->all<te::WaveAudioClip>()) a->setActiveChannelConfiguration (cfgs[jlimit (0, 3, (int) v)]);
            };
            ch.text = [ch] { return ch.choices[(int) ch.get()]; };
            rows.push_back (ch);
        }
        {
            Row ve { "Velocity", Kind::number, -64, 64, 1, {}, {}, {} };
            ve.enabled = fm != nullptr;
            ve.get = [fm] { return fm != nullptr ? (double) (int) fm->state.getProperty ("maxVelOffset", 0) : 0.0; };
            ve.set = [self, &um] (double v)
            {
                for (auto m : self->all<te::MidiClip>())
                {
                    int cur = m->state.getProperty ("maxVelOffset", 0);
                    auto d = (int) v - cur;
                    if (d != 0)
                        for (auto n : m->getSequence().getNotes()) n->setVelocity (jlimit (1, 127, n->getVelocity() + d), &um);
                    m->state.setProperty ("maxVelOffset", (int) v, &um);
                }
            };
            ve.text = [ve] { return signedText (ve.get(), 0, ""); };
            rows.push_back (ve);
        }
        // (2026-12-24: a "Source" row nobody saw read and analysed the file here, on the window's thread, 15 times a second)
        return rows;
    }

    // the selected track (shown when no clip is selected)
    std::vector<Row> trackRows() const
    {
        std::vector<Row> rows;
        if (project.getEditPtr() == nullptr) return rows;
        auto& edit = project.getEdit();
        te::AudioTrack* t = project.masterSelected ? nullptr : project.selectedAudioTrack();
        te::VolumeAndPanPlugin* vp = t != nullptr ? t->getVolumePlugin() : edit.getMasterVolumePlugin().get();
        if (! project.masterSelected && t == nullptr) return rows;

        if (t != nullptr)
        {
            rows.push_back ({ "Mute", Kind::toggle, 0, 1, 1, [t] { return t->isMuted (false) ? 1.0 : 0.0; }, [t, &p = project] (double v) { if (t->isMuted (false) != (v > 0.5)) p.toggleMute (*t); }, {} });
            rows.push_back ({ "Solo", Kind::toggle, 0, 1, 1, [t] { return t->isSolo (false) ? 1.0 : 0.0; }, [t, &p = project] (double v) { if (t->isSolo (false) != (v > 0.5)) p.toggleSolo (*t); }, {} });      // (mixer-26: every selected track)
        }
        if (vp != nullptr)
        {
            // (2026-12-26, mixer-2: up to +6, as the fader; mixer-31: the lower end, "-inf", is really off)
            Row vol { "Volume", Kind::number, -60, 6, 0.5, {}, {}, {} };
            vol.get = [vp] { return jmax (-60.0, (double) vp->getVolumeDb()); };
            vol.set = [vp] (double v) { vp->setVolumeDb (v <= -60.0 ? -100.0f : (float) v); };
            vol.text = [vol] { return vol.get() <= -59.9 ? String ("-inf dB") : signedText (vol.get(), 1, " dB"); };
            rows.push_back (vol);
            Row pn { "Pan", Kind::number, -100, 100, 2, {}, {}, {} };
            pn.get = [vp] { return std::round (vp->getPan() * 100.0); };
            pn.set = [vp] (double v) { vp->setPan ((float) (v / 100.0)); };
            pn.text = [pn] { auto v = pn.get(); return std::abs (v) < 0.5 ? String ("center") : String ((int) std::abs (v)) + (v < 0 ? " L" : " R"); };
            rows.push_back (pn);
            Row ph { "Phase", Kind::toggle, 0, 1, 1, {}, {}, {} };
            ph.get = [vp] { return vp->polarity.get() ? 1.0 : 0.0; };
            ph.set = [vp] (double v) { vp->polarity = v > 0.5; };
            rows.push_back (ph);
        }
        if (t != nullptr)
        {
            Row gr { "Group", Kind::choice, 0, 8, 1, {}, {}, {} };
            gr.choices = { "None", "A", "B", "C", "D", "E", "F", "G", "H" };
            gr.get = [t] { return (double) Groups::groupOf (*t); };
            gr.set = [t] (double v) { Groups::setGroup (*t, (int) v); };
            gr.text = [gr] { return gr.choices[(int) gr.get()]; };
            rows.push_back (gr);
            rows.push_back ({ "Automation", Kind::toggle, 0, 1, 1, [t] { return Automation::isShown (*t) ? 1.0 : 0.0; },
                              [t] (double v) { Automation::setShown (*t, v > 0.5); }, {} });
            int fx = 0, sends = 0;
            String inst = "-";
            for (auto p : t->pluginList.getPlugins())
            {
                if (p->isSynth()) inst = p->getName();
                else if (dynamic_cast<te::AuxSendPlugin*> (p)) ++sends;
                else if (TrackHelpers::isFxPlugin (*p)) ++fx;
            }
            auto info = [&] (const String& label, const String& value)
            {
                Row r { label, Kind::number, 0, 0, 1, [] { return 0.0; }, [] (double) {}, {} };
                r.enabled = false;
                r.text = [value] { return value; };
                rows.push_back (r);
            };
            info ("Instrument", inst);
            info ("Plug-ins", String (fx));
            info ("Sends", String (sends));
            info ("Clips", String (t->getClips().size()));
            auto out = t->getOutput().getOutputName();
            if (auto dest = t->getOutput().getDestinationTrack()) out = dest->getName();
            info ("Output", out.isEmpty() || out.containsIgnoreCase ("default") ? String ("Master") : out);
        }
        return rows;
    }

    void timerCallback() override
    {
        // (291) not on screen - the main window's old one is hidden, the Smart Inspector's model is never shown - :
        // nothing to follow (the model syncs when asked: clipRowsNow / hasClips). Hidden, it still laid the whole
        // main window out again on every selection change (onLayoutChanged) and repainted 6 times a second.
        if (! isShowing()) return;
        std::vector<te::Clip::Ptr> now;
        if (project.getEditPtr() != nullptr)
            for (auto c : project.getSelection().getItemsOfType<te::Clip>()) now.push_back (c);
        String key;
        for (auto& c : now) key << c->itemID.toString() << ",";
        if (now.empty() && project.getEditPtr() != nullptr)
            key << "T" << (project.masterSelected ? String ("master") : project.selectedTrack != nullptr ? project.selectedTrack->itemID.toString() : String());
        auto heightBefore = idealHeight();
        bool changed = key != lastKey;
        if (changed) { clips = now; lastKey = key; }
        if ((changed || idealHeight() != heightBefore) && onLayoutChanged) onLayoutChanged();
        if (dragRow < 0) repaint();
    }
};
