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
// 2026-11-09 (user 10:17, design/inspector_clip_track.png): a selected clip shows the clip itself - every function of
// the old region inspector (Mute, Loop, Reverse, Gain, Transpose, Fine Tune, Channels, Follow, Delay, Fades + curves,
// Quantize, Q-Strength, Velocity), changed in place - plus its analysis, source and actions; a selected track shows the
// track (M / S / R / phase / automation, its chain, volume, pan, group, sends, input monitoring). The old inspector
// is gone; its rows (RegionInspector) are the model behind the clip controls.
// Included from Main.cpp (uses Warp, Inspector.h).

class SmartInspector : public Component, private Timer
{
    UiPulse::Follower pulseFollower { *this };
    static String u8 (const char* t) { return String (CharPointer_UTF8 (t)); }
public:
    explicit SmartInspector (Project& p) : project (p) { startTimerHz (15); setRepaintsOnMouseActivity (true); }

    // an action button: "autofx", "stems", "chords", "tempo", "bounce", "comp", "piano", "props", "openautofx";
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
        // (2026-12-22, measured beside another app) each section's rows stand on one dark card
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].type != Item::section) continue;
            size_t k = i + 1;
            while (k < items.size() && items[k].type != Item::section && items[k].type != Item::header && items[k].type != Item::button && items[k].type != Item::link) ++k;
            if (k == i + 1) continue;
            const float top = (float) items[i + 1].r.getY() - 2.0f, bottom = (float) items[k - 1].r.getBottom() + 3.0f;
            g.setColour (Colours::black.withAlpha (0.22f)); g.fillRoundedRectangle (4.0f, top, (float) getWidth() - 8.0f, bottom - top, 8.0f);
        }
        // (2026-12-26, design-38) a control that does not fit whole at the lower edge is not drawn: a small arrow says that there is more
        const int visibleTo = scroll + getHeight();
        bool cut = false;
        for (auto& it : items)
        {
            if (it.type == Item::ctl && it.r.getY() < visibleTo && it.r.getBottom() > visibleTo) { cut = true; continue; }
            paintItem (g, it);
        }
        if (cut)
        {
            Path ch; const float ax = (float) getWidth() * 0.5f, ay = (float) visibleTo - 6.0f;
            ch.startNewSubPath (ax - 4.0f, ay - 2.0f); ch.lineTo (ax, ay + 2.0f); ch.lineTo (ax + 4.0f, ay - 2.0f);
            g.setColour (c.text2); g.strokePath (ch, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.restoreState();
    }

    void mouseDown (const MouseEvent& e) override
    {
        ++askToken; askLabel = {};                   // (a second click: no box to type in)
        const auto pos = e.getPosition().translated (0, scroll);
        for (auto& it : items)
        {
            if (! it.r.contains (pos)) continue;
            switch (it.type)
            {
                case Item::button:
                case Item::link:
                    if (onAction) onAction (it.action, shownClip.get(), this);
                    return;
                case Item::chips:
                    for (size_t k = 0; k < it.chipR.size(); ++k)
                        if (it.chipR[k].contains (pos) && it.chipList[k].click) { model.beginEdit (it.chipList[k].label); it.chipList[k].click(); repaint(); }
                    return;
                case Item::ctl:
                {
                    if (! it.enabled || ! it.set || e.mods.isPopupMenu()) return;       // (2026-12-26, mixer-2: a right-click changed the value)
                    const int idx = (int) (&it - items.data());
                    if (it.kind == RegionInspector::Kind::toggle) { model.beginEdit (it.text); it.set (it.get() > 0.5 ? 0.0 : 1.0); repaint(); return; }
                    if (it.kind == RegionInspector::Kind::choice)
                    {
                        for (size_t k = 0; k < it.segR.size(); ++k)
                            if (it.segR[k].contains (pos)) { model.beginEdit (it.text); it.set ((double) k); repaint(); return; }
                        PopupMenu m;
                        const int cur = (int) std::round (it.get());
                        for (int k = 0; k < it.choices.size(); ++k) m.addItem (k + 1, it.choices[k], true, k == cur);
                        auto set = it.set; auto label = it.text;
                        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (it.valueR.translated (0, -scroll))),
                                         [this, set, label] (int r) { if (r > 0) { model.beginEdit (label); set ((double) (r - 1)); repaint(); } });
                        return;
                    }
                    if (it.minusR.contains (pos) || it.plusR.contains (pos))
                    {
                        model.beginEdit (it.text);
                        it.set (jlimit (it.min, it.max, it.get() + (it.plusR.contains (pos) ? it.step : -it.step)));
                        repaint(); return;
                    }
                    // (2026-12-26, mixer-2 / 24) a click on the number: typed (on the release - a double-click still gives the
                    // default). A slider moves only from its own bar and from the value it has; a click on the word does nothing
                    if (e.getNumberOfClicks() == 1 && (it.slider ? pos.x > it.valueR.getRight() + 6 : it.valueR.contains (pos))) askLabel = it.text;
                    if (it.slider && ! it.valueR.expanded (6, 6).contains (pos)) return;
                    dragCtl = idx; dragCtlStart = jlimit (it.min, it.max, it.get()); dragCtlBegun = false;
                    return;
                }
                default: return;
            }
        }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (isPositiveAndBelow (dragCtl, (int) items.size()))
        {
            auto& it = items[(size_t) dragCtl];
            if (! dragCtlBegun)
            {
                if (! reallyDragged (e)) return;
                dragCtlBegun = true; askLabel = {};
                model.beginEdit (it.text);
            }
            if (it.slider)
            {
                // half a step a pixel at most (the bar is short: 56 px were 124 dB); Shift = fine
                const double px = jmin ((it.max - it.min) / (double) jmax (1, it.valueR.getWidth()), it.step > 0 ? it.step * 0.5 : 1.0e9);
                const double unit = e.mods.isShiftDown() ? it.step / 5.0 : it.step;
                double v = dragCtlStart + FineDrag::right (e) * px;
                if (unit > 0) v = std::round (v / unit) * unit;
                it.set (jlimit (it.min, it.max, v));
            }
            else
            {
                // up / right = more; Shift = fine
                const double steps = std::round ((FineDrag::right (e, 1.0f / 3.0f) + FineDrag::up (e, 1.0f / 3.0f)) / 4.0);
                it.set (jlimit (it.min, it.max, dragCtlStart + steps * it.step));
            }
            repaint();
            return;
        }
    }
    void mouseUp (const MouseEvent&) override
    {
        dragCtl = -1;
        if (askLabel.isNotEmpty())
        {
            const auto label = askLabel; askLabel = {};
            Timer::callAfterDelay (MouseEvent::getDoubleClickTimeout(), [sp = SafePointer<SmartInspector> (this), label, n = ++askToken]
            { if (sp != nullptr && sp->askToken == n) sp->askRow (label); });
        }
    }
