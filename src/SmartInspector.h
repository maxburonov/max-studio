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
        if (dragPlugin != nullptr && dragMoved)
        {
            // where it lands: a line between the rows
            int ly = -1, lastBottom = -1;
            for (auto& it : items)
                if (it.type == Item::pluginRow)
                {
                    if (ly < 0 && dropY < it.r.getCentreY()) ly = it.r.getY() - 1;
                    lastBottom = it.r.getBottom() + 1;
                }
            if (ly < 0) ly = lastBottom;
            g.setColour (c.accent); g.fillRoundedRectangle (8.0f, (float) ly - 1.0f, (float) getWidth() - 16.0f, 2.5f, 1.2f);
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
                case Item::pluginRow:
                {
                    te::Plugin::Ptr pl = it.plugin;
                    if (pl == nullptr) return;
                    if (e.mods.isPopupMenu())
                    {
                        PopupMenu m;
                        m.addItem ("Open", [pl] { pl->showWindowExplicitly(); });
                        m.addItem (pl->isEnabled() ? "Bypass" : "Turn on", [this, pl] { toggle (*pl); });
                        m.addItem (u8 ("Replace\xe2\x80\xa6"), [this, pl] { if (onAction) onAction ("replacefx:" + pl->itemID.toString(), nullptr, this); });
                        m.addItem ("Remove", [this, pl] { project.getEdit().getUndoManager().beginNewTransaction ("Remove " + pl->getName()); pl->deleteFromParent(); repaint(); });
                        m.showMenuAsync (PopupMenu::Options().withMousePosition());
                        return;
                    }
                    if (it.toggle.contains (pos)) { toggle (*pl); return; }
                    // press: open on release, or drag it up / down the chain
                    dragPlugin = pl; dragFromY = pos.y; dragMoved = false;
                    return;
                }
                case Item::sendRow:
                {
                    auto* sp = dynamic_cast<te::AuxSendPlugin*> (it.plugin);
                    if (sp == nullptr) return;
                    if (e.mods.isPopupMenu()) { if (onAction) onAction ("sendmenu:" + sp->itemID.toString(), nullptr, this); return; }
                    if (it.toggle.contains (pos)) { toggle (*sp); return; }
                    project.getEdit().getUndoManager().beginNewTransaction ("Send level");
                    dragSend = sp; dragSendStart = sp->getGainDb();
                    return;
                }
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
                if (! e.mouseWasDraggedSinceMouseDown()) return;
                dragCtlBegun = true; askLabel = {};
                model.beginEdit (it.text);
            }
            if (it.slider)
            {
                // half a step a pixel at most (the bar is short: 56 px were 124 dB); Shift = fine
                const double px = jmin ((it.max - it.min) / (double) jmax (1, it.valueR.getWidth()), it.step > 0 ? it.step * 0.5 : 1.0e9);
                const double unit = e.mods.isShiftDown() ? it.step / 5.0 : it.step;
                double v = dragCtlStart + e.getDistanceFromDragStartX() * (e.mods.isShiftDown() ? px / 5.0 : px);
                if (unit > 0) v = std::round (v / unit) * unit;
                it.set (jlimit (it.min, it.max, v));
            }
            else
            {
                // up / right = more; Shift = fine
                const double steps = std::round ((e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / (e.mods.isShiftDown() ? 12.0 : 4.0));
                it.set (jlimit (it.min, it.max, dragCtlStart + steps * it.step));
            }
            repaint();
            return;
        }
        if (dragSend != nullptr)
        {
            const float db = jlimit (-60.0f, 6.0f, dragSendStart + (float) e.getDistanceFromDragStartX() * (e.mods.isShiftDown() ? 0.05f : 0.25f));
            dragSend->setGainDb (db);
            repaint();
            return;
        }
        if (dragPlugin != nullptr)
        {
            if (std::abs (e.getPosition().y + scroll - dragFromY) > 5) dragMoved = true;
            if (dragMoved) { setMouseCursor (MouseCursor::DraggingHandCursor); dropY = e.getPosition().y + scroll; repaint(); }
            return;
        }
        if (dragParam == nullptr) return;
        dragParam->setNormalisedParameter (jlimit (0.0f, 1.0f, dragStart - (float) e.getDistanceFromDragStartY() / 150.0f), sendNotification);
        repaint();
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (dragParam != nullptr) dragParam->parameterChangeGestureEnd();
        dragParam = nullptr; dragParamOwner = nullptr; dragCtl = -1; dragSend = nullptr;
        if (askLabel.isNotEmpty())
        {
            const auto label = askLabel; askLabel = {};
            Timer::callAfterDelay (MouseEvent::getDoubleClickTimeout(), [sp = SafePointer<SmartInspector> (this), label, n = ++askToken]
            { if (sp != nullptr && sp->askToken == n) sp->askRow (label); });
        }
        if (dragPlugin != nullptr)
        {
            auto pl = dragPlugin; dragPlugin = nullptr;
            setMouseCursor (MouseCursor::NormalCursor);
            if (! dragMoved) { pl->showWindowExplicitly(); return; }
            movePluginTo (*pl, e.getPosition().y + scroll);
            repaint();
        }
    }
