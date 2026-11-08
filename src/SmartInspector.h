#pragma once
// The Smart Inspector (user, 2026-11-08 21:27 - option A of design/inspector_options.png): the left column shows what
// the selection needs instead of a list of switches that are on the track header and in the mixer anyway.
//   a track:   its chain (every plug-in: on / off, its main knob, click = open it, right-click = bypass / remove,
//              "+ Add FX"), the clip under the playhead, and the actions for it
//   a clip:    its loudness (integrated LUFS, ITU-R BS.1770: K-weighting, 400 ms blocks, -70 LUFS and -10 LU
//              gates) and peak, its tempo and key (read on request - it takes a moment), gain, fades, length; a MIDI
//              clip: its notes, range and velocity
//   a bus:     its plug-ins (an AUTO FX folder: also "Open Auto FX")
//   nothing:   the project in short
// Included from Main.cpp (uses Warp).

class SmartInspector : public Component, private Timer
{
    static String u8 (const char* t) { return String (CharPointer_UTF8 (t)); }
public:
    explicit SmartInspector (Project& p) : project (p) { startTimerHz (5); setRepaintsOnMouseActivity (true); }

    // an action button: "autofx", "stems", "chords", "tempo", "bounce", "comp", "piano", "props", "addfx", "openautofx";
    // the clip it is about (or nullptr: the track)
    std::function<void (const String& action, te::Clip* clip, Component* origin)> onAction;
    std::function<void()> onHeightChanged;           // what it shows grew or shrank: the column is laid out again

    //==========================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        layout();
        g.saveState();
        g.setOrigin (0, -scroll);
        for (auto& it : items) paintItem (g, it);
        g.restoreState();
    }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.getPosition().translated (0, scroll);
        for (auto& it : items)
        {
            if (! it.r.contains (pos)) continue;
            switch (it.type)
            {
                case Item::pluginRow:
                {
                    te::Plugin::Ptr pl = it.plugin;
                    if (pl == nullptr) return;
                    if (it.knob.contains (pos) && it.param != nullptr)
                    {
                        dragParam = it.param; dragStart = it.param->getCurrentNormalisedValue();
                        project.getEdit().getUndoManager().beginNewTransaction (pl->getName() + ": " + it.param->getParameterName());
                        it.param->parameterChangeGestureBegin();
                        return;
                    }
                    if (it.toggle.contains (pos) || e.mods.isPopupMenu())
                    {
                        if (e.mods.isPopupMenu())
                        {
                            PopupMenu m;
                            m.addItem ("Open", [pl] { pl->showWindowExplicitly(); });
                            m.addItem (pl->isEnabled() ? "Bypass" : "Turn on", [this, pl] { toggle (*pl); });
                            m.addItem ("Remove", [this, pl] { project.getEdit().getUndoManager().beginNewTransaction ("Remove " + pl->getName()); pl->deleteFromParent(); repaint(); });
                            m.showMenuAsync (PopupMenu::Options().withMousePosition());
                        }
                        else toggle (*pl);
                        return;
                    }
                    pl->showWindowExplicitly();
                    return;
                }
                case Item::button:
                case Item::link:
                    if (onAction) onAction (it.action, shownClip.get(), this);
                    return;
                default: return;
            }
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragParam == nullptr) return;
        dragParam->setNormalisedParameter (jlimit (0.0f, 1.0f, dragStart - (float) e.getDistanceFromDragStartY() / 150.0f), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent&) override { if (dragParam != nullptr) dragParam->parameterChangeGestureEnd(); dragParam = nullptr; }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const auto pos = e.getPosition().translated (0, scroll);
        for (auto& it : items)
            if (it.type == Item::pluginRow && it.knob.contains (pos) && it.param != nullptr)
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Reset " + it.param->getParameterName());
                it.param->setParameter (it.param->getDefaultValue().value_or (it.param->getCurrentValue()), sendNotification);
                repaint();
            }
    }
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
    {
        scroll = jlimit (0, jmax (0, contentH - getHeight()), scroll - roundToInt (w.deltaY * 120.0f));
        repaint();
    }

    // how tall its content is now (the channel strip goes under it)
    int idealHeight() { layout(); return contentH; }

    // (tests) what it shows now
    String describe()
    {
        layout();
        String s;
        for (auto& it : items) if (it.text.isNotEmpty()) s << it.text << (it.value.isNotEmpty() ? " = " + it.value : String()) << "\n";
        return s;
    }
    // (tests) the loudness of a clip as measured here (blocks until it is), LUFS and peak dBFS
    static std::pair<double, double> measureNow (te::WaveAudioClip& c)
    {
        auto m = measure (request (c));
        return { m.lufs, m.peak };
    }

