#pragma once
// included from Main.cpp (after Arrange.h, Tools.h, Warp.h)
//==============================================================================
// (308) Item > Audio Quantize... (design/308_audio_quantize.png, OK'd by the user 2026-11-12 14:12 with "the waveform
// as ours"): every selected audio clip's hits onto the grid, as the reference DAWs do it -
//  - Stretch (warp markers, nothing cut: vocals, bass) or Cut (slices, nothing stretched: drums)
//  - grid 1/4 .. 1/32, triplets, "6/8 feel" (1/8 triplets), strength, swing, range (only hits near / far from the
//    grid), how many hits are found, only inside the selected time range (fills stay as played)
//  - a preview of the first clip drawn as in the arrange (its own waveform, colour and peaks), each hit with the
//    place it goes; three presets (click: use, Option-click: keep). One undo step.
namespace AudioQuantize
{
    struct Settings
    {
        int method = 0;          // 0 stretch (markers), 1 cut (slices)
        int grid = 1;            // 0 1/4, 1 1/8, 2 1/16, 3 1/32
        bool triplet = false;
        double strength = 1.0, swing = 0.0;
        double rangeMs = 0.0;    // > 0 only hits closer than this; < 0 only hits farther than |this|; 0 all
        float sensitivity = 0.5f;
        bool onlyRange = true;
        bool feel68 = false;     // (309) 6/8 feel by the beat (stretch): every beat's 2nd eighth to 2/3, the rest follows

        double gridBeats() const { const double g[] = { 1.0, 0.5, 0.25, 0.125 }; return g[jlimit (0, 3, grid)]; }
        String toString() const
        {
            return StringArray { String (method), String (grid), triplet ? "1" : "0", String (strength), String (swing),
                                 String (rangeMs), String (sensitivity), onlyRange ? "1" : "0", feel68 ? "1" : "0" }.joinIntoString ("|");
        }
        static Settings fromString (const String& s)
        {
            Settings r;
            auto p = StringArray::fromTokens (s, "|", {});
            if (p.size() >= 8)
            {
                r.method = jlimit (0, 1, p[0].getIntValue()); r.grid = jlimit (0, 3, p[1].getIntValue()); r.triplet = p[2] == "1";
                r.strength = jlimit (0.0, 1.0, p[3].getDoubleValue()); r.swing = jlimit (0.0, 1.0, p[4].getDoubleValue());
                r.rangeMs = jlimit (-60.0, 60.0, p[5].getDoubleValue()); r.sensitivity = (float) jlimit (0.0, 1.0, p[6].getDoubleValue());
                r.onlyRange = p[7] == "1";
                r.feel68 = p.size() > 8 && p[8] == "1";
            }
            return r;
        }
        // the grid for a clip (the range in beats at the clip's tempo)
        maxdsp::QuantizeGrid gridFor (te::Edit& e, double atSec) const
        {
            maxdsp::QuantizeGrid q;
            // (2026-12-26, midi-7) a 1/8 is an eighth note in 6/8 too, where the engine's beat is an eighth
            const double per = Tools::beatsPerQuarter (e.tempoSequence, te::TimePosition::fromSeconds (atSec));
            q.gridBeats = gridBeats() * per; q.triplet = triplet; q.strength = strength; q.swing = swing;
            const double bpm = e.tempoSequence.getBpmAt (te::TimePosition::fromSeconds (atSec));
            q.rangeBeats = rangeMs / 1000.0 * bpm / 60.0 * per;
            return q;
        }
    };

    // the selection's clips quantized; returns the hits moved (an undo step is begun by the caller)
    inline int apply (te::Edit& e, const Array<te::WaveAudioClip*>& clips, const Settings& s, Tools::QuantizeRange range)
    {
        int n = 0;
        for (auto* c : clips)
        {
            if (c == nullptr) continue;
            auto q = s.gridFor (e, c->getPosition().getStart().inSeconds());
            if (s.feel68) { n += Warp::toSixEightFeel (*c, s.strength, range); continue; }      // (309) by the beat
            n += s.method == 1 ? Tools::quantizeAudio (*c, q, s.sensitivity, range, false)
                               : Warp::warpToGrid (*c, q, s.sensitivity, range);
        }
        return n;
    }

