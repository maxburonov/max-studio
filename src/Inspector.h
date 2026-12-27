#pragma once
// included from Main.cpp (after Arrange.h: uses Warp, Tools, Chords)

//==============================================================================
// The rows of the inspector: the selected clip(s), or the selected track when no clip is selected. A change goes to all the
// selected clips. They are drawn by the Smart Inspector (SmartInspector.h); (2026-12-26, ui-34) their own panel is gone
//   Region: Mute · Loop · Quantize · Q-Strength · Transpose · Fine Tune · Follow · Gain
//   More  : Delay · Fade In + curve · Fade Out + curve · Reverse · Channels · Velocity · info
class RegionInspector
{
public:
    RegionInspector (Project& p) : project (p) {}

    void releaseEdit() { clips.clear(); fallback = nullptr; }
    te::Clip::Ptr fallback;      // (user 2026-12-28) shown when no clip is selected: the track's clip under the playhead

    static double defaultFor (const String& label, double mn, double mx)
    {
        if (label == "Q-Strength") return 100.0;
        return jlimit (mn, mx, 0.0);
    }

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

    std::vector<Row> clipRowsNow (bool more) { syncSelection(); return rowsFor (more); }
    std::vector<Row> trackRowsNow() const { return trackRows(); }
    bool hasClips() { syncSelection(); return ! clips.empty(); }
    void beginEdit (const String& what) { begin (what); }
    void syncSelection()
    {
        std::vector<te::Clip::Ptr> now;
        if (project.getEditPtr() != nullptr)
            for (auto c : project.getSelection().getItemsOfType<te::Clip>()) now.push_back (c);
        if (now.empty() && fallback != nullptr && fallback->getTrack() != nullptr) now.push_back (fallback);
        clips = now;
    }

private:
    Project& project;
    std::vector<te::Clip::Ptr> clips;

    void begin (const String& what) { project.getEdit().getUndoManager().beginNewTransaction (clips.empty() ? what : "Clip: " + what); }      // (2026-12-26, c4-18: a track's rows are not a clip's)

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
                        // (2026-12-26, c4-1) the clip moves as one, as far as its highest / lowest note can (as Clip Pitch): a chord at the end was squashed for good
                        int cur = m->state.getProperty ("maxTranspose", 0), lowest = 127, highest = 0;
                        auto mv = (int) v - cur;
                        for (auto n : m->getSequence().getNotes()) { lowest = jmin (lowest, n->getNoteNumber()); highest = jmax (highest, n->getNoteNumber()); }
                        if (lowest <= highest) mv = jlimit (-lowest, 127 - highest, mv);
                        if (mv != 0) PatternModel::detach (*m);          // (2026-12-26, app3-2)
                        if (mv != 0)
                            for (auto n : m->getSequence().getNotes()) n->setNoteNumber (n->getNoteNumber() + mv, &um);
                        m->state.setProperty ("maxTranspose", cur + mv, &um);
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
                    TempoEdit::moveTo (*c, te::TimePosition::fromSeconds (start));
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
                    // (c4-1) all by the same step, as far as the softest / loudest note can
                    int cur = m->state.getProperty ("maxVelOffset", 0), softest = 127, loudest = 0;
                    auto d = (int) v - cur;
                    for (auto n : m->getSequence().getNotes()) { softest = jmin (softest, n->getVelocity()); loudest = jmax (loudest, n->getVelocity()); }
                    if (softest <= loudest) d = jlimit (jmin (0, 1 - softest), jmax (0, 127 - loudest), d);
                    if (d != 0) PatternModel::detach (*m);               // (2026-12-26, app3-2)
                    if (d != 0)
                        for (auto n : m->getSequence().getNotes()) n->setVelocity (jlimit (1, 127, n->getVelocity() + d), &um);
                    m->state.setProperty ("maxVelOffset", cur + d, &um);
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
            vol.set = [vp] (double v) { vp->setVolumeDb (v <= -60.0 ? -100.0f : (float) v); TrackHelpers::forgetMuteLevel (*vp); };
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
            info ("Output", outputTargetName (*t));         // (2026-12-26, code-24)
        }
        return rows;
    }
};