public:
    // (tests) the centre of the i-th chain row (content y)
    int chainRowY (int i) { layout(); for (auto& it : items) if (it.type == Item::pluginRow && i-- == 0) return it.r.getCentreY(); return -1; }
    // a plug-in dropped at y: it goes before the row there (after the last one below the list)
    void movePluginTo (te::Plugin& pl, int y)
    {
        auto* list = pl.getOwnerList();
        if (list == nullptr) return;
        te::Plugin* before = nullptr; te::Plugin* last = nullptr;
        for (auto& it : items)
            if (it.type == Item::pluginRow && it.plugin != nullptr)
            {
                if (y < it.r.getCentreY()) { before = it.plugin; break; }
                last = it.plugin;
            }
        if (before == &pl || (before == nullptr && last == &pl)) return;
        te::Plugin::Ptr keep (&pl);
        project.getEdit().getUndoManager().beginNewTransaction ("Move " + pl.getName());
        pl.removeFromParent();
        // before the row it was dropped on, or right after the last row (where that plug-in sits in the list)
        int index = before != nullptr ? list->indexOf (before) : (last != nullptr ? list->indexOf (last) + 1 : -1);
        list->insertPlugin (keep, index, nullptr);
    }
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
        for (auto& it : items)
            if (it.type == Item::sendRow && it.r.contains (pos) && ! it.toggle.contains (pos))
                if (auto* sp = dynamic_cast<te::AuxSendPlugin*> (it.plugin))
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Send level");
                    sp->setGainDb (0.0f); repaint(); return;
                }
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

    // the project is about to close: nothing of it may stay held here (the controls hold its tracks and clips)
    void releaseEdit() { items.clear(); shownClip = nullptr; dragPlugin = nullptr; dragParam = nullptr; dragParamOwner = nullptr; dragSend = nullptr; dragCtl = -1; model.releaseEdit(); lastKey.clear(); }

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
        enum Type { header, section, row, meter, pluginRow, addfx, button, link, note, sub, chips, ctl, sendRow } type;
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
        te::Plugin* plugin = nullptr;
        te::AutomatableParameter* param = nullptr;
        Rectangle<int> knob, toggle;
        String action;
        float amount = 0;      // meter
    };
    std::vector<Item> items;
    int contentH = 0, scroll = 0;
    RegionInspector model { project };          // the clip / track rows (not shown itself)
    int dragCtl = -1; double dragCtlStart = 0;  // a value being dragged (index into items)
    // (review A3) what the mouse holds is kept alive with its plug-in: Undo by key or a remote surface can delete it meanwhile
    te::Plugin::Ptr dragParamOwner;
    te::AutomatableParameter::Ptr dragParam;
    float dragStart = 0;
    te::Clip::Ptr shownClip;
    te::Plugin::Ptr dragPlugin;                 // a chain row being dragged (or pressed: opens on release)
    ReferenceCountedObjectPtr<te::AuxSendPlugin> dragSend;      // a send's level being dragged
    float dragSendStart = 0.0f;
    int dragFromY = 0, dropY = 0;
    bool dragMoved = false;

    // (2026-12-26, mixer-24) a value typed: the row is looked up again by its name when the box is closed, and only while the same
    // clips / track are selected
    bool dragCtlBegun = false;
    String askLabel; int askToken = 0;
    String selectionKey() const
    {
        String k; k << String::toHexString ((pointer_sized_int) project.getEditPtr()) << (project.masterSelected ? "M" : "");
        if (project.selectedTrack != nullptr) k << project.selectedTrack->itemID.toString();
        if (project.getEditPtr() != nullptr) for (auto c : project.getSelection().getItemsOfType<te::Clip>()) k << "," << c->itemID.toString();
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

    void toggle (te::Plugin& pl)
    {
        project.getEdit().getUndoManager().beginNewTransaction ((pl.isEnabled() ? "Bypass " : "Turn on ") + pl.getName());
        pl.setEnabled (! pl.isEnabled());
        repaint();
    }

    // what shows in the chain: effects (not the fader / meter / instrument)
    static bool inChain (te::Plugin& p)
    {
        return dynamic_cast<te::VolumeAndPanPlugin*> (&p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (&p) == nullptr && ! p.isSynth()
            && dynamic_cast<te::AuxSendPlugin*> (&p) == nullptr;      // the sends have their own section (277)
    }
    // the colour stripe: what the plug-in does, read from its name / type (cyan clean-up, violet pitch, blue EQ / tone,
    // red dynamics, teal space, pink colour)
    static Colour categoryColour (te::Plugin& p)
    {
        const auto n = (p.getName() + " " + p.getPluginType()).toLowerCase();
        auto has = [&] (std::initializer_list<const char*> w) { for (auto* x : w) if (n.contains (x)) return true; return false; };
        if (has ({ "ess", "sibil", "soothe", "breath", "denois", "clean", "gate", "rx " })) return Colour (0xff00b8d4);
        if (has ({ "pitch", "tune", "melodyne", "harmon", "doubler" })) return Colour (0xff7c3aed);
        if (has ({ "verb", "delay", "echo", "space", "room", "hall", "plate", "aux send", "send" })) return Colour (0xff00bfa5);
        if (has ({ "comp", "la-2a", "1176", "limit", "l1", "l2", "level", "leveler", "supercharger", "dyn", "vca", "opto", "maxcomp" })) return Colour (0xffff3d2e);
        if (has ({ "eq", "pultec", "curves", "air", "bodylift", "tone", "filter", "shelf" })) return Colour (0xff1f6bff);
        return Colour (0xffe0249f);
    }

    static te::AutomatableParameter* mainParam (te::Plugin& p)
    {
        for (auto* id : { "maxCut", "wet", "amount", "mix", "threshold", "outputGain" })
            if (auto ap = p.getAutomatableParameterByID (id)) return ap.get();
        return nullptr;
    }
    // the heading says "vocal" only for a track named as one (a Kick with Max Breath on it was a "VOCAL CHAIN")
    static bool isVocalName (te::Track& t)
    {
        const auto n = t.getName().toLowerCase();
        return n.contains ("vox") || n.contains ("vocal") || n.contains ("vokal") || n.contains ("voc ") || n.startsWith ("vc") || n.contains (" vc");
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
        if (project.getEditPtr() == nullptr) { contentH = 0; return; }
        auto& e = project.getEdit();
        auto& sel = project.getSelection();
        te::Clip* clip = nullptr;
        int numClips = 0;
        for (auto c : sel.getItemsOfType<te::Clip>()) { if (clip == nullptr) clip = c; ++numClips; }
        te::Track* tr = clip != nullptr ? clip->getTrack() : project.selectedTrack.get();
        if (project.masterSelected && clip == nullptr) tr = nullptr;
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

        //======================================================================== a clip
        if (clip != nullptr)
        {
            takeRows (model.clipRowsNow (false));
            takeRows (model.clipRowsNow (true));
            auto* w = dynamic_cast<te::WaveAudioClip*> (clip);
            auto* mc = dynamic_cast<te::MidiClip*> (clip);
            {
                Item h; h.type = Item::header;
                h.text = numClips > 1 ? String (numClips) + " clips" : clip->getName();
                h.colour = TrackHelpers::clipColour (*clip);
                h.value = mc != nullptr ? "MIDI clip" : "Audio clip";
                add (h, 24);
                auto pos = clip->getPosition();
                auto fmt = [] (double sec) { return String ((int) (sec / 60.0)) + ":" + String (std::fmod (sec, 60.0), 1).paddedLeft ('0', 4); };
                Item sb; sb.type = Item::sub;
                sb.text = (tr != nullptr ? tr->getName() + u8 (" \xc2\xb7 ") : String()) + fmt (pos.getStart().inSeconds()) + u8 (" \xe2\x80\x93 ") + fmt (pos.getEnd().inSeconds())
                          + u8 (" \xc2\xb7 ") + String (pos.getLength().inSeconds(), 1) + " s" + (numClips > 1 ? u8 ("  \xc2\xb7  changes go to all") : String());
                add (sb, 18);
            }
            {
                std::vector<Item::Chip> cl;
                for (auto [k, nm] : { std::pair<const char*, const char*> { "Mute", "Mute" }, { "Loop", "Loop" }, { "Reverse", "Reverse" } })
                    if (auto c = chipFor (k, nm, P().accent)) cl.push_back (*c);
                chips (cl);
            }
            if (w != nullptr)
            {
                section ("SOUND");
                ctl ("Gain", {}, true); ctl ("Transpose"); ctl ("Fine Tune", "Fine tune"); ctl ("Channels");
                section ("TIME");
                ctl ("Follow"); ctl ("Quantize"); ctl ("Q-Strength", {}, true); ctl ("Delay"); ctl ("Fade In", "Fade in"); ctl ("Curve", "Fade in curve"); ctl ("Fade Out", "Fade out"); ctl ("Curve 2", "Fade out curve");
            }
            else
            {
                section ("NOTES");
                ctl ("Quantize"); ctl ("Q-Strength", {}, true); ctl ("Transpose"); ctl ("Velocity"); ctl ("Delay");
            }
            // anything the model has that is not placed above (nothing is lost)
            bool more = false;
            for (auto& k : rowOrder)
                if (! used.contains (k) && k != "Source" && rowsByLabel[k].kind != RegionInspector::Kind::toggle && rowsByLabel[k].enabled)
                { if (! more) { section ("MORE"); more = true; } ctl (k); }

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
        //======================================================================== a track (or the master)
        else if (tr != nullptr || project.masterSelected)
        {
            takeRows (model.trackRowsNow());
            {
                Item h; h.type = Item::header;
                if (tr != nullptr)
                {
                    h.text = tr->getName(); h.colour = TrackHelpers::colourOf (*tr);
                    h.value = tr->state.hasProperty ("maxAutoFx") ? "Auto FX bus" : tr->isFolderTrack() ? "Bus" : isVocal (*tr) ? "Vocal track"
                            : TrackHelpers::isInstrumentTrack (*tr) ? "Instrument track" : "Audio track";
                }
                else { h.text = "Master"; h.colour = Colour (0xff5b6b7f); h.value = "Output"; }
                add (h, 24);
                if (auto* ct = dynamic_cast<te::ClipTrack*> (tr))
                {
                    Item sb; sb.type = Item::sub;
                    sb.text = String (ct->getClips().size()) + " clip" + (ct->getClips().size() == 1 ? "" : "s");
                    if (auto* at = dynamic_cast<te::AudioTrack*> (tr)) for (auto* d : inputsOf (e, *at)) { sb.text << u8 (" \xc2\xb7 input: ") << d->getName(); break; }
                    add (sb, 18);
                }
            }
            // M / S / R / phase / automation
            {
                std::vector<Item::Chip> cl;
                if (auto c = chipFor ("Mute", "M", P().mute)) cl.push_back (*c);
                if (auto c = chipFor ("Solo", "S", P().solo)) cl.push_back (*c);
                if (auto* at = dynamic_cast<te::AudioTrack*> (tr))
                {
                    te::Track::Ptr keep (at);
                    cl.push_back ({ "R", [this, keep] { auto* a = dynamic_cast<te::AudioTrack*> (keep.get()); return a != nullptr && armed (project.getEdit(), *a); },
                                    [this, keep] { if (auto* a = dynamic_cast<te::AudioTrack*> (keep.get()); a != nullptr && ! RecSafe::intercept (*a)) { FaderPortDriver::toggleArm (project.getEdit(), *a); project.armLike (*a); } }, P().rec });
                }
                if (auto c = chipFor ("Phase", u8 ("\xc3\x98"), P().accent)) cl.push_back (*c);
                if (auto c = chipFor ("Automation", "Auto", P().accent)) cl.push_back (*c);
                chips (cl);
            }
        }
        else
        {
            Item h; h.type = Item::header;
            h.text = project.getFile().existsAsFile() ? project.getFile().getFileNameWithoutExtension() : String ("Project"); h.colour = P().accent; h.value = "Project";
            add (h, 26);
        }

        // the chain (the track's or the master's) - design/inspector_chain_A.png (user 2026-11-09 19:32): one thin row
        // per plug-in, a colour stripe for what it does, drag to reorder, the power button; it stays when a clip of the
        // track is selected (19:38: only the top part changes), placed after the clip's own settings
        auto chainOf = [&] (te::Track* t) -> te::PluginList* { return t != nullptr ? &t->pluginList : project.masterSelected ? &e.getMasterPluginList() : nullptr; };
        auto addChain = [&]
        {
            te::PluginList* list = chainOf (tr);
            if (list == nullptr) return;
            int total = 0, off = 0;
            for (auto p : *list) if (inChain (*p)) { ++total; if (! p->isEnabled()) ++off; }
            section ((tr != nullptr && isVocalName (*tr) ? "VOCAL CHAIN" : tr != nullptr && tr->isFolderTrack() ? "BUS FX" : "CHAIN")
                     + String (total > 0 ? "|" + String (total) + (off > 0 ? u8 (" \xc2\xb7 ") + String (off) + " off" : String()) : String()));
            for (auto p : *list)
            {
                if (! inChain (*p)) continue;
                Item it; it.type = Item::pluginRow; it.plugin = p; it.text = p->getName(); it.colour = categoryColour (*p);
                add (it, 24);
                auto& b = items.back();
                b.toggle = { b.r.getRight() - 24, b.r.getY() + 3, 18, 18 };
                y += 2;
            }
            Item a; a.type = Item::link; a.text = "+  Add plug-in"; a.action = "addfx"; add (a, 22);
        };
        // (user 2026-11-12 23:54) the plug-ins and sends live in the strip's slots under the inspector (as on the mixer);
        // the inspector's own chain / sends cards showed them a second time -> not shown here any more
        constexpr bool chainCards = false;
        if (chainCards && clip == nullptr) addChain();

        // the sends (277, the user: "where are the track's sends?" - design/inspector_chain_A.png): one row per send -
        // stripe, bus letter and name, a level bar, the level, power; drag sideways = level (Shift: fine), double-click
        // = 0 dB, right-click = pre / post-fader, remove; "+ Add send": a bus, another track, or a new reverb / delay bus
        if (chainCards && clip == nullptr && tr != nullptr && ! tr->isFolderTrack() && dynamic_cast<te::AudioTrack*> (tr) != nullptr)
        {
            int n = 0;
            for (auto p : tr->pluginList) if (dynamic_cast<te::AuxSendPlugin*> (p) != nullptr) ++n;
            section ("SENDS" + String (n > 0 ? "|" + String (n) : String()));
            for (auto p : tr->pluginList)
                if (auto* sp = dynamic_cast<te::AuxSendPlugin*> (p))
                {
                    Item it; it.type = Item::sendRow; it.plugin = sp;
                    it.text = String::charToString ((juce_wchar) ('A' + jlimit (0, 25, sp->getBusNumber()))) + "  " + sendTargetName (e, sp->getBusNumber());
                    it.value = ChannelStrip::sendIsPreFader (*sp) ? "PRE" : String();
                    it.colour = Colour (0xff14b8a6);
                    add (it, 24);
                    auto& b = items.back();
                    b.toggle = { b.r.getRight() - 24, b.r.getY() + 3, 18, 18 };
                    y += 2;
                }
            Item a; a.type = Item::link; a.text = "+  Add send"; a.action = "addsend"; add (a, 22);
        }

        // the track's own settings
        if (clip == nullptr && (tr != nullptr || project.masterSelected))
        {
            section (tr != nullptr ? "TRACK" : "MASTER");
            ctl ("Volume", {}, true); ctl ("Pan", {}, true);
            if (tr != nullptr) ctl ("Group");
            if (auto* at = dynamic_cast<te::AudioTrack*> (tr))
            {
                auto ins = inputsOf (e, *at);
                if (! ins.isEmpty())
                {
                    Item it; it.type = Item::ctl; it.text = "Input monitoring"; it.kind = RegionInspector::Kind::choice;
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
            for (auto& k : rowOrder)
                if (! used.contains (k) && rowsByLabel[k].kind != RegionInspector::Kind::toggle && ! rowsByLabel[k].enabled && k != "Sends" && k != "Plug-ins" && k != "Clips")
                    row (k, rowsByLabel[k].text ? rowsByLabel[k].text() : String());
        }

        // the project (nothing selected, the master, or a track)
        if (clip == nullptr)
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

        if (chainCards && clip != nullptr) addChain();

        // what to do with it
        if (tr != nullptr || clip != nullptr)
        {
            section ("DO");
            std::vector<std::pair<String, String>> b;
            const bool audio = dynamic_cast<te::WaveAudioClip*> (clip) != nullptr;
            if (clip == nullptr && tr != nullptr && tr->state.hasProperty ("maxAutoFx")) b.push_back ({ "openautofx", u8 ("Open Auto FX\xe2\x80\xa6") });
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
            else if (tr != nullptr && dynamic_cast<te::AudioTrack*> (tr) != nullptr)
            {
                b.push_back ({ "freeze", "Freeze" });
                b.push_back ({ "bouncetrack", "Bounce Track" });
                b.push_back ({ "loadtemplate", u8 ("From Template\xe2\x80\xa6") });
                b.push_back ({ "template", u8 ("Save as Template\xe2\x80\xa6") });
            }
            if (clip != nullptr) b.push_back ({ "props", u8 ("Clip Properties\xe2\x80\xa6") });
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
                if (it.text.containsChar ('|')) g.drawText (it.text.fromFirstOccurrenceOf ("|", false, false), r, Justification::centredRight, true);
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
            case Item::pluginRow:
            {
                // design/inspector_chain_A.png: stripe | grip | name | power
                const bool on = it.plugin != nullptr && it.plugin->isEnabled();
                const bool hot = isMouseOver() && r.contains (getMouseXYRelative().translated (0, scroll));
                const bool dragged = dragPlugin != nullptr && it.plugin == dragPlugin.get();
                auto rf = r.toFloat();
                g.setColour (dragged ? c.bg3 : hot ? c.bg2.brighter (0.06f) : c.bg2); g.fillRoundedRectangle (rf, 5.0f);
                {
                    Graphics::ScopedSaveState s (g);
                    Path clip; clip.addRoundedRectangle (rf, 5.0f); g.reduceClipRegion (clip);
                    g.setColour (on ? it.colour : it.colour.withAlpha (0.35f)); g.fillRect (rf.withWidth (4.0f));
                }
                // the grip (two dotted columns)
                g.setColour (c.text3.withAlpha (0.6f));
                for (int col = 0; col < 2; ++col) for (int k = 0; k < 3; ++k) g.fillEllipse ((float) r.getX() + 10.0f + col * 4.0f, (float) r.getCentreY() - 5.0f + k * 4.0f, 1.8f, 1.8f);
                g.setColour (on ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                auto nr = r.withTrimmedLeft (24).withTrimmedRight (30);
                g.drawText (it.text, nr, Justification::centredLeft, true);
                if (! on)
                {
                    const float tw = jmin ((float) nr.getWidth(), GlyphArrangement::getStringWidth (g.getCurrentFont(), it.text));
                    g.fillRect ((float) nr.getX(), (float) r.getCentreY(), tw, 1.0f);
                }
                // the power button
                auto pb = it.toggle.toFloat().reduced (2.0f);
                const auto pc = on ? Colour (0xff00c853) : c.text3;
                Path arc; arc.addCentredArc (pb.getCentreX(), pb.getCentreY(), pb.getWidth() * 0.42f, pb.getHeight() * 0.42f, 0.0f, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
                g.setColour (pc); g.strokePath (arc, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
                g.drawLine (pb.getCentreX(), pb.getY() + 1.0f, pb.getCentreX(), pb.getCentreY() - 0.5f, 1.8f);
                break;
            }
            case Item::sendRow:
            {
                // stripe | letter · bus | (PRE) | level bar + dB | power
                auto* sp = dynamic_cast<te::AuxSendPlugin*> (it.plugin);
                const bool on = sp != nullptr && sp->isEnabled();
                const bool hot = isMouseOver() && r.contains (getMouseXYRelative().translated (0, scroll));
                auto rf = r.toFloat();
                g.setColour (hot || dragSend == sp ? c.bg2.brighter (0.06f) : c.bg2); g.fillRoundedRectangle (rf, 5.0f);
                {
                    Graphics::ScopedSaveState ss (g);
                    Path clip; clip.addRoundedRectangle (rf, 5.0f); g.reduceClipRegion (clip);
                    g.setColour (on ? it.colour : it.colour.withAlpha (0.35f)); g.fillRect (rf.withWidth (4.0f));
                }
                const float db = sp != nullptr ? sp->getGainDb() : -60.0f;
                auto inner = r.withTrimmedLeft (12).withTrimmedRight (30);
                auto valR = inner.removeFromRight (48);
                const int bw = jmin (40, inner.getWidth() / 4);
                auto barR = inner.removeFromRight (bw).withSizeKeepingCentre (bw, 4).toFloat();
                inner.removeFromRight (6);
                if (it.value.isNotEmpty())
                {
                    auto pr = inner.removeFromRight (30).withSizeKeepingCentre (28, 14).toFloat();
                    g.setColour (c.accent.withAlpha (0.22f)); g.fillRoundedRectangle (pr, 3.0f);
                    g.setColour (c.accent); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                    g.drawText (it.value, pr, Justification::centred, false);
                    inner.removeFromRight (4);
                }
                g.setColour (on ? c.text : c.text3); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (it.text, inner, Justification::centredLeft, true);
                // the level bar: -60 .. +6 dB, the 0 dB mark
                g.setColour (Colour (0xff111111)); g.fillRoundedRectangle (barR, 2.0f);
                const float t = jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
                g.setColour (on ? it.colour : c.text3); g.fillRoundedRectangle (barR.withWidth (barR.getWidth() * t), 2.0f);
                g.setColour (c.text3.withAlpha (0.8f)); g.fillRect (barR.getX() + barR.getWidth() * (60.0f / 66.0f), barR.getY() - 2.0f, 1.0f, barR.getHeight() + 4.0f);
                g.setColour (on ? c.text2 : c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (db <= -59.9f ? String (u8 ("-\xe2\x88\x9e")) : String (db, 1) + " dB", valR, Justification::centredRight, false);
                auto pb = it.toggle.toFloat().reduced (2.0f);
                const auto pc = on ? Colour (0xff00c853) : c.text3;
                Path arc; arc.addCentredArc (pb.getCentreX(), pb.getCentreY(), pb.getWidth() * 0.42f, pb.getHeight() * 0.42f, 0.0f, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
                g.setColour (pc); g.strokePath (arc, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
                g.drawLine (pb.getCentreX(), pb.getY() + 1.0f, pb.getCentreX(), pb.getCentreY() - 0.5f, 1.8f);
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
            if (it.plugin != nullptr)
            {
                g.add (it.plugin->isEnabled());
                if (auto* m = mainParam (*it.plugin)) g.add ((double) m->getCurrentValue());
                if (auto* sp = dynamic_cast<te::AuxSendPlugin*> (it.plugin)) g.add ((double) sp->getGainDb());
            }
            if (it.param != nullptr) g.add ((double) it.param->getCurrentValue());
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
            {
                k << p->getName() << (int) p->isEnabled(); if (auto* m = mainParam (*p)) k << m->getCurrentValue();
                if (auto* sp = dynamic_cast<te::AuxSendPlugin*> (p)) k << sp->getGainDb() << sp->getBusNumber() << (int) ChannelStrip::sendIsPreFader (*sp);
            }
        if (auto* t = project.selectedTrack.get()) if (auto* c = clipFor (*t)) k << c->itemID.toString() << c->getName();
        // (291) a clip shown: its rows (gain, fades, loudness ...) may change without a key change - laid out here and
        // drawn again only when what would be drawn changed (it was drawn 5 times a second while a clip was shown:
        // 15 paints a second with the window's own, 5.7 ms/s of paint() measured with uiperf)
        if (k != lastKey) { lastKey = k; if (dragCtl < 0) repaint(); }
        // (2026-12-23, found by tools/screencheck) with a track shown too: Mute, Solo, the fader ... moved in the track header or the mixer stayed
        // old here until something else redrew the panel
        else if (dragCtl < 0 && dragPlugin == nullptr)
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