private:
    Project& project;

    struct Item
    {
        enum Type { header, section, row, meter, pluginRow, addfx, button, link, note } type;
        Rectangle<int> r;
        String text, value;
        Colour colour;
        te::Plugin* plugin = nullptr;
        te::AutomatableParameter* param = nullptr;
        Rectangle<int> knob, toggle;
        String action;
        float amount = 0;      // meter
    };
    std::vector<Item> items;
    int contentH = 0, scroll = 0;
    te::AutomatableParameter* dragParam = nullptr;
    float dragStart = 0;
    te::Clip::Ptr shownClip;

    // the loudness of a clip, measured in the background (cached by its file, range and gain)
    struct Req { File file; double offset = 0, length = 0, speed = 1; float gain = 1; String key; };
    struct Loud { double lufs = -200, peak = -200; bool done = false; };
    static std::map<String, Loud>& loudCache() { static std::map<String, Loud> m; return m; }
    static std::map<String, Warp::Info>& keyCache() { static std::map<String, Warp::Info> m; return m; }
    std::set<String> pending;

    static Req request (te::WaveAudioClip& c)
    {
        Req q;
        q.file = c.getOriginalFile();
        q.speed = c.getSpeedRatio();
        q.offset = c.getPosition().getOffset().inSeconds() * q.speed;
        q.length = c.getPosition().getLength().inSeconds() * q.speed;
        q.gain = Decibels::decibelsToGain (c.getGainDB());
        q.key = q.file.getFullPathName() + "|" + String (q.offset, 3) + "|" + String (q.length, 3) + "|" + String (c.getGainDB(), 2)
                + "|" + String (q.file.getLastModificationTime().toMilliseconds());
        return q;
    }
    // ITU-R BS.1770-4 integrated loudness (mono / stereo, channel weights 1)
    static Loud measure (const Req& q)
    {
        Loud out; out.done = true;
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (q.file));
        if (r == nullptr || r->sampleRate <= 0) return out;
        const double fs = r->sampleRate;
        const int64 a = (int64) (q.offset * fs), n = jmin ((int64) (q.length * fs), r->lengthInSamples - a);
        if (n <= 0) return out;
        const int ch = jmin (2, (int) r->numChannels);
        // K-weighting: a high shelf (+4 dB, 1681.97 Hz) and a high-pass (38.14 Hz), for this rate
        struct BQ { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0; double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
        auto shelf = [&]
        {
            const double G = 3.999843853973347, Q = 0.7071752369554196, f0 = 1681.974450955533, K = std::tan (MathConstants<double>::pi * f0 / fs);
            const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416), a0 = 1.0 + K / Q + K * K;
            return BQ { (Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        };
        auto highpass = [&]
        {
            const double Q = 0.5003270373238773, f0 = 38.13547087602444, K = std::tan (MathConstants<double>::pi * f0 / fs), a0 = 1.0 + K / Q + K * K;
            return BQ { 1.0, -2.0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0 };
        };
        BQ s[2] = { shelf(), shelf() }, h[2] = { highpass(), highpass() };
        const int64 step = (int64) std::lround (0.1 * fs);                 // 100 ms: blocks of 4 steps (400 ms, 75 % overlap)
        std::vector<double> stepPow;
        AudioBuffer<float> buf (ch, (int) jmax ((int64) 1, step));
        double peak = 0;
        for (int64 pos = 0; pos + step <= n; pos += step)
        {
            r->read (&buf, 0, (int) step, a + pos, true, ch > 1);
            double p = 0;
            for (int c = 0; c < ch; ++c)
                for (int i = 0; i < (int) step; ++i)
                {
                    const double x = (double) buf.getSample (c, i) * q.gain;
                    peak = std::max (peak, std::abs (x));
                    const double y = h[c].run (s[c].run (x));
                    p += y * y;
                }
            stepPow.push_back (p / (double) step);
        }
        std::vector<double> blocks;
        for (size_t i = 0; i + 4 <= stepPow.size(); ++i) blocks.push_back ((stepPow[i] + stepPow[i + 1] + stepPow[i + 2] + stepPow[i + 3]) / 4.0);
        auto lk = [] (double z) { return -0.691 + 10.0 * std::log10 (z + 1e-30); };
        double sum = 0; int cnt = 0;
        for (auto z : blocks) if (lk (z) > -70.0) { sum += z; ++cnt; }
        if (cnt > 0)
        {
            const double rel = lk (sum / cnt) - 10.0;
            double s2 = 0; int c2 = 0;
            for (auto z : blocks) if (lk (z) > -70.0 && lk (z) > rel) { s2 += z; ++c2; }
            if (c2 > 0) out.lufs = lk (s2 / c2);
        }
        out.peak = 20.0 * std::log10 (peak + 1e-12);
        return out;
    }
    void startMeasure (te::WaveAudioClip& c)
    {
        auto q = request (c);
        if (loudCache().count (q.key) || pending.count (q.key)) return;
        pending.insert (q.key);
        Component::SafePointer<SmartInspector> safe (this);
        Thread::launch ([q, safe]
        {
            auto m = measure (q);
            MessageManager::callAsync ([q, m, safe] { loudCache()[q.key] = m; if (safe != nullptr) { safe->pending.erase (q.key); safe->repaint(); } });
        });
    }

    void toggle (te::Plugin& pl)
    {
        project.getEdit().getUndoManager().beginNewTransaction ((pl.isEnabled() ? "Bypass " : "Turn on ") + pl.getName());
        pl.setEnabled (! pl.isEnabled());
        repaint();
    }

    static te::AutomatableParameter* mainParam (te::Plugin& p)
    {
        for (auto* id : { "maxCut", "wet", "amount", "mix", "threshold", "outputGain" })
            if (auto ap = p.getAutomatableParameterByID (id)) return ap.get();
        return nullptr;
    }
    static bool isVocal (te::Track& t)
    {
        const auto n = t.getName().toLowerCase();
        if (n.contains ("vox") || n.contains ("vocal") || n.contains ("vokal") || n.contains ("voc ") || n.startsWith ("vc") || n.contains (" vc")) return true;
        for (auto p : t.pluginList) if (p->getPluginType() == "MaxBreath") return true;
        return false;
    }
    te::Clip* clipFor (te::Track& t)
    {
        auto* ct = dynamic_cast<te::ClipTrack*> (&t);
        if (ct == nullptr || ct->getClips().isEmpty()) return nullptr;
        const auto now = project.getEdit().getTransport().getPosition();
        for (auto c : ct->getClips()) if (c->getPosition().time.containsInclusive (now)) return c;
        return ct->getClips().getFirst();
    }

    //==========================================================================
    void layout()
    {
        items.clear();
        const int W = getWidth(), pad = 10;
        int y = 8;
        auto add = [&] (Item it, int h) { it.r = { pad, y, W - 2 * pad, h }; items.push_back (it); y += h; };
        auto section = [&] (const String& t) { y += 8; Item it; it.type = Item::section; it.text = t; add (it, 18); };
        auto row = [&] (const String& t, const String& v) { Item it; it.type = Item::row; it.text = t; it.value = v; add (it, 20); };
        auto& e = project.getEdit();
        auto& sel = project.getSelection();
        te::Clip* clip = nullptr;
        for (auto c : sel.getItemsOfType<te::Clip>()) { clip = c; break; }
        te::Track* tr = clip != nullptr ? clip->getTrack() : project.selectedTrack.get();
        if (project.masterSelected && clip == nullptr) tr = nullptr;
        if (clip == nullptr && tr != nullptr) clip = clipFor (*tr);
        shownClip = clip;

        // the header: the colour, the name, what it is
        {
            Item h; h.type = Item::header;
            if (tr != nullptr)
            {
                h.text = tr->getName(); h.colour = TrackHelpers::colourOf (*tr);
                h.value = tr->state.hasProperty ("maxAutoFx") ? "Auto FX bus" : tr->isFolderTrack() ? "Bus" : isVocal (*tr) ? "Vocal"
                        : TrackHelpers::isInstrumentTrack (*tr) ? "Instrument" : "Audio";
            }
            else if (project.masterSelected) { h.text = "Master"; h.colour = Colour (0xff5b6b7f); h.value = "Output"; }
            else { h.text = project.getFile().existsAsFile() ? project.getFile().getFileNameWithoutExtension() : String ("Project"); h.colour = P().accent; h.value = "Project"; }
            add (h, 26);
        }

        // the chain
        te::PluginList* list = tr != nullptr ? &tr->pluginList : project.masterSelected ? &e.getMasterPluginList() : nullptr;
        if (list != nullptr)
        {
            section (tr != nullptr && isVocal (*tr) ? "VOCAL CHAIN" : tr != nullptr && tr->isFolderTrack() ? "BUS FX" : "CHAIN");
            int n = 0;
            for (auto p : *list)
            {
                if (dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr) continue;
                if (p->isSynth()) continue;
                Item it; it.type = Item::pluginRow; it.plugin = p; it.text = p->getName(); it.param = mainParam (*p);
                it.value = it.param != nullptr ? it.param->getParameterName() + " " + it.param->getCurrentValueAsString() : String ("click to open");
                add (it, 40);
                auto& b = items.back();
                b.knob = { b.r.getRight() - 30, b.r.getY() + 9, 22, 22 };
                b.toggle = { b.knob.getX() - 40, b.r.getY() + 11, 34, 18 };
                y += 4; ++n;
            }
            Item a; a.type = Item::link; a.text = "+  Add FX"; a.action = "addfx"; add (a, 22);
        }

        // the clip
        if (clip != nullptr)
        {
            section (u8 ("CLIP  \xc2\xb7  \"") + clip->getName() + "\"");
            if (auto* w = dynamic_cast<te::WaveAudioClip*> (clip))
            {
                auto q = request (*w);
                if (auto it = loudCache().find (q.key); it != loudCache().end())
                {
                    const auto& m = it->second;
                    row ("Loudness", m.lufs > -100 ? String (m.lufs, 1) + u8 (" LUFS  \xc2\xb7  peak ") + String (m.peak, 1) : String ("silent"));
                    Item mt; mt.type = Item::meter; mt.amount = (float) jlimit (0.0, 1.0, (m.lufs + 40.0) / 34.0); add (mt, 10);
                }
                else { startMeasure (*w); row ("Loudness", u8 ("measuring\xe2\x80\xa6")); }
                const auto kk = w->getOriginalFile().getFullPathName();
                if (auto it = keyCache().find (kk); it != keyCache().end())
                {
                    row ("Tempo (from the audio)", it->second.bpm > 0 ? String (it->second.bpm, 1) + " BPM" : String ("no steady beat"));
                    row ("Key", it->second.root >= 0 ? Warp::keyName (it->second.root, it->second.minor) + u8 ("  \xc2\xb7  ") + String (roundToInt (it->second.keyConfidence * 100.0f)) + " %" : String ("-"));
                }
                else { Item l; l.type = Item::link; l.text = u8 ("Read tempo & key\xe2\x80\xa6"); l.action = "readkey"; add (l, 20); }
                row (u8 ("Gain  \xc2\xb7  Fades"), (w->getGainDB() >= 0 ? "+" : "") + String (w->getGainDB(), 1) + u8 (" dB  \xc2\xb7  ") + String (roundToInt (w->getFadeIn().inSeconds() * 1000.0))
                                                + " / " + String (roundToInt (w->getFadeOut().inSeconds() * 1000.0)) + " ms");
                row ("Length", String (clip->getPosition().getLength().inSeconds(), 2) + " s");
            }
            else if (auto* mc = dynamic_cast<te::MidiClip*> (clip))
            {
                auto& seq = mc->getSequence();
                int lo = 127, hi = 0; double vel = 0; int n = 0;
                for (auto nt : seq.getNotes()) { lo = jmin (lo, nt->getNoteNumber()); hi = jmax (hi, nt->getNoteNumber()); vel += nt->getVelocity(); ++n; }
                row ("Notes", String (n));
                if (n > 0)
                {
                    row ("Range", MidiMessage::getMidiNoteName (lo, true, true, 4) + " - " + MidiMessage::getMidiNoteName (hi, true, true, 4));
                    row ("Velocity (average)", String (roundToInt (vel / n)));
                }
                row ("Length", String (clip->getPosition().getLength().inSeconds(), 2) + " s");
            }
        }

        // the project (nothing selected or the master)
        if (tr == nullptr)
        {
            section ("PROJECT");
            auto& ts = e.tempoSequence;
            auto& sig = ts.getTimeSigAt (te::TimePosition());
            row ("Tempo", String (ts.getBpmAt (te::TimePosition()), 2) + " BPM" + (ts.getNumTempos() > 1 ? "  (" + String (ts.getNumTempos()) + " changes)" : String()));
            row (u8 ("Signature  \xc2\xb7  Key"), String (sig.numerator.get()) + "/" + String (sig.denominator.get()) + u8 ("  \xc2\xb7  ") + e.state.getProperty ("maxKey", "-").toString());
            row ("Length", String (e.getLength().inSeconds() / 60.0, 0) + ":" + String ((int) std::fmod (e.getLength().inSeconds(), 60.0)).paddedLeft ('0', 2));
            int n = 0; for (auto t : te::getAllTracks (e)) if (dynamic_cast<te::AudioTrack*> (t) != nullptr) ++n;
            row ("Tracks", String (n));
        }

        // what to do with it
        if (tr != nullptr || clip != nullptr)
        {
            section ("DO");
            std::vector<std::pair<String, String>> b;
            const bool audio = dynamic_cast<te::WaveAudioClip*> (clip) != nullptr;
            if (tr != nullptr && tr->state.hasProperty ("maxAutoFx")) b.push_back ({ "openautofx", u8 ("Open Auto FX\xe2\x80\xa6") });
            else if (audio)
            {
                b.push_back ({ "autofx", u8 ("Auto FX\xe2\x80\xa6") });
                b.push_back ({ "stems", u8 ("Stem Split\xe2\x80\xa6") });
                b.push_back ({ "chords", "Detect Chords" });
                b.push_back ({ "tempo", u8 ("Tempo \xe2\x86\x92 Project") });
                b.push_back ({ "bounce", "Bounce" });
                b.push_back ({ "comp", u8 ("Comp Takes\xe2\x80\xa6") });
            }
            else if (dynamic_cast<te::MidiClip*> (clip) != nullptr)
            {
                b.push_back ({ "piano", "Piano Roll" });
                b.push_back ({ "bounce", "Bounce" });
            }
            if (clip != nullptr) b.push_back ({ "props", u8 ("Clip Properties\xe2\x80\xa6") });
            const int bw = (W - 2 * pad - 6) / 2;
            for (size_t i = 0; i < b.size(); ++i)
            {
                Item it; it.type = Item::button; it.action = b[i].first; it.text = b[i].second; it.colour = i == 0 ? P().accent : P().bg3;
                it.r = { pad + (int) (i % 2) * (bw + 6), y, bw, 26 };
                items.push_back (it);
                if (i % 2 == 1 || i + 1 == b.size()) y += 32;
            }
        }
        contentH = y + 10;
    }

    void paintItem (Graphics& g, const Item& it)
    {
        auto& c = P();
        const auto r = it.r;
        switch (it.type)
        {
            case Item::header:
            {
                g.setColour (it.colour); g.fillEllipse ((float) r.getX(), (float) r.getCentreY() - 4.5f, 9.0f, 9.0f);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.5f), Font::bold));
                g.drawText (it.text, r.withTrimmedLeft (15).withTrimmedRight (80), Justification::centredLeft, true);
                g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                const float pw = GlyphArrangement::getStringWidth (g.getCurrentFont(), it.value) + 16.0f;
                Rectangle<float> pill ((float) r.getRight() - pw, (float) r.getCentreY() - 9.0f, pw, 18.0f);
                g.setColour (c.bg3); g.fillRoundedRectangle (pill, 9.0f);
                g.setColour (c.text2); g.drawText (it.value, pill, Justification::centred);
                break;
            }
            case Item::section:
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                g.drawText (it.text, r, Justification::centredLeft, true);
                break;
            case Item::row:
                g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (it.text, r, Justification::centredLeft, true);
                g.setColour (c.text); g.drawText (it.value, r, Justification::centredRight, true);
                break;
            case Item::meter:
            {
                auto m = r.toFloat().reduced (0, 2);
                g.setColour (Colour (0xff111111)); g.fillRoundedRectangle (m, 3.0f);
                ColourGradient gr (Colour (0xff00c853), m.getX(), 0, Colour (0xffff3d2e), m.getRight(), 0, false);
                gr.addColour (0.7, Colour (0xff14b8a6));
                g.setGradientFill (gr); g.fillRoundedRectangle (m.withWidth (m.getWidth() * it.amount), 3.0f);
                break;
            }
            case Item::pluginRow:
            {
                const bool on = it.plugin != nullptr && it.plugin->isEnabled();
                const bool hot = isMouseOver() && r.contains (getMouseXYRelative().translated (0, scroll));
                g.setColour (hot ? c.bg2.brighter (0.06f) : c.bg2); g.fillRoundedRectangle (r.toFloat(), 6.0f);
                g.setColour (on ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (it.text, r.reduced (8, 0).withHeight (22).withY (r.getY() + 2).withTrimmedRight (80), Justification::centredLeft, true);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f)));
                g.drawText (it.value, r.reduced (8, 0).withY (r.getY() + 20).withHeight (16).withTrimmedRight (40), Justification::centredLeft, true);
                // on / off
                auto t = it.toggle.toFloat();
                g.setColour (on ? Colour (0xff00c853) : c.bg3); g.fillRoundedRectangle (t, 9.0f);
                g.setColour (on ? Colour (0xff04140a) : c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText (on ? "ON" : "OFF", t, Justification::centred);
                // the main knob (drag up / down, double-click: back to its default)
                if (it.param != nullptr)
                {
                    auto k = it.knob.toFloat();
                    g.setGradientFill (ColourGradient (Colour (0xfff2f2f2), k.getX() + k.getWidth() * 0.4f, k.getY() + k.getHeight() * 0.35f, Colour (0xff8e8e96), k.getRight(), k.getBottom(), true));
                    g.fillEllipse (k);
                    g.setColour (Colour (0xff2a2a2a)); g.drawEllipse (k, 1.5f);
                    const float a = MathConstants<float>::pi * (-0.75f + 1.5f * it.param->getCurrentNormalisedValue());
                    const auto cc = k.getCentre();
                    g.setColour (Colour (0xff1a1a1a));
                    g.drawLine (cc.x + std::sin (a) * 3.0f, cc.y - std::cos (a) * 3.0f, cc.x + std::sin (a) * 9.0f, cc.y - std::cos (a) * 9.0f, 2.0f);
                }
                break;
            }
            case Item::link:
            {
                const bool hot = isMouseOver() && r.contains (getMouseXYRelative().translated (0, scroll));
                g.setColour (hot ? c.accent2 : c.accent); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText (it.text, r, Justification::centredLeft, true);
                break;
            }
            case Item::button:
            {
                const bool hot = isMouseOver() && r.contains (getMouseXYRelative().translated (0, scroll));
                g.setColour (hot ? it.colour.brighter (0.12f) : it.colour); g.fillRoundedRectangle (r.toFloat(), 5.0f);
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                g.drawText (it.text, r.reduced (4, 0), Justification::centred, true);
                break;
            }
            default: break;
        }
    }

    String lastKey;
    int lastH = -1;
    void timerCallback() override
    {
        if (! isShowing()) return;
        // repainted when what it shows may have changed (selection, plug-ins, values, the playhead's clip)
        auto& sel = project.getSelection();
        String k; k << (int) sel.getNumObjectsSelected() << (project.selectedTrack != nullptr ? project.selectedTrack->itemID.toString() : String()) << (int) project.masterSelected;
        for (auto c : sel.getItemsOfType<te::Clip>()) k << c->itemID.toString();
        if (auto* t = project.selectedTrack.get())
            for (auto p : t->pluginList) { k << p->getName() << (int) p->isEnabled(); if (auto* m = mainParam (*p)) k << m->getCurrentValue(); }
        if (auto* t = project.selectedTrack.get()) if (auto* c = clipFor (*t)) k << c->itemID.toString() << c->getName();
        if (k != lastKey) { lastKey = k; repaint(); }
        const int h = idealHeight();
        if (h != lastH) { lastH = h; if (onHeightChanged) onHeightChanged(); }
    }

public:
    // "Read tempo & key": read now (it takes a moment, on the clip's whole file; remembered)
    void readTempoKey (te::Clip* c)
    {
        auto* w = dynamic_cast<te::WaveAudioClip*> (c);
        if (w == nullptr) return;
        keyCache()[w->getOriginalFile().getFullPathName()] = Warp::analyse (project.engine, w->getOriginalFile());
        repaint();
    }
};