public:
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const auto pos = e.getPosition().translated (0, scroll);
        // a value: back to its default
        for (auto& it : items)
            if (it.type == Item::ctl && it.enabled && it.set && it.kind == RegionInspector::Kind::number && it.r.contains (pos)
                && ! it.minusR.contains (pos) && ! it.plusR.contains (pos))
            {
                model.beginEdit (it.text);
                it.set (RegionInspector::defaultFor (it.text, it.min, it.max));
                repaint();
                return;
            }
    }
    Wheel::Pixels wheelY;           // (2026-12-26, control-3: a slow swipe did nothing; as fast as the other panels)
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
    {
        scroll = jlimit (0, jmax (0, contentH - getHeight()), scroll - wheelY.take (w.deltaY * 224.0));
        repaint();
    }

    // the project is about to close: nothing of it may stay held here (the controls hold its tracks and clips)
    void releaseEdit() { items.clear(); shownClip = nullptr; dragCtl = -1; model.releaseEdit(); lastKey.clear(); }

    // how tall its content is now (the channel strip goes under it)
    int idealHeight() { layout(); return contentH; }
    // (independent UI test 2026-11-12: a row cut in half where the strip starts) the tallest height up to limit that
    // ends between two rows (the rest scrolls)
    int heightAtRowEnd (int limit)
    {
        layout(); if (contentH <= limit) return contentH;
        int best = 0;
        // (a section's name with nothing of it under it is not an end: the line before it is)
        for (auto& it : items) { const int b = it.r.getBottom() + 4; if (b <= limit && it.type != Item::section && it.type != Item::header) best = jmax (best, b); }
        return best > limit / 2 ? best : limit;
    }

    // (tests) what it shows now
    String describe()
    {
        layout();
        String s;
        for (auto& it : items)
        {
            const String v = it.type == Item::ctl && it.textOf ? it.textOf() : it.type == Item::chips ? String() : it.value;
            if (it.type == Item::chips) for (auto& c : it.chipList) s << "[" << c.label << (c.on && c.on() ? " on" : "") << "] ";
            if (it.text.isNotEmpty()) s << it.text << (v.isNotEmpty() ? " = " + v : String()) << "\n";
            else if (it.type == Item::chips) s << "\n";
        }
        return s;
    }
    // (tests) a control's value set as if dragged / picked
    bool setControl (const String& label, double v)
    {
        layout();
        for (auto& it : items) if (it.type == Item::ctl && it.text == label && it.set) { model.beginEdit (label); it.set (v); return true; }
        return false;
    }
    bool clickChip (const String& label)
    {
        layout();
        for (auto& it : items) if (it.type == Item::chips) for (auto& c : it.chipList) if (c.label == label && c.click) { c.click(); return true; }
        return false;
    }
    // (tests) the loudness of a clip as measured here (blocks until it is), LUFS and peak dBFS
    static std::pair<double, double> measureNow (te::WaveAudioClip& c)
    {
        auto m = measure (request (c, 0));
        return { m.lufs, m.peak };
    }