    struct NoThumb { void getApproximateMinMax (double, double, int, float& a, float& b) const { a = b = 0.0f; } };

    class Dialog : public Component, private Timer
    {
    public:
        Dialog (Project& p, Array<te::WaveAudioClip*> c, Tools::QuantizeRange selection) : project (p), sel (selection)
        {
            for (auto* x : c) clips.add (x);
            auto st = Settings::fromString (::Settings::get().getValue ("audioQuantize.last"));
            const auto acc = P().accent;                          // (2026-12-26, design-16 / 17: blue only for Apply, the one blue of the app)
            auto toggleLook = [] (TextButton& b) { b.setClickingTogglesState (true); };
            for (auto* t : { "Stretch (markers)", "Cut (slices)" })
            {
                auto* b = methodB.add (new TextButton (t)); toggleLook (*b); b->setRadioGroupId (3081);
                b->onClick = [this] { refresh(); findHits(); };      // (2026-12-26, c3-1: Cut goes by the hits as heard, Stretch by the file's)
                addAndMakeVisible (b);
            }
            for (auto* t : { "1/4", "1/8", "1/16", "1/32" })
            {
                auto* b = gridB.add (new TextButton (t)); toggleLook (*b); b->setRadioGroupId (3082);
                b->onClick = [this] { refresh(); };
                addAndMakeVisible (b);
            }
            toggleLook (tripletB); tripletB.onClick = [this] { refresh(); }; addAndMakeVisible (tripletB);
            toggleLook (feelB); addAndMakeVisible (feelB);
            feelB.onClick = [this]
            {
                // (309) 6/8 feel = by the beat, stretched (the grid / triplet / method do not apply then)
                if (feelB.getToggleState()) methodB[0]->setToggleState (true, dontSendNotification);
                refresh(); findHits();
            };
            methodHint.setText (String (CharPointer_UTF8 ("vocals, bass  /  drums")), dontSendNotification);
            methodHint.setColour (Label::textColourId, P().text3); addAndMakeVisible (methodHint);
            for (auto* l : { &methodL, &gridL, &strengthL, &swingL, &rangeL, &hitsL, &presetL })
                addAndMakeVisible (l);
            methodL.setText ("Method", dontSendNotification); gridL.setText ("Grid", dontSendNotification);
            strengthL.setText ("Strength", dontSendNotification); swingL.setText ("Swing", dontSendNotification);
            rangeL.setText ("Range", dontSendNotification); hitsL.setText ("Hits found", dontSendNotification);
            presetL.setText ("Presets", dontSendNotification); presetL.setColour (Label::textColourId, P().text3);
            setupSlider (strengthS, strengthV, 0.0, 100.0, 1.0);
            setupSlider (swingS, swingV, 0.0, 100.0, 1.0);
            setupSlider (rangeS, rangeV, -60.0, 60.0, 1.0);
            setupSlider (hitsS, hitsV, 0.0, 1.0, 0.01);
            hitsS.onValueChange = [this] { refresh(); startTimer (250); };           // the hits are found again after a pause
            rangeHint.setText (String (CharPointer_UTF8 ("left of centre = only hits far off the grid  \xc2\xb7  centre = all  \xc2\xb7  right = only hits close to it")), dontSendNotification);
            rangeHint.setColour (Label::textColourId, P().text3); rangeHint.setFont (FontOptions (UI::fs (11.0f)));
            addAndMakeVisible (rangeHint);
            onlyRangeT.setButtonText ("Only inside the selected time range (fills stay as played)");
            onlyRangeT.onClick = [this] { wantRange = onlyRangeT.getToggleState(); refresh(); };
            onlyRangeT.setEnabled (sel.to > sel.from);
            addAndMakeVisible (onlyRangeT);
            hintL.setText (String (CharPointer_UTF8 ("click: use  \xc2\xb7  Option-click: keep these")), dontSendNotification);
            hintL.setColour (Label::textColourId, P().text3); addAndMakeVisible (hintL);
            for (int i = 0; i < 3; ++i)
            {
                auto* b = presetB.add (new TextButton (String (i + 1)));
                b->onClick = [this, i]
                {
                    const String key = "audioQuantize.preset." + String (i + 1);
                    if (ModifierKeys::getCurrentModifiers().isAltDown()) { ::Settings::get().setValue (key, toKeep().toString()); hintL.setText ("Preset " + String (i + 1) + " kept", dontSendNotification); }
                    else if (auto v = ::Settings::get().getValue (key); v.isNotEmpty()) { show (Settings::fromString (v)); findHits(); }
                    else hintL.setText ("Preset " + String (i + 1) + " is empty: Option-click to keep these settings in it", dontSendNotification);
                };
                addAndMakeVisible (b);
            }
            undoL.setText ("Undo takes the whole quantize back in one step", dontSendNotification);
            undoL.setColour (Label::textColourId, P().text3); addAndMakeVisible (undoL);
            cancelB.onClick = [this] { close(); };
            applyB.setColour (TextButton::buttonColourId, acc); applyB.setColour (TextButton::textColourOffId, Colours::white);
            applyB.onClick = [this]
            {
                auto s = current();
                ::Settings::get().setValue ("audioQuantize.last", toKeep().toString());
                project.getEdit().getUndoManager().beginNewTransaction ("Audio quantize");
                Array<te::WaveAudioClip*> live;
                for (auto& c : clips) if (c != nullptr) live.add (c.get());
                const int n = apply (project.getEdit(), live, s, s.onlyRange ? sel : Tools::QuantizeRange {});
                if (onDone) onDone (n);
                close();
            };
            addAndMakeVisible (cancelB); addAndMakeVisible (applyB);
            show (st);
            findHits();
            setSize (760, 600);
        }
        ~Dialog() override { ++*generation; }

        std::function<void (int)> onDone;

        // (2026-12-26, midi-38) "only inside the time range" as he wants it, also when no range is selected now (it was stored as off)
        bool wantRange = true;
        Settings toKeep() const { auto s = current(); s.onlyRange = wantRange; return s; }

        Settings current() const
        {
            Settings s;
            s.method = methodB[1]->getToggleState() ? 1 : 0;
            for (int i = 0; i < gridB.size(); ++i) if (gridB[i]->getToggleState()) s.grid = i;
            s.triplet = tripletB.getToggleState();
            s.strength = strengthS.getValue() / 100.0; s.swing = swingS.getValue() / 100.0;
            s.rangeMs = rangeS.getValue(); s.sensitivity = (float) hitsS.getValue();
            s.onlyRange = onlyRangeT.getToggleState() && sel.to > sel.from;
            s.feel68 = feelB.getToggleState();
            return s;
        }

        void paint (Graphics& g) override
        {
            auto& c = P();
            Glass::fillBackground (g, *this, c.bg2);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (16.0f), Font::bold));
            g.drawText ("Audio Quantize", 20, 12, 300, 24, Justification::centredLeft);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (String (clips.size()) + " selected clip" + (clips.size() == 1 ? "" : "s") + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + (listening ? String (CharPointer_UTF8 ("listening\xe2\x80\xa6")) : String (totalHits) + " hits found"),
                        20, 36, 400, 18, Justification::centredLeft);
            paintPreview (g, previewArea().toFloat());
        }

        void resized() override
        {
            const int lx = 20, cx = 150, rowH = 30;
            int y = 66;
            methodL.setBounds (lx, y, 120, rowH);
            methodB[0]->setBounds (cx, y, 170, rowH); methodB[1]->setBounds (cx + 178, y, 170, rowH);
            methodHint.setBounds (cx + 356, y, 220, rowH);
            y += 40;
            gridL.setBounds (lx, y, 120, rowH);
            for (int i = 0; i < gridB.size(); ++i) gridB[i]->setBounds (cx + i * 62, y, 56, rowH);
            tripletB.setBounds (cx + 4 * 62 + 10, y, 84, rowH); feelB.setBounds (cx + 4 * 62 + 102, y, 100, rowH);
            y = previewArea().getBottom() + 14;
            auto row = [&] (Label& l, Slider& s, Label& v) { l.setBounds (lx, y, 120, rowH); s.setBounds (cx, y, 440, rowH); v.setBounds (cx + 452, y, 110, rowH); y += 38; };
            row (strengthL, strengthS, strengthV);
            row (swingL, swingS, swingV);
            row (rangeL, rangeS, rangeV);
            rangeHint.setBounds (cx, y - 12, 560, 16); y += 8;
            row (hitsL, hitsS, hitsV);
            onlyRangeT.setBounds (lx - 4, y, 560, 24); y += 34;
            presetL.setBounds (lx, y, 70, 26);
            for (int i = 0; i < presetB.size(); ++i) presetB[i]->setBounds (cx + i * 44, y, 38, 26);
            hintL.setBounds (cx + 140, y, 300, 26);
            undoL.setBounds (lx, getHeight() - 44, 330, 26);
            cancelB.setBounds (getWidth() - 220, getHeight() - 46, 96, 30);
            applyB.setBounds (getWidth() - 116, getHeight() - 46, 96, 30);
        }

        // (for the self-test) the hits the preview shows for the first clip, and where they go (seconds, edit time)
        std::vector<std::pair<double, double>> previewMoves() const
        {
            std::vector<std::pair<double, double>> out;
            if (clips.isEmpty() || clips[0] == nullptr) return out;
            auto& e = project.getEdit(); auto& ts = e.tempoSequence;
            auto s = current();
            auto q = s.gridFor (e, clips[0]->getPosition().getStart().inSeconds());
            const double cs = clips[0]->getPosition().getStart().inSeconds();
            const double per = Tools::beatsPerQuarter (ts, clips[0]->getPosition().getStart());
            for (auto h : firstHits)
            {
                const double t = cs + h;
                if (s.onlyRange && ! sel.contains (t)) continue;
                const double b = ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats();
                const double qpb = 4.0 / jmax (1, (int) ts.getTimeSigAt (te::TimePosition::fromSeconds (t)).denominator.get());   // quarters per engine beat
                const double tb = s.feel68 ? maxdsp::QuantizeGrid::feelTarget (b * qpb, s.strength) / qpb : Tools::inBar (q, ts, b, per).target (b);      // (2026-12-26, c3-4)
                out.push_back ({ t, ts.toTime (te::BeatPosition::fromBeats (tb)).inSeconds() });
            }
            return out;
        }

    private:
        Project& project;
        Tools::QuantizeRange sel;
        Array<te::WaveAudioClip::Ptr> clips;
        OwnedArray<TextButton> methodB, gridB, presetB;
        TextButton tripletB { "Triplet" }, feelB { "6/8 feel" }, cancelB { "Cancel" }, applyB { "Apply" };
        Label methodL, gridL, strengthL, swingL, rangeL, hitsL, presetL, methodHint, rangeHint, hintL, undoL;
        Label strengthV, swingV, rangeV, hitsV;
        Slider strengthS, swingS, rangeS, hitsS;
        ToggleButton onlyRangeT;
        std::vector<double> firstHits;      // the first clip's hits (seconds from its start)
        int totalHits = 0;
        // the first clip's waveform, as the arrange draws it
        File waveFile;
        std::unique_ptr<AudioFormatReader> waveReader;
        std::shared_ptr<const Peaks::Data> wavePeaks;

        Rectangle<int> previewArea() const { return { 20, 152, getWidth() - 40, 130 }; }

        void setupSlider (Slider& s, Label& v, double lo, double hi, double step)
        {
            s.setSliderStyle (Slider::LinearHorizontal); s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            s.setRange (lo, hi, step);
            s.onValueChange = [this] { refresh(); };
            addAndMakeVisible (s);
            v.setJustificationType (Justification::centred);
            v.setColour (Label::backgroundColourId, P().bg3);
            addAndMakeVisible (v);
        }

        void show (const Settings& s)
        {
            for (int i = 0; i < methodB.size(); ++i) methodB[i]->setToggleState (i == s.method, dontSendNotification);
            for (int i = 0; i < gridB.size(); ++i) gridB[i]->setToggleState (i == s.grid, dontSendNotification);
            tripletB.setToggleState (s.triplet, dontSendNotification);
            feelB.setToggleState (s.feel68, dontSendNotification);
            strengthS.setValue (s.strength * 100.0, dontSendNotification); swingS.setValue (s.swing * 100.0, dontSendNotification);
            rangeS.setValue (s.rangeMs, dontSendNotification); hitsS.setValue (s.sensitivity, dontSendNotification);
            wantRange = s.onlyRange;
            onlyRangeT.setToggleState (s.onlyRange && sel.to > sel.from, dontSendNotification);
            refresh();
        }

        void refresh()
        {
            auto s = current();
            if (s.feel68 && methodB[1]->getToggleState()) { feelB.setToggleState (false, dontSendNotification); s.feel68 = false; }   // cut = no 6/8 feel
            for (auto* b : gridB) b->setEnabled (! s.feel68);
            tripletB.setEnabled (! s.feel68); swingS.setEnabled (! s.feel68); rangeS.setEnabled (! s.feel68); hitsS.setEnabled (! s.feel68);
            strengthV.setText (String (roundToInt (s.strength * 100.0)) + " %", dontSendNotification);
            swingV.setText (String (roundToInt (s.swing * 100.0)) + " %", dontSendNotification);
            rangeV.setText (s.rangeMs == 0.0 ? String ("all hits") : s.rangeMs > 0 ? "near < " + String (roundToInt (s.rangeMs)) + " ms"
                                                                                   : "far > " + String (roundToInt (-s.rangeMs)) + " ms", dontSendNotification);
            hitsV.setText (s.sensitivity < 0.35f ? "fewer" : s.sensitivity > 0.65f ? "more" : "normal", dontSendNotification);
            repaint();
        }

        void timerCallback() override { stopTimer(); findHits(); }

    public:
        // (for the self-test: found now, on this thread)
        void findHitsNow() { take (search (parts(), (float) hitsS.getValue(), {})); }

    private:
        struct Hits { std::vector<double> first; int total = 0; };
        bool listening = false;
        std::shared_ptr<std::atomic<int>> generation = std::make_shared<std::atomic<int>> (0);       // (shared with the worker: the window may be closed before it ends)

        std::vector<Tools::ClipPart> parts() const
        {
            std::vector<Tools::ClipPart> v;
            const bool cut = methodB[1]->getToggleState();
            for (auto& c : clips) if (c != nullptr) { v.push_back (cut ? Tools::heardPart (*c) : Tools::partOf (*c)); if (! cut) v.back().warp.clear(); }      // (c3-1: as Warp::warpToGrid)
            return v;
        }
        static Hits search (const std::vector<Tools::ClipPart>& ps, float sens, const std::function<bool()>& stop)
        {
            Hits r;
            for (size_t i = 0; i < ps.size(); ++i)
            {
                if (stop && stop()) break;
                auto h = Tools::clipTransients (ps[i], sens);
                r.total += (int) h.size();
                if (i == 0) r.first = std::move (h);
            }
            return r;
        }
        void take (Hits h)
        {
            firstHits = std::move (h.first); totalHits = h.total; listening = false;
            applyB.setEnabled (true); repaint();
        }
        // (2026-12-26, midi-29) on a thread of its own: 20 vocals were read again on the window's thread at every pause of the slider.
        // Apply waits for it (what was found is kept, so Apply itself does not read the files again)
        void findHits()
        {
            listening = true; applyB.setEnabled (false); repaint();
            const int gen = ++*generation;
            Thread::launch ([ps = parts(), sens = (float) hitsS.getValue(), gen, now = generation, sp = Component::SafePointer<Dialog> (this)]
            {
                auto r = std::make_shared<Hits> (search (ps, sens, [&] { return now->load() != gen; }));
                MessageManager::callAsync ([r, gen, now, sp] { if (sp != nullptr && now->load() == gen) sp->take (*r); });
            });
        }

        void paintPreview (Graphics& g, Rectangle<float> r)
        {
            auto& c = P();
            g.setColour (Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r, 8.0f);
            if (clips.isEmpty() || clips[0] == nullptr) return;
            auto* clip = clips[0].get();
            auto& e = project.getEdit(); auto& ts = e.tempoSequence;
            const auto s = current();
            const auto pos = clip->getPosition();
            const double cs = pos.getStart().inSeconds();
            // two bars from the first hit in range (or the clip start)
            double from = cs;
            for (auto h : firstHits) if (! s.onlyRange || sel.contains (cs + h)) { from = cs + h; break; }
            const auto bar1 = Tools::barAt (ts, te::TimePosition::fromSeconds (from));       // (2026-12-26, midi-6: the bars of the time signature)
            const auto bar2 = Tools::barAtBeat (ts, bar1.end);
            const double t0 = jmax (cs, ts.toTime (te::BeatPosition::fromBeats (bar1.start)).inSeconds());
            const double t1 = jmin (pos.getEnd().inSeconds(), ts.toTime (te::BeatPosition::fromBeats (bar2.end)).inSeconds());
            if (t1 <= t0) return;
            auto inner = r.reduced (8.0f, 8.0f);
            auto xOf = [&] (double t) { return inner.getX() + (float) ((t - t0) / (t1 - t0)) * inner.getWidth(); };

            // the clip as in the arrange: body, then its waveform in the same ink
            auto col = TrackHelpers::clipColour (*clip);
            if (col.isTransparent()) if (auto* t = clip->getTrack()) col = TrackHelpers::colourOf (*t);
            g.setColour (ClipLook::body (col, clip->isMuted(), false)); g.fillRoundedRectangle (inner, 5.0f);
            auto file = clip->getOriginalFile();
            if (file != waveFile)
            {
                waveFile = file;
                auto& fm = project.engine.getAudioFileFormatManager().readFormatManager;
                waveReader.reset (fm.createReaderFor (file));
                wavePeaks = Peaks::Cache::get().find (file, fm);
            }
            {
                Graphics::ScopedSaveState sss (g);
                g.reduceClipRegion (inner.toNearestInt());
                g.setColour (ClipLook::ink (col, clip->isMuted()));
                NoThumb nt;
                const float zoom = jlimit (0.0f, 32.0f, Decibels::decibelsToGain (clip->getGainDB(), -100.0f));
                // (2026-12-26, c3-1) Cut: as it is heard, piece by piece between the stretch markers
                auto part = Tools::partOf (*clip);
                if (s.method != 1) part.warp.clear();
                std::vector<double> edges { t0 };
                for (auto& m : part.warp) if (const double t = cs + m.second / part.speed - part.offset; t > edges.back() + 0.001 && t < t1 - 0.001) edges.push_back (t);
                edges.push_back (t1);
                for (size_t i = 0; i + 1 < edges.size(); ++i)
                {
                    te::TimeRange src (te::TimePosition::fromSeconds (part.fileAt (edges[i] - cs)), te::TimePosition::fromSeconds (jmax (part.fileAt (edges[i] - cs), part.fileAt (edges[i + 1] - cs))));
                    drawWaveSmooth (g, nt, waveReader.get(), inner.reduced (0.0f, 4.0f).withX (xOf (edges[i])).withRight (xOf (edges[i + 1])), src, 0, zoom, wavePeaks.get());
                }
            }

            // the grid lines (the swing and triplets as set)
            auto q = s.gridFor (e, cs);
            const double per = Tools::beatsPerQuarter (ts, te::TimePosition::fromSeconds (cs));
            const double bA = ts.toBeats (te::TimePosition::fromSeconds (t0)).inBeats(), bB = ts.toBeats (te::TimePosition::fromSeconds (t1)).inBeats();
            const double qpb = 4.0 / jmax (1, (int) ts.getTimeSigAt (te::TimePosition::fromSeconds (cs)).denominator.get());   // quarters per engine beat (6/8: a beat is an eighth)
            if (s.feel68)                       // 6/8 feel: the quarters and their two-thirds points
                for (double b = std::floor (bA * qpb) / qpb; b <= bB + 1.0 / qpb; b += 1.0 / qpb)
                    for (double line : { b, maxdsp::QuantizeGrid::feelTarget (b * qpb + 0.5, s.strength) / qpb })
                    {
                        if (line < bA || line > bB) continue;
                        const float x = xOf (ts.toTime (te::BeatPosition::fromBeats (line)).inSeconds());
                        g.setColour (Colours::white.withAlpha (line == b ? 0.38f : 0.22f));
                        g.fillRect (x, inner.getY(), 1.0f, inner.getHeight());
                    }
            else
            for (auto& bar : Tools::barsBetween (ts, bA, bB))           // (2026-12-26, c3-4: from each bar line, as the hits go)
            for (double b = bar.start, step = Tools::inBar (q, ts, bar.start, per).step(); b < bar.end - 1.0e-6; b += 2 * step)
                for (double line : { b, Tools::inBar (q, ts, bar.start, per).lineFor (b + step) })
                {
                    if (line < bA || line > bB) continue;
                    const float x = xOf (ts.toTime (te::BeatPosition::fromBeats (line)).inSeconds());
                    const bool beat = std::abs (line - std::round (line)) < 1e-6;
                    g.setColour (Colours::white.withAlpha (beat ? 0.38f : 0.16f));
                    g.fillRect (x, inner.getY(), 1.0f, inner.getHeight());
                }

            // each hit (red) and where it goes (green arrow); hits left alone are grey
            const auto red = UI::vivid (Colour (0xffff4a4a)), grn = UI::vivid (Colour (0xff00c878));
            for (auto h : firstHits)
            {
                const double t = cs + h;
                if (t < t0 || t > t1) continue;
                const bool inRange = ! s.onlyRange || sel.contains (t);
                const double b = ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats();
                const auto qb = Tools::inBar (q, ts, b, per);
                const bool moves = inRange && (s.feel68 || ! qb.leftAlone (b));
                const float x = xOf (t);
                g.setColour (moves ? red : c.text3);
                g.fillRect (x - 1.0f, inner.getY() + 4.0f, 2.0f, 30.0f);
                if (! moves) continue;
                const float tx = xOf (ts.toTime (te::BeatPosition::fromBeats (s.feel68 ? maxdsp::QuantizeGrid::feelTarget (b * qpb, s.strength) / qpb : qb.target (b))).inSeconds());
                if (std::abs (tx - x) < 2.0f) continue;
                const float y = inner.getY() + 19.0f;
                g.setColour (grn);
                g.drawLine (x, y, tx, y, 2.0f);
                Path a; const float d = tx > x ? 1.0f : -1.0f;
                a.addTriangle (tx, y, tx - 7.0f * d, y - 5.0f, tx - 7.0f * d, y + 5.0f);
                g.fillPath (a);
            }
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (String (CharPointer_UTF8 ("red = the hit now  \xc2\xb7  green = where it goes  \xc2\xb7  lines = the grid")),
                        inner.toNearestInt().reduced (6, 2), Justification::bottomLeft);
        }

        void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }
    };
}