private:
    Project& project;

    struct Item
    {
        enum Type { header, section, row, meter, button, link, note, sub, chips, ctl } type;
        // (ctl / chips) a control on a row of the region model: get / set / text, its range or choices
        RegionInspector::Kind kind = RegionInspector::Kind::number;
        double min = 0, max = 1, step = 1;
        std::function<double()> get;
        std::function<void (double)> set;
        std::function<String()> textOf;
        StringArray choices;
        bool enabled = true, slider = false;
        Rectangle<int> minusR, plusR, valueR;
        std::vector<Rectangle<int>> segR;
        struct Chip { String label; std::function<bool()> on; std::function<void()> click; Colour colour; };
        std::vector<Chip> chipList;
        std::vector<Rectangle<int>> chipR;
        Rectangle<int> r;
        String text, value;
        Colour colour;
        String action;
        float amount = 0;      // meter
    };
    std::vector<Item> items;
    int contentH = 0, scroll = 0;
    RegionInspector model { project };          // the clip / track rows (not shown itself)
    int dragCtl = -1; double dragCtlStart = 0;  // a value being dragged (index into items)
    te::Clip::Ptr shownClip;
    // (2026-12-26, mixer-24) a value typed: the row is looked up again by its name when the box is closed, and only while the same
    // clips / track are selected
    bool dragCtlBegun = false;
    String askLabel; int askToken = 0;
    String selectionKey() const
    {
        String k; k << String::toHexString ((pointer_sized_int) project.getEditPtr()) << (project.masterSelected ? "M" : "");
        if (project.selectedTrack != nullptr) k << project.selectedTrack->itemID.toString();
        if (project.getEditPtr() != nullptr) for (auto c : project.getSelection().getItemsOfType<te::Clip>()) k << "," << c->itemID.toString();
        if (shownClip != nullptr) k << ";" << shownClip->itemID.toString();        // (2026-12-28: a typed value goes only to the clip it was read from)
        return k;
    }
    Item* numberRow (const String& label)
    {
        layout();
        for (auto& it : items) if (it.type == Item::ctl && it.kind == RegionInspector::Kind::number && it.enabled && it.set && it.text == label) return &it;
        return nullptr;
    }
    void askRow (const String& label)
    {
        auto* it = numberRow (label);
        if (it == nullptr || ! isShowing()) return;
        const double v = it->get();
        const String now = label == "Pan" ? String (roundToInt (v)) : v == std::round (v) ? String (roundToInt (v)) : String (v, 2);
        UI::askValue (localAreaToGlobal (it->r.translated (0, -scroll)), label, now, label == "Pan" ? "L30 / R30 or -30 / 30   0 = centre" : "-6 = set   +3 / --3 = up / down by 3",
                      [sp = SafePointer<SmartInspector> (this), label, key = selectionKey()] (const String& typed)
        {
            if (sp == nullptr || sp->selectionKey() != key) return;
            auto* row = sp->numberRow (label);
            if (row == nullptr) return;
            auto text = typed.trim();
            if (label == "Pan" && text.containsAnyOf ("0123456789"))       // "30 L", "L30"
                if (const bool left = text.containsIgnoreCase ("l"); left || text.containsIgnoreCase ("r"))
                    text = (left ? "=-" : "=") + text.retainCharacters ("0123456789.,");
            if (auto x = UI::parseValueEdit (text, row->get(), row->min, row->max))
            {
                sp->model.beginEdit (label);
                row->set (*x);
                sp->repaint();
            }
        });
    }
    static bool armed (te::Edit& e, te::AudioTrack& t)
    {
        for (auto in : e.getAllInputDevices()) if (te::isOnTargetTrack (*in, t, 0) && in->isRecordingEnabled (t.itemID)) return true;
        return false;
    }
    // the audio inputs that record onto the track (their monitoring is the track's input monitoring)
    static Array<te::InputDevice*> inputsOf (te::Edit& e, te::AudioTrack& t)
    {
        Array<te::InputDevice*> out;
        for (auto in : e.getAllInputDevices())
            if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice && te::isOnTargetTrack (*in, t, 0)) out.addIfNotAlreadyThere (&in->getInputDevice());
        return out;
    }

    // (2026-12-23) what the disk says about a clip's file (its date, its format), read in the background and remembered: it was asked on
    // the window's thread at every look (15 times a second), and a busy external drive held the window (150 - 188 ms in his log)
    struct Facts { int64 time = 0; double rate = 0; int bits = 0, channels = 0; bool known = false; double asked = -1.0e9; };
    static std::map<String, Facts>& factCache() { static std::map<String, Facts> m; return m; }
    Facts factsOf (const File& f)
    {
        auto& x = factCache()[f.getFullPathName()];
        const double now = Time::getMillisecondCounterHiRes();
        if (now - x.asked > 5000.0)
        {
            x.asked = now;
            Component::SafePointer<SmartInspector> safe (this);
            Thread::launch ([f, safe, old = x]
            {
                auto n = old; n.known = true;
                n.time = f.getLastModificationTime().toMilliseconds();
                if (! old.known || n.time != old.time)
                {
                    AudioFormatManager fm; fm.registerBasicFormats();
                    if (std::unique_ptr<AudioFormatReader> r { fm.createReaderFor (f) }) { n.rate = r->sampleRate; n.bits = (int) r->bitsPerSample; n.channels = (int) r->numChannels; }
                    MessageManager::callAsync ([f, n, safe] { auto& t = factCache()[f.getFullPathName()]; const auto asked = t.asked; t = n; t.asked = asked; if (safe != nullptr) safe->repaint(); });
                }
            });
        }
        return x;
    }

    // the loudness of a clip, measured in the background (cached by its file, range and gain)
    struct Req { File file; double offset = 0, length = 0, speed = 1; bool reversed = false; float gain = 1; String key; };
    struct Loud { double lufs = -200, peak = -200; bool done = false, tooShort = false; };
    static std::map<String, Loud>& loudCache() { static std::map<String, Loud> m; return m; }
    static std::map<String, Warp::Info>& keyCache() { static std::map<String, Warp::Info> m; return m; }
    std::set<String> pending;

    static Req request (te::WaveAudioClip& c, int64 fileTime)
    {
        Req q;
        q.file = c.getOriginalFile();
        q.speed = Tools::fileRate (c);      // (2026-12-24: also right for a clip that follows the tempo)
        q.offset = c.getPosition().getOffset().inSeconds() * q.speed;
        q.length = c.getPosition().getLength().inSeconds() * q.speed;
        if (c.isLooping()) { const auto lr = c.getLoopRange(); q.offset = lr.getStart().inSeconds() * q.speed; q.length = jmin (q.length, lr.getLength().inSeconds() * q.speed); }
        q.reversed = c.getIsReversed();
        q.gain = Decibels::decibelsToGain (c.getGainDB());
        q.key = q.file.getFullPathName() + "|" + String (q.offset, 3) + "|" + String (q.length, 3) + (q.reversed ? "r|" : "|") + String (c.getGainDB(), 2)
                + "|" + String (fileTime);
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
        const int64 a = q.reversed ? jmax ((int64) 0, r->lengthInSamples - (int64) ((q.offset + q.length) * fs)) : (int64) (q.offset * fs), n = jmin ((int64) (q.length * fs), r->lengthInSamples - a);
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
        // (2026-12-26, ui-26) the last part under 100 ms: its peak counts too
        if (const int rest = (int) (n % step); rest > 0)
        {
            r->read (&buf, 0, rest, a + n - rest, true, ch > 1);
            peak = std::max (peak, (double) buf.getMagnitude (0, rest) * q.gain);
        }
        out.tooShort = stepPow.size() < 4;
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
    void startMeasure (const Req& q)
    {
        if (loudCache().count (q.key) || pending.count (q.key)) return;
        pending.insert (q.key);
        Component::SafePointer<SmartInspector> safe (this);
        Thread::launch ([q, safe]
        {
            auto m = measure (q);
            MessageManager::callAsync ([q, m, safe] { loudCache()[q.key] = m; if (safe != nullptr) { safe->pending.erase (q.key); safe->repaint(); } });
        });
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
        // (2026-12-28) in a gap: the clip nearest to the playhead (it was the first clip of the track, perhaps far away)
        te::Clip* best = nullptr; double bestD = 1.0e18;
        for (auto c : ct->getClips())
        {
            const auto r = c->getPosition().time;
            const double d = jmin (std::abs ((r.getStart() - now).inSeconds()), std::abs ((r.getEnd() - now).inSeconds()));
            if (d < bestD) { bestD = d; best = c; }
        }
        return best;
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
        if (project.getEditPtr() == nullptr) { contentH = 0; return; }
        auto& e = project.getEdit();
        auto& sel = project.getSelection();
        te::Clip* clip = nullptr;
        int numClips = 0;
        for (auto c : sel.getItemsOfType<te::Clip>()) { if (clip == nullptr) clip = c; ++numClips; }
        const bool clipSelected = clip != nullptr;
        te::Track* tr = clip != nullptr ? clip->getTrack() : project.selectedTrack.get();
        if (project.masterSelected && clip == nullptr) tr = nullptr;
        // (user 2026-12-28, design/inspector_v7.png) one inspector whatever is selected: with no clip selected it shows the
        // track's clip under the playhead, so the same rows stand in the same places
        te::Clip::Ptr under = clip == nullptr && tr != nullptr ? clipFor (*tr) : nullptr;
        // (2026-12-28) while a value is dragged or held by the mouse the clip does not change under it (the playhead moves on in playback)
        if (clip == nullptr && tr != nullptr && (dragCtl >= 0 || isMouseButtonDown()) && model.fallback != nullptr && model.fallback->getTrack() == tr) under = model.fallback;
        model.fallback = under;
        if (clip == nullptr && under != nullptr) { clip = under.get(); numClips = 1; }
        shownClip = clip;

        // a control on a row of the model ("Gain", "Transpose"...): a slider, - value +, a segmented choice or a menu
        std::map<String, RegionInspector::Row> rowsByLabel;
        StringArray rowOrder;
        auto takeRows = [&] (std::vector<RegionInspector::Row> v)
        {
            for (auto& r : v)
            {
                auto key = r.label;
                if (rowsByLabel.count (key)) key << " 2";          // (the second "Curve": the fade out's)
                rowsByLabel[key] = r; rowOrder.add (key);
            }
        };
        StringArray used;
        auto ctl = [&] (const String& key, const String& shownAs = {}, bool slider = false)
        {
            auto it0 = rowsByLabel.find (key);
            if (it0 == rowsByLabel.end()) return;
            used.add (key);
            const auto& r = it0->second;
            Item it; it.type = Item::ctl; it.text = shownAs.isNotEmpty() ? shownAs : r.label; it.kind = r.kind;
            it.min = r.min; it.max = r.max; it.step = r.step; it.get = r.get; it.set = r.set; it.textOf = r.text; it.choices = r.choices;
            it.enabled = r.enabled; it.slider = slider && r.kind == RegionInspector::Kind::number;
            add (it, 24);
            auto& b = items.back();
            auto right = b.r.withTrimmedLeft (jmin (110, b.r.getWidth() / 2 - 10));
            if (b.kind == RegionInspector::Kind::number && ! b.slider && b.enabled && b.set)
            {
                b.minusR = right.withWidth (20).withSizeKeepingCentre (20, 18).withX (right.getRight() - 96);
                b.plusR = b.minusR.withX (right.getRight() - 20);
                b.valueR = Rectangle<int> (b.minusR.getRight(), b.minusR.getY(), b.plusR.getX() - b.minusR.getRight(), 18);
            }
            else if (b.slider) { b.valueR = right.withTrimmedRight (62).withSizeKeepingCentre (right.getWidth() - 62, 14); }
            else if (b.kind == RegionInspector::Kind::choice)
            {
                int total = 0; for (auto& c : b.choices) total += c.length();
                if (b.choices.size() <= 4 && total <= 18)
                {
                    const int w = jmin (right.getWidth(), 34 * b.choices.size() + 12);
                    auto area = right.removeFromRight (w).withSizeKeepingCentre (w, 18);
                    for (int k = 0; k < b.choices.size(); ++k) b.segR.push_back (area.withX (area.getX() + k * w / b.choices.size()).withWidth (w / b.choices.size()));
                    b.valueR = area;
                }
                else { const int cw = jmin (right.getWidth(), 120); b.valueR = right.removeFromRight (cw).withSizeKeepingCentre (cw, 18); }
            }
        };
        auto chips = [&] (std::vector<Item::Chip> list)
        {
            if (list.empty()) return;
            Item it; it.type = Item::chips; it.chipList = std::move (list);
            add (it, 26);
            auto& b = items.back();
            const int n = (int) b.chipList.size(), gap = 5, w = (b.r.getWidth() - gap * (n - 1)) / n;
            for (int k = 0; k < n; ++k) b.chipR.push_back ({ b.r.getX() + k * (w + gap), b.r.getY() + 2, w, 22 });
        };
        auto chipFor = [&] (const String& key, const String& shownAs, Colour on) -> std::optional<Item::Chip>
        {
            auto it0 = rowsByLabel.find (key);
            if (it0 == rowsByLabel.end() || ! it0->second.enabled) return {};
            used.add (key);
            auto r = it0->second;
            return Item::Chip { shownAs, [r] { return r.get() > 0.5; }, [r] { r.set (r.get() > 0.5 ? 0.0 : 1.0); }, on };
        };

        //======================================================================== a track with its clip
        if (tr != nullptr)
        {
            takeRows (model.clipRowsNow (false));        // (none while the track has no clip)
            takeRows (model.clipRowsNow (true));
            auto* w = dynamic_cast<te::WaveAudioClip*> (clip);
            auto* mc = dynamic_cast<te::MidiClip*> (clip);
            {
                Item h; h.type = Item::header;
                h.text = tr->getName(); h.colour = TrackHelpers::colourOf (*tr);
                h.value = tr->state.hasProperty ("maxAutoFx") ? "Auto FX bus" : tr->isFolderTrack() ? "Bus" : isVocal (*tr) ? "Vocal track"
                        : TrackHelpers::isInstrumentTrack (*tr) ? "Instrument track" : "Audio track";
                add (h, 24);
                Item sb; sb.type = Item::sub;
                if (auto* ct = dynamic_cast<te::ClipTrack*> (tr)) sb.text = String (ct->getClips().size()) + " clip" + (ct->getClips().size() == 1 ? "" : "s");
                if (auto* at = dynamic_cast<te::AudioTrack*> (tr)) for (auto* d : inputsOf (e, *at)) { sb.text << u8 (" \xc2\xb7 input: ") << d->getName(); break; }
                add (sb, 18);
            }
            // ---- the clip: always these rows, in these places
            section ("CLIP|" + (clip == nullptr ? String ("no clip") : numClips > 1 ? String (numClips) + " clips" : clip->getName()));
            {
                std::vector<Item::Chip> cl;
                for (auto nm : { "Mute", "Loop", "Reverse" })
                {
                    if (auto c = chipFor (nm, nm, P().accent)) cl.push_back (*c);
                    else cl.push_back ({ nm, [] { return false; }, [] {}, P().accent });
                }
                chips (cl);
            }
            auto fixed = [&] (const String& key, const String& shownAs, bool slider = false)
            {
                auto f = rowsByLabel.find (key);
                if (f != rowsByLabel.end() && f->second.enabled) { ctl (key, shownAs, slider); return; }
                if (f != rowsByLabel.end()) used.add (key);
                Item it; it.type = Item::row; it.text = shownAs; it.value = "-"; add (it, 24);      // (not for this kind of clip)
            };
            fixed ("Quantize", "Quantize"); fixed ("Q-Strength", "Q-Strength", true); fixed ("Transpose", "Transpose");
            fixed ("Fine Tune", "Fine tune"); fixed ("Follow", "Follow tempo");
            if (mc != nullptr) fixed ("Velocity", "Velocity"); else fixed ("Gain", "Gain", true);
            fixed ("Delay", "Delay"); fixed ("Fade In", "Fade in"); fixed ("Fade Out", "Fade out");

            // ---- the track: what the strip under it does not have
            section ("TRACK");
            if (auto* at = dynamic_cast<te::AudioTrack*> (tr))
            {
                Item it; it.type = Item::ctl; it.text = "Freeze"; it.kind = RegionInspector::Kind::toggle;
                te::Track::Ptr keep (at);
                it.get = [keep] { auto* a = dynamic_cast<te::AudioTrack*> (keep.get()); return a != nullptr && a->isFrozen (te::Track::individualFreeze) ? 1.0 : 0.0; };
                it.set = [this] (double) { if (onAction) onAction ("freeze", nullptr, this); };
                add (it, 24);
            }
            else { Item it; it.type = Item::row; it.text = "Freeze"; it.value = "-"; add (it, 24); }
            {
                bool has = false;
                for (auto& r : model.trackRowsNow()) if (r.label == "Group") { rowsByLabel["Track Group"] = r; has = true; }
                if (has) ctl ("Track Group", "Group");
                else { Item it; it.type = Item::row; it.text = "Group"; it.value = "-"; add (it, 24); }
            }
            {
                const auto before = items.size();
            if (auto* at = dynamic_cast<te::AudioTrack*> (tr))
            {
                auto ins = inputsOf (e, *at);
                if (! ins.isEmpty())
                {
                    Item it; it.type = Item::ctl; it.text = "Monitoring"; it.kind = RegionInspector::Kind::choice;
                    it.choices = { "Auto", "On", "Off" };
                    // (2026-12-26, ui-19) looked up at every use: a device restart deletes the devices and makes new ones
                    auto now = [keep = te::AudioTrack::Ptr (at)] { return keep->state.getParent().isValid() ? inputsOf (keep->edit, *keep) : Array<te::InputDevice*>(); };
                    it.get = [now] { auto list = now(); if (list.isEmpty()) return 0.0; auto m = list.getFirst()->getMonitorMode(); return m == te::InputDevice::MonitorMode::automatic ? 0.0 : m == te::InputDevice::MonitorMode::on ? 1.0 : 2.0; };
                    it.set = [now] (double v) { for (auto* d : now()) d->setMonitorMode (v < 0.5 ? te::InputDevice::MonitorMode::automatic : v < 1.5 ? te::InputDevice::MonitorMode::on : te::InputDevice::MonitorMode::off); };
                    it.textOf = [it] { return it.choices[(int) it.get()]; };
                    add (it, 24);
                    auto& b = items.back();
                    auto right = b.r.withTrimmedLeft (b.r.getWidth() / 2);
                    const int sw = jmin (right.getWidth(), 114);
                    auto area = right.removeFromRight (sw).withSizeKeepingCentre (sw, 18);
                    for (int k = 0; k < 3; ++k) b.segR.push_back (area.withX (area.getX() + k * sw / 3).withWidth (sw / 3));
                    b.valueR = area;
                }
            }
                if (items.size() == before) { Item it; it.type = Item::row; it.text = "Monitoring"; it.value = "no input"; add (it, 24); }
            }

            // ---- under them (it scrolls): the clip's other settings, what was measured, the file
            if (clip != nullptr)
            {
                bool more = false;
                auto extra = [&] (const String& k, const String& shownAs = {})
                {
                    auto f = rowsByLabel.find (k);
                    if (f == rowsByLabel.end() || used.contains (k) || k == "Source" || f->second.kind == RegionInspector::Kind::toggle || ! f->second.enabled) return;
                    if (! more) { section ("MORE"); more = true; }
                    ctl (k, shownAs);
                };
                extra ("Channels"); extra ("Curve", "Fade in curve"); extra ("Curve 2", "Fade out curve");
                for (auto& k : rowOrder) extra (k);
            if (w != nullptr)
            {
                section ("ANALYSIS");
                const auto facts = factsOf (w->getOriginalFile());
                auto q = request (*w, facts.time);
                if (auto it = loudCache().find (q.key); it != loudCache().end())
                {
                    const auto& m = it->second;
                    // (2026-12-26, ui-26) under 0.4 s there is no loudness, but it is not silent
                    row ("Loudness", m.lufs > -100 ? String (m.lufs, 1) + u8 (" LUFS  \xc2\xb7  peak ") + String (m.peak, 1)
                                     : m.tooShort && m.peak > -100 ? u8 ("too short for LUFS  \xc2\xb7  peak ") + String (m.peak, 1) : String ("silent"));
                    Item mt; mt.type = Item::meter; mt.amount = (float) jlimit (0.0, 1.0, (m.lufs + 40.0) / 34.0); add (mt, 10);
                }
                else { if (facts.known) startMeasure (q); row ("Loudness", u8 ("measuring\xe2\x80\xa6")); }
                const auto kk = w->getOriginalFile().getFullPathName();
                if (auto it = keyCache().find (kk); it != keyCache().end())
                {
                    row ("Tempo (from the audio)", it->second.bpm > 0 ? String (it->second.bpm, 1) + " BPM" : String ("no steady beat"));
                    row ("Key", it->second.root >= 0 ? Warp::keyName (it->second.root, it->second.minor) + u8 ("  \xc2\xb7  ") + String (roundToInt (it->second.keyConfidence * 100.0f)) + " %" : String ("-"));
                }
                else { Item l; l.type = Item::link; l.text = u8 ("Read tempo & key\xe2\x80\xa6"); l.action = "readkey"; add (l, 20); }
                section ("SOURCE");
                const auto f = w->getOriginalFile();
                row ("File", f.getFileName());
                row ("Format", ! facts.known ? u8 ("\xe2\x80\xa6") : facts.rate <= 0 ? String ("not found")
                                   : String (facts.rate / 1000.0, facts.rate == 44100.0 ? 1 : 0) + u8 (" kHz \xc2\xb7 ") + String (facts.bits) + u8 ("-bit \xc2\xb7 ")
                                     + (facts.channels == 1 ? "mono" : facts.channels == 2 ? "stereo" : String (facts.channels) + " ch"));
            }
            else if (mc != nullptr)
            {
                section ("WHAT IS IN IT");
                auto& seq = mc->getSequence();
                int lo = 127, hi = 0; double vel = 0; int n = 0;
                std::vector<std::pair<double, int>> ns;
                for (auto nt : seq.getNotes()) { if (! TrackHelpers::noteHeard (*mc, *nt)) continue; lo = jmin (lo, nt->getNoteNumber()); hi = jmax (hi, nt->getNoteNumber()); vel += nt->getVelocity(); ++n; ns.push_back ({ nt->getStartBeat().inBeats(), nt->getNoteNumber() }); }
                row ("Notes", String (n));
                if (n > 0)
                {
                    row ("Range", MidiMessage::getMidiNoteName (lo, true, true, Prefs::middleC()) + u8 (" \xe2\x80\x93 ") + MidiMessage::getMidiNoteName (hi, true, true, Prefs::middleC()));
                    row ("Velocity (average)", String (roundToInt (vel / n)));
                    StringArray names;
                    for (auto& c : BrowserIndex::chordsOfNotes (ns)) names.add (c.second);
                    if (! names.isEmpty()) row ("Chords", names.size() > 6 ? names.joinIntoString (u8 (" \xc2\xb7 ")).upToFirstOccurrenceOf (names[5], true, false) + u8 (" \xe2\x80\xa6") : names.joinIntoString (u8 (" \xc2\xb7 ")));
                }
            }
            }
        }
        else if (project.masterSelected)
        {
            Item h; h.type = Item::header; h.text = "Master"; h.colour = Colour (0xff5b6b7f); h.value = "Output";
            add (h, 24);
        }
        else
        {
            Item h; h.type = Item::header;
            h.text = project.getFile().existsAsFile() ? project.getFile().getFileNameWithoutExtension() : String ("Project"); h.colour = P().accent; h.value = "Project";
            add (h, 26);
        }

        // the project (nothing selected, the master, or a track)
        if (tr == nullptr && ! clipSelected)
        {
            section ("PROJECT");
            auto& ts = e.tempoSequence;
            auto& sig = ts.getTimeSigAt (te::TimePosition());
            row (u8 ("Tempo  \xc2\xb7  key"), String (ts.getBpmAt (te::TimePosition()), 1) + " BPM" + (ts.getNumTempos() > 1 ? " (" + String (ts.getNumTempos()) + ")" : String())
                                              + u8 ("  \xc2\xb7  ") + e.state.getProperty ("maxKey", "-").toString());
            if (tr == nullptr)
            {
                row ("Signature", String (sig.numerator.get()) + "/" + String (sig.denominator.get()));
                row ("Length", String ((int) (e.getLength().inSeconds() / 60.0)) + ":" + String ((int) std::fmod (e.getLength().inSeconds(), 60.0)).paddedLeft ('0', 2));
                int n = 0; for (auto t : te::getAllTracks (e)) if (dynamic_cast<te::AudioTrack*> (t) != nullptr) ++n;
                row ("Tracks", String (n));
            }
        }

        // what to do with it
        if (tr != nullptr || clip != nullptr)
        {
            std::vector<std::pair<String, String>> b;
            const bool audio = dynamic_cast<te::WaveAudioClip*> (clip) != nullptr;
            if (tr != nullptr && tr->state.hasProperty ("maxAutoFx")) b.push_back ({ "openautofx", u8 ("Open Auto FX\xe2\x80\xa6") });
            if (audio)
            {
                b.push_back ({ "autofx", u8 ("Auto FX\xe2\x80\xa6") });
                b.push_back ({ "stems", u8 ("Stem Split\xe2\x80\xa6") });
                b.push_back ({ "chords", "Detect Chords" });
                b.push_back ({ "tempo", u8 ("Tempo \xe2\x86\x92 Project") });
                b.push_back ({ "bounce", "Bounce" });
                b.push_back ({ "comp", u8 ("Comp Takes\xe2\x80\xa6") });
                b.push_back ({ "editor", "Audio Editor" });
            }
            else if (dynamic_cast<te::MidiClip*> (clip) != nullptr)
            {
                b.push_back ({ "piano", "Piano Roll" });
                b.push_back ({ "bounce", "Bounce" });
                b.push_back ({ "tochords", u8 ("To Chord Track") });
            }
            if (tr != nullptr && dynamic_cast<te::AudioTrack*> (tr) != nullptr)
            {
                b.push_back ({ "bouncetrack", "Bounce Track" });
                b.push_back ({ "loadtemplate", u8 ("From Template\xe2\x80\xa6") });
                b.push_back ({ "template", u8 ("Save as Template\xe2\x80\xa6") });
            }
            if (clip != nullptr) b.push_back ({ "props", u8 ("Clip Properties\xe2\x80\xa6") });
            if (! b.empty()) section ("DO");
            const int bw = (W - 2 * pad - 6) / 2;
            for (size_t i = 0; i < b.size(); ++i)
            {
                Item it; it.type = Item::button; it.action = b[i].first; it.text = b[i].second; it.colour = P().bg3;
                it.r = { pad + (int) (i % 2) * (bw + 6), y, bw, 26 };
                items.push_back (it);
                if (i % 2 == 1 || i + 1 == b.size()) y += 32;
            }
        }
        contentH = y + 10;
        scroll = jlimit (0, jmax (0, contentH - getHeight()), scroll);         // (2026-12-26, ui-13: another, shorter selection stood scrolled out of sight)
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
                // a quiet heading in normal letters (small bold capitals looked cheap)
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (it.text.substring (0, 1) + it.text.substring (1).upToFirstOccurrenceOf ("|", false, false).toLowerCase(), r, Justification::centredLeft, true);
                if (it.text.containsChar ('|'))
                {
                    g.setColour (c.text2); g.setFont (FontOptions (UI::fs (10.5f)));
                    g.drawText (it.text.fromFirstOccurrenceOf ("|", false, false), r.withTrimmedLeft (50), Justification::centredRight, true);
                }
                break;
            case Item::sub:
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (it.text, r.withTrimmedLeft (15), Justification::centredLeft, true);
                break;
            case Item::chips:
                for (size_t k = 0; k < it.chipList.size(); ++k)
                {
                    const bool on = it.chipList[k].on && it.chipList[k].on();
                    auto cr = it.chipR[k].toFloat();
                    g.setColour (on ? it.chipList[k].colour : c.bg3); g.fillRoundedRectangle (cr, 5.0f);
                    g.setColour (on ? Colours::white : c.text2); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                    g.drawText (it.chipList[k].label, cr, Justification::centred);
                }
                break;
            case Item::ctl:
            {
                g.setColour (it.enabled ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (it.text, r, Justification::centredLeft, true);
                const String txt = it.textOf ? it.textOf() : String (it.get ? it.get() : 0.0, 1);
                g.setFont (FontOptions (UI::fs (11.0f)));
                if (! it.enabled || ! it.set) { g.setColour (c.text3); g.drawText (txt, r, Justification::centredRight, true); break; }
                if (it.kind == RegionInspector::Kind::toggle)
                {
                    const bool on = it.get() > 0.5;
                    auto t = Rectangle<float> ((float) r.getRight() - 34.0f, (float) r.getCentreY() - 9.0f, 34.0f, 18.0f);
                    g.setColour (on ? c.accent : c.bg3); g.fillRoundedRectangle (t, 9.0f);
                    g.setColour (on ? Colours::white : c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                    g.drawText (on ? "ON" : "OFF", t, Justification::centred);
                }
                else if (! it.segR.empty())
                {
                    const int cur = (int) std::round (it.get());
                    g.setColour (c.bg3); g.fillRoundedRectangle (it.valueR.toFloat(), 5.0f);
                    for (size_t k = 0; k < it.segR.size(); ++k)
                    {
                        if ((int) k == cur) { g.setColour (c.neutralOn); g.fillRoundedRectangle (it.segR[k].toFloat().reduced (1.0f), 4.0f); }      // (2026-12-26, design-16)
                        g.setColour ((int) k == cur ? c.onNeutral() : c.text2); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                        g.drawText (it.choices[(int) k], it.segR[k], Justification::centred, true);
                    }
                }
                else if (it.kind == RegionInspector::Kind::choice)
                {
                    g.setColour (c.bg3); g.fillRoundedRectangle (it.valueR.toFloat(), 5.0f);
                    g.setColour (c.text); g.drawText (txt, it.valueR.reduced (7, 0).withTrimmedRight (13), Justification::centredLeft, true);
                    Path ch; const float hx = (float) it.valueR.getRight() - 12.0f, hy = (float) it.valueR.getCentreY();
                    ch.startNewSubPath (hx - 3.5f, hy - 1.8f); ch.lineTo (hx, hy + 1.8f); ch.lineTo (hx + 3.5f, hy - 1.8f);
                    g.setColour (c.text2); g.strokePath (ch, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
                }
                else if (it.slider)
                {
                    auto tr = it.valueR.toFloat().withSizeKeepingCentre ((float) it.valueR.getWidth(), 4.0f);
                    const float t = (float) jlimit (0.0, 1.0, (it.get() - it.min) / jmax (1.0e-9, it.max - it.min));
                    g.setColour (Colour (0xff313131)); g.fillRoundedRectangle (tr, 2.0f);
                    // (a value with a middle - pan, gain - is filled from its zero, not from the left end)
                    const float zero = it.min < 0.0 && std::abs (it.min + it.max) < 1.0e-6 ? 0.5f : 0.0f;
                    g.setColour (c.neutralFill); g.fillRoundedRectangle (tr.withX (tr.getX() + tr.getWidth() * jmin (zero, t)).withWidth (tr.getWidth() * std::abs (t - zero)), 2.0f);
                    g.setColour (P().text); g.fillEllipse (tr.getX() + tr.getWidth() * t - 6.0f, tr.getCentreY() - 6.0f, 12.0f, 12.0f);
                    g.setColour (c.text2); g.drawText (txt, r.withTrimmedLeft (r.getWidth() - 60), Justification::centredRight, true);
                }
                else
                {
                    g.setColour (c.bg3); g.fillRoundedRectangle (it.minusR.getUnion (it.plusR).toFloat(), 5.0f);
                    for (auto* b : { &it.minusR, &it.plusR }) { g.setColour (c.bg3); g.fillRoundedRectangle (b->toFloat(), 4.0f); }
                    g.setColour (c.text2);
                    g.drawText (u8 ("\xe2\x88\x92"), it.minusR, Justification::centred); g.drawText ("+", it.plusR, Justification::centred);
                    g.setColour (c.text); g.drawText (txt, it.valueR, Justification::centred, true);
                }
                break;
            }
            case Item::row:
                g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (it.text, r, Justification::centredLeft, true);
                g.setColour (c.text2); g.drawText (it.value, r, Justification::centredRight, true);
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
    uint64 lastSig = 0;
    int hoverItem = -1;

    // everything paintItem draws from (texts, values, states, places)
    uint64 shownSignature() const
    {
        RedrawGate g;
        g.add (getWidth()).add (getHeight()).add (scroll).add ((int) items.size());
        for (auto& it : items)
        {
            g.add ((int) it.type).add (it.r.getX()).add (it.r.getY()).add (it.r.getWidth()).add (it.r.getHeight())
             .add (it.text).add (it.value).add (it.enabled).add ((double) it.amount).add ((int) it.colour.getARGB()).add (it.action);
            if (it.get) g.add (it.get());
            if (it.textOf) g.add (it.textOf());
            for (auto& c : it.chipList) g.add (c.label).add (c.on && c.on());
        }
        return g.peekKey();
    }

    // the row under the mouse is lit: drawn again when the mouse moves to another one
    void mouseMove (const MouseEvent& e) override
    {
        const auto pos = e.getPosition().translated (0, scroll);
        int h = -1;
        for (int i = 0; i < (int) items.size(); ++i) if (items[(size_t) i].r.contains (pos)) { h = i; break; }
        if (h != hoverItem) { hoverItem = h; repaint(); }
    }
    void mouseExit (const MouseEvent&) override { hoverItem = -1; }
    void timerCallback() override
    {
        if (! isShowing()) return;
        PerfLog::Activity act ("Smart Inspector timer");
        // repainted when what it shows may have changed (selection, plug-ins, values, the playhead's clip)
        auto& sel = project.getSelection();
        String k; k << (int) sel.getNumObjectsSelected() << (project.selectedTrack != nullptr ? project.selectedTrack->itemID.toString() : String()) << (int) project.masterSelected;
        for (auto c : sel.getItemsOfType<te::Clip>()) k << c->itemID.toString();
        if (auto* t = project.selectedTrack.get())
            for (auto p : t->pluginList)
                k << p->getName() << (int) p->isEnabled();
        if (auto* t = project.selectedTrack.get()) if (auto* c = clipFor (*t)) k << c->itemID.toString() << c->getName();
        // (291) a clip shown: its rows (gain, fades, loudness ...) may change without a key change - laid out here and
        // drawn again only when what would be drawn changed (it was drawn 5 times a second while a clip was shown:
        // 15 paints a second with the window's own, 5.7 ms/s of paint() measured with uiperf)
        if (k != lastKey) { lastKey = k; if (dragCtl < 0) repaint(); }
        // (2026-12-23, found by tools/screencheck) with a track shown too: Mute, Solo, the fader ... moved in the track header or the mixer stayed
        // old here until something else redrew the panel
        else if (dragCtl < 0)
        {
            if (shownClip != nullptr) layout();
            if (const auto sig = shownSignature(); sig != lastSig) { lastSig = sig; repaint(); }
        }
        const int h = idealHeight();
        if (h != lastH) { lastH = h; if (onHeightChanged) onHeightChanged(); }
    }

public:
    // "Read tempo & key": read now (it takes a moment, on the clip's whole file; remembered)
    void readTempoKey (te::Clip* c)
    {
        auto* w = dynamic_cast<te::WaveAudioClip*> (c);
        if (w == nullptr) return;
        // (2026-12-26, ui-10: on the window's thread before)
        const auto f = w->getOriginalFile();
        auto done = [sp = SafePointer<SmartInspector> (this), f, &engine = project.engine]
        {
            keyCache()[f.getFullPathName()] = Warp::analyse (engine, f);       // (known now)
            if (sp != nullptr) sp->repaint();
        };
        if (Warp::Info known; Warp::known (f, known) || ! Tools::background()) { done(); return; }
        Tools::background() ("Listening to " + f.getFileName(), [f, &engine = project.engine] { Warp::analyse (engine, f); }, done);
    }
};
