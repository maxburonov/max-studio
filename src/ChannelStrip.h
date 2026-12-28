#pragma once
#include "MouseActions.h"
#include "Project.h"
#include "Reference.h"
#include "TrackIcons.h"
#include "Routing.h"

// the name a send shows: the track that receives the bus (its return), else the bus's own name, else "Bus N"
inline juce::String sendTargetName (tracktion::Edit& edit, int bus)
{
    for (auto t : tracktion::getAudioTracks (edit))
        for (auto* p : t->pluginList)
            if (auto r = dynamic_cast<tracktion::AuxReturnPlugin*> (p))
                if (r->busNumber.get() == bus) return t->getName();
    auto n = edit.getAuxBusName (bus);
    return n.isNotEmpty() ? n : juce::String ("Bus " + juce::String (bus + 1));
}

//==============================================================================
// Smooth peak meter (fast attack, smooth release, 1.5 s peak hold)
class LevelMeter : public Component, private Timer
{
public:
    LevelMeter() { startTimerHz (30); }
    static inline float debugDb = -100.0f;      // (tests, uiperf) every meter shows a moving level around this
    ~LevelMeter() override { detach(); }

    void attach (te::LevelMeasurer* m)
    {
        detach();
        measurer = m;
        if (measurer != nullptr) measurer->addClient (*client);
    }

    void detach()
    {
        if (measurer != nullptr) measurer->removeClient (*client);
        measurer = nullptr;
    }

    // the measurer may be gone (a deleted track, a playback context freed by a render): drop it without touching
    // it. It may also still be alive (then it still holds our client and writes to it, and clears it when its graph
    // is rebuilt — the crash after Stem Splitter added tracks): so the client is left behind, never freed (a few
    // hundred bytes), and a new one is used from now on.
    void forget()
    {
        if (measurer != nullptr) { (void) client.release(); client = std::make_unique<te::LevelMeasurer::Client>(); }
        measurer = nullptr;
    }
    te::LevelMeasurer* current() const { return measurer; }

    bool showScale = false;
    bool master = false;             // falls at the master rate (Settings > Mixing > Meters)
    String tag;                      // (302) "RMS" when the track meter reads RMS
    std::function<void()> onRightClick;
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) onRightClick();
    }
    float scaleW = 20.0f;
    bool fullScale = false;          // -inf … -60 ticks, compact-strip style

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        if (showScale)
        {
            auto sc = r.removeFromLeft (scaleW);
            g.setColour (P().text3);
            g.setFont (FontOptions (UI::fs (fullScale ? 8.0f : 8.5f)));
            static const int ticksFull[] = { 0, -6, -12, -18, -24, -30, -36, -42, -48, -54 };
            static const int ticksShort[] = { 0, -3, -6, -12, -18, -24, -40 };
            if (fullScale)
            {
                // plain numbers, never closer than their own height (the low ones ran into each other), the first one whole
                float lastY = -100.0f;
                for (auto db : ticksFull)
                {
                    const float y = jmax (6.0f, dbToY ((float) db, r));
                    if (y - lastY < 11.0f) continue;
                    lastY = y;
                    g.drawText (String (-db), sc.withTrimmedRight (3.0f).withY (y - 5).withHeight (10), Justification::centredRight, false);
                }
            }
            else
            for (auto db : ticksShort)
            {
                auto y = dbToY ((float) db, r);
                g.drawText (String (db), sc.withY (y - 5).withHeight (10), Justification::centredRight);
            }
        }

        auto w = (r.getWidth() - 2.0f) / 2.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto bar = Rectangle<float> (r.getX() + ch * (w + 2.0f), r.getY(), w, r.getHeight());
            g.setColour (P().bg0.darker (0.4f));
            g.fillRoundedRectangle (bar, 2.0f);

            auto y = dbToY (level[ch], bar);
            auto filled = bar.withTop (y);
            ColourGradient grad (UI::vivid (Colour (0xffff5a5f)), 0, bar.getY(), UI::vivid (Colour (0xff2fbf71)), 0, bar.getBottom(), false);
            grad.addColour (0.12, UI::vivid (Colour (0xffff7a2e)));
            grad.addColour (0.3, UI::vivid (Colour (0xff3ddc84)));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (filled, 2.0f);
            if (ch == 1 && tag.isNotEmpty())
            {
                g.setColour (Colours::white.withAlpha (0.55f)); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText (tag, Rectangle<float> (r.getX(), r.getBottom() - 11, r.getWidth(), 10), Justification::centred);
            }

            auto py = dbToY (peak[ch], bar);
            g.setColour (peak[ch] > -0.1f ? P().red : Colours::white.withAlpha (0.85f));
            g.fillRect (bar.getX(), py, bar.getWidth(), 2.0f);
        }
    }

    float getPeakDb() const     { return jmax (peakHoldDb[0], peakHoldDb[1]); }
    float getPeakDb (int ch) const { return peakHoldDb[ch == 1 ? 1 : 0]; }      // (2026-12-26, mixer-30)
    float getLevelDb() const    { return jmax (level[0], level[1]); }
    void resetPeak()            { peakHoldDb[0] = peakHoldDb[1] = -100.0f; }

    static float dbToY (float db, Rectangle<float> r)
    {
        // non-linear scale like a console (0 dB near the top)
        if (db <= -60.0f) return r.getBottom();
        auto norm = jlimit (0.0f, 1.0f, std::pow (Decibels::decibelsToGain (db), 0.3f));
        return r.getBottom() - norm * r.getHeight();
    }

private:
    te::LevelMeasurer* measurer = nullptr;
    std::unique_ptr<te::LevelMeasurer::Client> client = std::make_unique<te::LevelMeasurer::Client>();
    float level[2] = { -100, -100 }, peak[2] = { -100, -100 };
    float peakHoldDb[2] = { -100, -100 };
    bool wasStill = false;
    double peakTime[2] = { 0, 0 };
    double lastTick = 0.0;

    void timerCallback() override
    {
        auto now = Time::getMillisecondCounterHiRes();
        const float dt = lastTick > 0.0 ? (float) jlimit (0.0, 0.25, (now - lastTick) / 1000.0) : 1.0f / 30.0f;
        lastTick = now;
        const int fi = jlimit (0, 6, (master ? MeterPrefs::masterFall : MeterPrefs::trackFall).load());
        const float fallDb = MeterPrefs::fallRates[fi] * dt;
        for (int ch = 0; ch < 2; ++ch)
        {
            float db = -100.0f;
            if (measurer != nullptr) db = client->getAndClearAudioLevel (ch).dB;
            if (debugDb > -100.0f) db = debugDb - 9.0f * (float) std::abs (std::sin (now * 0.003 + ch + (double) (pointer_sized_int) this * 1.0e-3));   // (tests: a moving level)
            // ballistics
            // (Settings > Mixing > Meters: fall-off speed and peak hold)
            const double hold[] = { 0.0, 1000.0, 1500.0, 3000.0, 1.0e12 };
            const auto holdMs = hold[jlimit (0, 4, MeterPrefs::holdIndex.load())];
            if (db > level[ch]) level[ch] = db;
            else                level[ch] = jmax (-100.0f, level[ch] - fallDb);

            peakHoldDb[ch] = jmax (peakHoldDb[ch], db);          // (2026-12-26, ui-7: the highest since the reset, not the last one that passed the falling line)
            if (db >= peak[ch]) { peak[ch] = db; peakTime[ch] = now; }
            else if (now - peakTime[ch] > holdMs) peak[ch] = jmax (-100.0f, peak[ch] - 3.0f);
        }
        // only redraw what is on screen and actually moving (a silent or hidden meter costs nothing)
        bool still = level[0] <= -99.0f && level[1] <= -99.0f && peak[0] <= -99.0f && peak[1] <= -99.0f;
        if (! isShowing() || (still && wasStill)) return;
        wasStill = still;
        repaint();
    }
};

//==============================================================================
// A rotary knob bound to an AutomatableParameter
class ParamKnob : public MouseActions::TableSlider<Slider>, private te::AutomatableParameter::Listener
{
public:
    ParamKnob() : MouseActions::TableSlider<Slider> (RotaryHorizontalVerticalDrag, NoTextBox) {}
    ~ParamKnob() override { bind (nullptr); }
    std::function<void()> onRightClick;   // (user 2026-11-12 20:49) the pan knob's own menu (balance / stereo pan / dual pan, width)
    void mouseDown (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) { onRightClick(); return; }
        MouseActions::TableSlider<Slider>::mouseDown (e);
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() && onRightClick) return;
        MouseActions::TableSlider<Slider>::mouseUp (e);
    }

    bool isBound() const { return param != nullptr; }
    void bind (te::AutomatableParameter* p)
    {
        held.end();
        if (param != nullptr) param->removeListener (this);
        param = p;
        if (param == nullptr) return;
        param->addListener (this);
        auto r = param->getValueRange();
        setRange (r.getStart(), r.getEnd(), 0.0);
        setValue (param->getCurrentValue(), dontSendNotification);
        onValueChange = [this] { if (param) param->setParameter ((float) getValue(), sendNotification); };
        onDragStart = [this] { if (param) { param->getEdit().getUndoManager().beginNewTransaction (param->getParameterName()); held.begin (param.get()); } };
        onDragEnd = [this] { held.end(); };       // (2026-12-26, arrange-12)
        setDoubleClickReturnValue (true, param->getDefaultValue().value_or ((r.getStart() + r.getEnd()) * 0.5f));
        setPopupDisplayEnabled (true, false, nullptr);
        textFromValueFunction = [this] (double) { return param ? param->getCurrentValueAsString() : String(); };
    }

private:
    te::AutomatableParameter::Ptr param;
    TrackHelpers::HeldParam held;
    void curveHasChanged (te::AutomatableParameter&) override {}
    void currentValueChanged (te::AutomatableParameter&) override
    {
        if (param) setValue (param->getCurrentValue(), dontSendNotification);
    }
};

//==============================================================================
// Console fader: thin dark slot, grey cap with a centre line (mixer window)
struct ConsoleFaderLook : public MaxLookAndFeel      // (2026-12-26, design-10: the boxes' lists open in the look of every other menu)
{
    // small flat selectors for I/O, automation and group
    Font getComboBoxFont (ComboBox&) override { return Font (FontOptions (UI::fs (9.5f))); }
    void positionComboBoxText (ComboBox& box, Label& l) override
    {
        l.setBounds (3, 0, box.getWidth() - 14, box.getHeight());
        l.setFont (getComboBoxFont (box));
        l.setMinimumHorizontalScale (1.0f);          // (a long name ends in dots, its letters are not squeezed)
    }
    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        // a plain grey field and a small chevron
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (P().bg3.withMultipliedAlpha (0.8f).brighter (box.isMouseOver (true) ? 0.10f : 0.0f));
        g.fillRoundedRectangle (r, 4.0f);
        Path p; auto ax = (float) w - 8.0f, ay = h * 0.5f;
        p.startNewSubPath (ax - 2.5f, ay - 1.2f); p.lineTo (ax, ay + 1.3f); p.lineTo (ax + 2.5f, ay - 1.2f);
        g.setColour (Colours::white.withAlpha (0.5f)); g.strokePath (p, PathStrokeType (1.2f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    int getSliderThumbRadius (Slider&) override { return 15; }
    void drawLinearSlider (Graphics& g, int x, int y, int w, int h, float sliderPos, float, float,
                           Slider::SliderStyle, Slider& s) override
    {
        auto cx = x + w * 0.5f;
        g.setColour (Colour (0xff0d0d0d));
        g.fillRoundedRectangle (cx - 2.0f, (float) y, 4.0f, (float) h, 2.0f);
        
        auto cap = Rectangle<float> (cx - 12.0f, sliderPos - 17.0f, 24.0f, 34.0f);
        // Logic Pro 13 console fader: a Liquid Glass cap — the slot shows through it
        UI::glassCap (g, cap, UI::trackColourOf (s, P().accent), s.isMouseButtonDown());
    }
};

//==============================================================================
// Channel strip: inserts (unlimited, gaps allowed), sends, pan, fader, meter, M/S/R.
// Used as the narrow side strip, the master strip and in the full-screen mixer.
class ChannelStrip : public Component,
                     public TooltipClient,
                     public DragAndDropTarget,
                     private ChangeListener,
                     private te::ValueTreeAllEventListener,
                     private AsyncUpdater,
                     private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    enum class Style { master, mixer };

    // (2026-11-14, review DS10) what the mixer header used to print, now where it applies: the insert slots
    String getTooltip() override
    {
        const auto pos = getMouseXYRelative();
        for (auto& sl : slotRects)
            if (sl.area.contains (pos))
                return ! sl.more.empty() ? String ("More plugins than rows: click for the list")
                     : sl.plugin == nullptr ? String ("Click to insert a plugin")
                                            : String (CharPointer_UTF8 ("Click: open \xc2\xb7 drag to another track: a copy \xc2\xb7 right-click: more"));
        for (auto& sr : sendRects)
            if (sr.plugin != nullptr && sr.area.contains (pos))
                return sendKnobArea (sr.area).expanded (2).contains (pos) || pos.x > sr.area.getX() + sr.area.getWidth() * 0.55f
                         ? "Drag up / down: the level. Click: type it. Double-click: 0 dB. Shift + click: off / on"
                         : "Drag up / down: the level. Sideways to another track: a copy. Shift + click or the dot: off / on. Right-click: more";
        // (2026-12-26, mixer-44) the level box: its label lets no mouse through, so its own tooltip never came
        if ((dbLabel.isVisible() && dbLabel.getBounds().contains (pos)) || (cLevelLcd.contains (pos) && pos.x < cLevelLcd.getCentreX()))
            return "Click: type the level (+3 / --3 = change, -6 = set)";
        if (cLevelLcd.contains (pos)) return "The highest peak. Double-click: reset";
        if (cPanLcd.contains (pos)) return "Click: type the pan. Right-click: how it pans";
        if (isMaster && lufsBox.contains (pos)) return "Double-click: the big meters. Right-click: reset the measurement";
        return {};
    }

    ChannelStrip (Project& p, Style s) : project (p), style (s)
    {
        addAndMakeVisible (fader);
        fader.mousePlace = "fader"; pan.mousePlace = "pan";        // (307) the mouse table
        pan.onRightClick = [this] { showPanMenu (pan.getBounds()); };   // right-click / Ctrl-click on the knob: how it pans
        addAndMakeVisible (pan);
        addAndMakeVisible (meter);
        addAndMakeVisible (dbLabel);
        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        dbLabel.setJustificationType (Justification::centred);
        dbLabel.setFont (FontOptions (UI::fs (11.0f)));
        dbLabel.setInterceptsMouseClicks (false, false);      // a click on it = type the fader value (handled by the strip; its tooltip too)
        // (2026-12-26, mixer-1) the wheel scrolls the mixer, it never turns these (as in the arrange header)
        fader.setScrollWheelEnabled (false);
        pan.setScrollWheelEnabled (false);
        meter.showScale = (style == Style::master);

        for (auto* b : { &muteB, &soloB, &recB }) { addAndMakeVisible (b); b->setClickingTogglesState (false); }
        if (style == Style::master)
        {
            for (auto* b : { &monoB, &phaseB, &dimB, &streamB }) { addAndMakeVisible (b); }
            streamB.setTooltip ("Stream the master to phones / tablets on your network (listen, or a detailed analyzer) with a QR code");
            streamB.onClick = [] { if (onStream) onStream(); };
            monoB.setTooltip ("Listen in mono (the master output only; the render is not changed)");
            phaseB.setTooltip ("Listen with the right channel polarity-inverted (the side signal only)");
            dimB.setTooltip ("Dim: listen quieter (by how much: Settings > Audio & Performance)");
            monoB.onClick = [this] { setMonitorMode (monoB, 1); };
            phaseB.onClick = [this] { setMonitorMode (phaseB, 2); };
            dimB.onClick = [this] { setMonitorMode (dimB, 3); };
            muteB.setVisible (false); soloB.setVisible (false); recB.setVisible (false);
        }
        muteB.onColour = P().mute; soloB.onColour = P().solo; recB.onColour = P().rec;
        soloB.blinkWhenOn = true;
        muteB.onClick = [this] { if (auto t = track()) project.toggleMute (*t); refreshButtons(); };          // (2026-12-26, mixer-26: every selected track)
        soloB.onClick = [this] { if (auto t = track()) project.clickSolo (*t); refreshButtons(); repaint(); };
        recB.onClick  = [this] { if (auto t = track(); t != nullptr && ! RecSafe::intercept (*t)) { toggleArm(); project.armLike (*t); } refreshButtons(); repaint(); };
        muteB.setTooltip ("Mute"); soloB.setTooltip ("Solo"); recB.setTooltip ("Record-arm this track");

        // every strip (mixer, track inspector, master): one switch for all its effects
        addChildComponent (bypassAllB);
        bypassAllB.onClick = [this] { if (auto* l = fxList()) { TrackHelpers::toggleAllFx (*l, project.getEdit()); refreshBypassAll(); } };
        if (style != Style::mixer)
        {
            meter.showScale = true;
            meter.fullScale = true;
            meter.scaleW = 18.0f;
            addAndMakeVisible (fxBarB);
            fxBarB.setTooltip ("Add a plug-in to the next free slot");
            fxBarB.onClick = [this]
            {
                // (2026-12-26, c4-4) the one rule for a new one: the folded "+4 more" row was taken for a free slot
                if (! onEmptySlotClicked || project.getEditPtr() == nullptr || (! isMaster && currentTrack == nullptr)) return;
                auto* t = isMaster ? nullptr : currentTrack.get();
                onEmptySlotClicked (t, TrackHelpers::nextSlot (project.getEdit(), t), &fxBarB);
            };
        }
        // (user 2026-12-22) the polarity button on the mixer's strips too (it was only in the inspector's strip)
        if (style == Style::mixer && ! isMaster)
        {
            addAndMakeVisible (trkPhaseB);
            trkPhaseB.setTooltip ("Polarity (phase) invert");
            trkPhaseB.onClick = [this] { if (volume) { volume->polarity = ! volume->polarity.get(); trkPhaseB.setToggleState (volume->polarity.get(), dontSendNotification); } };
        }
        if (style == Style::mixer)
        {
            // console strip: I/O, automation mode, group, input monitor, comments
            fader.setLookAndFeel (&consoleLook);
            for (auto* cb : { &inputBox, &autoBox, &groupBox }) cb->setLookAndFeel (&consoleLook);
            inputBox.setColour (ComboBox::textColourId, Colours::white.withAlpha (0.85f));
            autoBox.setColour (ComboBox::textColourId, Colour (0xff47e07a));
            groupBox.setColour (ComboBox::textColourId, Colours::white.withAlpha (0.85f));
            for (auto* b : { &inputBox, &autoBox, &groupBox }) addAndMakeVisible (b);
            addAndMakeVisible (outB); addAndMakeVisible (inB);
            addAndMakeVisible (commentEd);
            inB.setButtonText ("I");
            recB.setButtonText (juce::CharPointer_UTF8 ("\xe2\x97\x8f"));
            inputBox.setTooltip ("Input");
            inputBox.onChange = [this] { applyInputChoice(); };
            outB.setTooltip ("Output: master, a bus or another track");
            outB.onClick = [this] { showOutputMenu(); };
            inB.setTooltip ("Input monitoring: on / auto");
            inB.onClick = [this] { toggleMonitoring(); };
            autoBox.addItemList ({ "Read", "Touch", "Latch", "Write" }, 1);
            autoBox.setTooltip ("Automation mode for this track");
            autoBox.onChange = [this]
            {
                auto t = track(); if (t == nullptr) return;
                const te::AutomationMode modes[] = { te::AutomationMode::read, te::AutomationMode::touch, te::AutomationMode::latch, te::AutomationMode::write };
                auto m = modes[jlimit (0, 3, autoBox.getSelectedItemIndex())];
                t->automationMode = m;
                if (m != te::AutomationMode::read) project.getEdit().getAutomationRecordManager().setWritingAutomation (true);
                refreshConsole();
                repaint();
            };
            groupBox.addItem ("No Group", 1);
            for (int i = 0; i < 8; ++i) groupBox.addItem ("Group " + String::charToString ((juce_wchar) ('A' + i)), i + 2);
            groupBox.onChange = [this]
            {
                if (auto t = track()) { project.getEdit().getUndoManager().beginNewTransaction ("Group"); Groups::setGroup (*t, groupBox.getSelectedId() - 1); }
                refreshConsole();
            };
            commentEd.setMultiLine (true, true);
            commentEd.setReturnKeyStartsNewLine (true);
            commentEd.setFont (FontOptions (UI::fs (9.5f)));
            commentEd.setTextToShowWhenEmpty ("comments", P().text3.withAlpha (0.6f));
            commentEd.setColour (TextEditor::backgroundColourId, Colour (0xff1c1c1c));
            commentEd.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
            commentEd.setColour (TextEditor::textColourId, P().text2);
            commentEd.onTextChange = [this] { if (auto t = track()) { t->state.setProperty ("maxComment", commentEd.getText(), nullptr); project.getEdit().markAsChanged(); } };      // (2026-12-26, mixer-9: closing lost it without a question)
        }
        if (style == Style::master)
        {
            for (auto* b : { &abA, &abB, &matchB, &refB, &abCol }) addAndMakeVisible (b);
            addAndMakeVisible (targetBox);
            targetBox.addItemList ({ "-14 Streaming", "-16 Apple Music", "-9 CD / loud", "-8 Club", "-23 Broadcast" }, 1);
            targetBox.setSelectedId (Prefs::choice ("loud.target") + 1, dontSendNotification);
            // (2026-12-26, mixer-41) one target with the big meter window (MasterDash, through these hooks)
            targetBox.onChange = [this]
            {
                const int i = targetBox.getSelectedId() - 1;
                if (i < 0) return;
                Prefs::S().set ("loud.target", i);
                if (setLoudTarget) setLoudTarget (targetOf (i));
                repaint();
            };
            loudListen = Prefs::S().listen ("loud.target", [sp = SafePointer<Component> (this), this]
            {
                if (sp == nullptr) return;
                if (setLoudTarget) setLoudTarget (targetOf (Prefs::choice ("loud.target")));
                syncTarget();
            });
            abA.onClick = [] { ReferencePlayer::get().setB (false); };
            abB.onClick = [this] { if (! ReferencePlayer::get().hasFile()) chooseReference(); else ReferencePlayer::get().setB (true); };
            abCol.onClick = [this] { auto& rp = ReferencePlayer::get(); if (! rp.hasFile()) chooseReference(); else rp.setB (! rp.isB()); };
            abCol.setTooltip ("Switch A (mix) / B (reference)");
            matchB.setTooltip ("Level match: play the reference at the loudness of your mix");
            matchB.onClick = [] { auto& rp = ReferencePlayer::get(); rp.levelMatch = ! rp.levelMatch; rp.sendChangeMessage(); };
            refB.onClick = [this] { showReferenceMenu(); };
            ReferencePlayer::get().attach (project);
            ReferencePlayer::get().addChangeListener (this);
            auto last = File (Settings::get().getValue ("referenceFile"));
            if (last.existsAsFile() && ! ReferencePlayer::get().hasFile()) ReferencePlayer::get().load (last);
            muteB.setVisible (true);
            muteB.onClick = [this] { toggleMasterMute(); };
        }

        startTimerHz (style == Style::master ? 24 : 8);
    }

    // (2026-12-26, mixer-10) the master's mute pulls its fader down: the level it had is kept in the project (it was only in
    // memory: after reopening M gave back 0 dB), and it is one undo step
    static inline const Identifier& preMuteID = TrackHelpers::preMuteDb;
    static bool masterMuted (te::VolumeAndPanPlugin& vp) { return vp.getVolumeDb() < -90.0f; }
    void toggleMasterMute()
    {
        if (project.getEditPtr() == nullptr) return;
        auto vp = project.getEdit().getMasterVolumePlugin();
        if (vp == nullptr) return;
        auto& um = project.getEdit().getUndoManager();
        if (! masterMuted (*vp))
        {
            um.beginNewTransaction ("Mute the master");
            const float db = vp->getVolumeDb();
            vp->state.setProperty (preMuteID, db, &um);
            vp->setVolumeDb (db - 0.01f);           // (as the engine does it: automation is written from the old level)
            vp->setVolumeDb (-100.0f);
        }
        else
        {
            um.beginNewTransaction ("Unmute the master");
            if (vp->state.hasProperty (preMuteID))
            {
                const float db = jlimit (-90.0f, 6.0f, (float) vp->state.getProperty (preMuteID));
                vp->state.removeProperty (preMuteID, &um);
                vp->setVolumeDb (-99.99f);
                vp->setVolumeDb (db);
            }
            else vp->muteOrUnmute();                // (muted by a controller, or by an older version)
        }
        updateDb();
        muteB.setToggleState (masterMuted (*vp), dontSendNotification);
    }
    static float targetOf (int i) { const float t[] = { -14.0f, -16.0f, -9.0f, -8.0f, -23.0f }; return t[jlimit (0, 4, i)]; }      // (Settings > Loudness target)
    static inline std::function<float()> loudTarget;               // (mixer-41) the loudness target in use ...
    static inline std::function<void (float)> setLoudTarget;         // ... and a new one
    static inline std::function<void()> resetLoudness, followPlay;   // (mixer-21) set by the main window (MasterDash)
    static inline std::function<void (const String&)> say;           // a line in the main window's status bar

    ~ChannelStrip() override
    {
        if (! measurerAlive (meter.current())) meter.forget();   // never unlock freed memory on the way out
        fader.setLookAndFeel (nullptr);
        for (auto* cb : { &inputBox, &autoBox, &groupBox }) cb->setLookAndFeel (nullptr);
        if (style == Style::master) ReferencePlayer::get().removeChangeListener (this);
        setTrack (nullptr, false);
    }

    // track == nullptr && master == true -> master strip
    bool measurerAlive (te::LevelMeasurer* m)
    {
        if (m == nullptr || project.getEditPtr() == nullptr) return false;
        auto& edit = project.getEdit();
        if (auto ctx = edit.getTransport().getCurrentPlaybackContext())
            if (&ctx->masterLevels == m) return ctx == attachedCtx;
        for (auto at : te::getAudioTracks (edit))
            if (auto lm = at->getLevelMeterPlugin())
                if (&lm->measurer == m) return true;
        for (auto ft : te::getTracksOfType<te::FolderTrack> (edit, true))
            for (auto p : ft->pluginList)
                if (auto lm = dynamic_cast<te::LevelMeterPlugin*> (p))
                    if (&lm->measurer == m) return true;
        return false;
    }

    // (293) an audio track's or a folder bus's own fader / meter / output
    static te::VolumeAndPanPlugin* volumeOf (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t)) return at->getVolumePlugin();
        if (auto ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getVolumePlugin();
        return nullptr;
    }
    // a folder bus is given a level meter (at the end of its chain, like a track's) the first time it is shown:
    // added to the project without an undo step, and only to a bus (a plain VCA folder would turn into a bus)
    static te::LevelMeterPlugin* meterOf (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t)) return at->getLevelMeterPlugin();
        auto ft = dynamic_cast<te::FolderTrack*> (&t);
        if (ft == nullptr) return nullptr;
        for (auto p : ft->pluginList) if (auto lm = dynamic_cast<te::LevelMeterPlugin*> (p)) return lm;
        if (ft->getVolumePlugin() == nullptr) return nullptr;      // (2026-12-26, c4-8: a plain folder with an insert stayed a bus for good)
        ft->pluginList.state.appendChild (te::LevelMeterPlugin::create(), nullptr);
        for (auto p : ft->pluginList) if (auto lm = dynamic_cast<te::LevelMeterPlugin*> (p)) return lm;
        return nullptr;
    }
    static te::TrackOutput* outputOf (te::Track& t)
    {
        if (auto at = dynamic_cast<te::AudioTrack*> (&t)) return &at->getOutput();
        if (auto ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getOutput();
        return nullptr;
    }

    void setTrack (te::Track* t, bool master)
    {
        if (watched.isValid()) watched.removeListener (this);
        // the meter may point into something already gone (a deleted track's level meter plugin, a playback
        // context freed by a render): detaching from it would lock freed memory (the Mac render hang), so it is
        // only detached when it still belongs to the current edit
        if (! measurerAlive (meter.current())) meter.forget();
        if (currentTrack.get() != t || isMaster != master) meter.resetPeak();       // (2026-12-26, app4-12) the peak was the last track's
        currentTrack = t;
        isMaster = master;
        meter.master = master;
        meter.detach();
        gang.end(); renameEd.reset();        // (they hold the track; also on the way out: the destructor comes here)
        fader.onValueChange = nullptr;
        // drop every reference into the previous track / edit right now (not on the async relayout)
        slotRects.clear();
        sendRects.clear();
        draggingSend = nullptr;
        pressedPlugin = nullptr;
        draggedPlugin() = nullptr;
        heldVolume.end();
        volume = nullptr;
        pan.bind (nullptr);

        if (project.getEditPtr() == nullptr) return;
        auto& edit = project.getEdit();

        if (isMaster)
        {
            watched = edit.getMasterPluginList().state;
            if (auto vp = edit.getMasterVolumePlugin())
                bindVolume (*vp);
            if (auto ctx = edit.getTransport().getCurrentPlaybackContext())
            {
                if (ctx != attachedCtx) meter.forget();
                meter.attach (&ctx->masterLevels);
                attachedCtx = ctx;
            }
        }
        else if (currentTrack != nullptr)
        {
            watched = currentTrack->state;
            if (auto vp = volumeOf (*currentTrack))
                bindVolume (*vp);
            if (auto lm = meterOf (*currentTrack))
                meter.attach (&lm->measurer);
            // (302) right-click the meter: peak or RMS for this track (one DAW offers it per track)
            meter.tag = (int) currentTrack->state.getProperty ("maxMeterMode", 0) == 1 ? "RMS" : "";
            meter.onRightClick = [this]
            {
                if (currentTrack == nullptr) return;
                te::Track::Ptr t (currentTrack.get());
                const int cur = (int) t->state.getProperty ("maxMeterMode", 0);
                PopupMenu m;
                m.addSectionHeader ("Track meter");
                m.addItem ("Peak", true, cur == 0, [this, t] { t->state.removeProperty ("maxMeterMode", nullptr); t->edit.markAsChanged(); project.placeMetersNow(); meter.tag = {}; meter.repaint(); });
                m.addItem ("RMS (average level)", true, cur == 1, [this, t] { t->state.setProperty ("maxMeterMode", 1, nullptr); t->edit.markAsChanged(); project.placeMetersNow(); meter.tag = "RMS"; meter.repaint(); });
                m.addSeparator();
                m.addItem ("Reset Peak", [this] { meter.resetPeak(); meter.repaint(); });
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (&meter).withMousePosition());
            };
        }

        if (watched.isValid()) watched.addListener (this);
        fader.setEnabled (volume != nullptr); pan.setEnabled (volume != nullptr);      // (c4-8: an older plain folder with inserts, its level is on its header)
        if (style != Style::master) trkPhaseB.setToggleState (volume && volume->polarity.get(), dontSendNotification);
        if (style == Style::mixer)
        {
            // (293) a folder bus: no input, no record / input monitoring (its tracks have them)
            const bool bus = isFolderBus();
            for (auto* c : std::initializer_list<Component*> { &inputBox, &recB, &inB }) c->setVisible (! bus);
            refreshConsole();
        }
        triggerAsyncUpdate();
    }

    te::Track* getTrack() const        { return currentTrack.get(); }
    bool isFolderBus() const           { return folderBus() != nullptr; }
    void flushUpdates()                { handleUpdateNowIfNeeded(); }
    static inline int layoutCount = 0;   // (self-test: how often strips lay out)
    bool showsMaster() const           { return isMaster; }
    std::function<void (te::Track*)> onSelect;
    // (2026-12-26, mixer-26) a click on the strip itself with its keys: Cmd = in / out, Shift = up to here (the arrange's rule)
    std::function<void (te::Track&, const ModifierKeys&)> onTrackClick;
    // (mixer-27) right-click on the name: the track header's menu (set by the main window); its Rename is done here, on the strip
    static inline std::function<bool (te::Track&, std::function<void()> rename)> onNameMenu;
    std::function<void (te::Track*, int slot, Component*)> onEmptySlotClicked;
    static int  sendTapOf (te::AuxSendPlugin& s)       { return sendTap (s); }              // 0 post-fader, 1 pre-fader, 2 pre-FX
    static int  sendIndexForTap (te::Track& t, int tap) { return TrackHelpers::indexForTap (t, tap); }

    void paint (Graphics& g) override
    {
        if (currentTrack != nullptr)   // the fader cap and the pan arc carry the track colour
        {
            auto tc = (int64) TrackHelpers::colourOf (*currentTrack).getARGB();
            fader.getProperties().set ("trackColour", tc); pan.getProperties().set ("trackColour", tc);
        }
        if (style != Style::mixer) { paintCompact (g); return; }
        paintConsole (g);
    }

    // the colour of a plugin's kind (the chip in its slot), from its Quick FX group
    static Colour fxKindColour (te::Plugin& p)
    {
        String group;
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p)) group = PluginChoice::categoryFor (ext->desc);
        else
        {
            auto n = p.getName().toLowerCase();
            group = n.contains ("eq") ? "EQ" : n.contains ("comp") ? "Compressor" : n.contains ("limit") ? "Limiter"
                  : n.contains ("verb") ? "Reverb" : n.contains ("delay") ? "Delay" : n.contains ("chorus") || n.contains ("phaser") ? "Modulation"
                  : n.contains ("pitch") ? "Pitch" : n.contains ("satur") || n.contains ("dist") ? "Saturation" : "Utility";
        }
        static const std::map<String, uint32> col {
            { "EQ", 0xff4fd1c5 }, { "Compressor", 0xffff7329 }, { "Limiter", 0xfff06a4f }, { "Mastering", 0xfff06a4f },
            { "Reverb", 0xffa78bfa }, { "Delay", 0xff7aa7ff }, { "Saturation", 0xffff7a9a }, { "Modulation", 0xff5ee08a },
            { "Pitch", 0xff35e0ff }, { "De-esser", 0xffff7329 }, { "Vocal", 0xffff9ad5 }, { "Stereo", 0xff6fd0ff },
            { "Metering", 0xffa2a2a2 }, { "Utility", 0xffa2a2a2 }, { "Instrument", 0xff5ee08a } };
        if (auto it = col.find (group); it != col.end()) return Colour (it->second);
        return Colour (0xffa2a2a2);
    }

    // a small picture of the Channel EQ's curve (0 dB in the middle, +-18 dB at the edges)
    static void paintEqThumb (Graphics& g, ChannelEQPlugin& eq, Rectangle<float> r, bool on)
    {
        const auto bands = eq.bands();
        bool any = false; for (auto& b : bands) any = any || b.on;
        if (! any || r.getWidth() < 10) return;
        const double sr = 48000.0;
        Path p;
        const int steps = jmax (8, (int) r.getWidth() / 2);
        for (int i = 0; i <= steps; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, i / (double) steps);
            const double db = jlimit (-18.0, 18.0, ChannelEQ::magnitudeDb (bands, f, sr));
            const float x = r.getX() + r.getWidth() * i / (float) steps;
            const float y = r.getCentreY() - (float) (db / 18.0) * r.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        Path fill (p); fill.lineTo (r.getRight(), r.getCentreY()); fill.lineTo (r.getX(), r.getCentreY()); fill.closeSubPath();
        g.setColour (Colour (0xff4fd1c5).withAlpha (on ? 0.22f : 0.1f)); g.fillPath (fill);
        g.setColour (Colour (0xff4fd1c5).withAlpha (on ? 0.65f : 0.3f)); g.strokePath (p, PathStrokeType (1.0f));
    }

    void paintSlotsAndSends (Graphics& g)
    {
        auto& c = P();
        const bool greyTheme = ThemeManager::get().isLogicTheme();
        paintWells (g, greyTheme);
        if (sendDropHover && ! sendRects.isEmpty())
        {
            g.setColour (c.accent.withAlpha (0.8f));
            g.drawRoundedRectangle (sendRects.getFirst().area.getUnion (sendRects.getLast().area).expanded (1).toFloat(), 4.5f, 1.5f);
        }
        // insert slots  (291: each only when it is in the part being drawn - a meter or a read-out repaints the
        // strip under it 24-30 times a second, and the whole strip used to be drawn each time: 0.3 ms with uiperf)
        for (auto& s : slotRects)
        {
            if (! g.clipRegionIntersects (s.area.expanded (3))) continue;
            if (s.slot == dropHover && ! s.isInstrument)
            {
                g.setColour (c.accent.withAlpha (0.35f));
                g.fillRoundedRectangle (s.area.toFloat().expanded (1.0f), 4.0f);
            }
            auto sr = s.area.toFloat();
            if (! s.more.empty()) { paintMoreRow (g, s.area, (int) s.more.size()); continue; }
            if (s.plugin != nullptr)
            {
                // Logic Pro: an effect is a blue slot, an instrument a green one, white names; switched off = grey
                const bool on = s.plugin->isEnabled();
                // muted Logic colours, no light rim, a soft off-white name (bright white on saturated blue glares)
                auto slotCol = ! on ? Colour (greyTheme ? 0xff555555 : 0xff333333) : (s.isInstrument ? Colour (0xff0b7a2b) : Colour (0xff17539c));
                g.setColour (slotCol);
                g.fillRoundedRectangle (sr, 3.5f);
                // the Channel EQ's curve, small, behind its name
                if (auto* eq = dynamic_cast<ChannelEQPlugin*> (s.plugin.get()); eq != nullptr && sr.getWidth() > 40)
                    paintEqThumb (g, *eq, sr.reduced (2.0f, 1.5f), on);
                auto tr = sr.withTrimmedLeft (5).withTrimmedRight (4);
                g.setColour (on ? Colours::white.withAlpha (0.95f) : Colour (greyTheme ? 0xffb0b0b0 : 0xff8c8c8c));
                g.setFont (FontOptions (UI::fs (10.0f)));
                if (s.plugin->getSidechainSourceID().isValid())
                {
                    g.setColour (c.accent);
                    g.fillRoundedRectangle (tr.removeFromRight (18).reduced (1, 3), 3.0f);
                    g.setColour (Colours::black);
                    g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                    g.drawText ("SC", tr.withX (tr.getRight()).withWidth (18), Justification::centred);
                    g.setColour (c.text); g.setFont (FontOptions (UI::fs (10.0f)));
                }
                if (s.plugin->isMissing() && s.plugin->isProcessingEnabled())      // (a track switched off has its plug-ins unloaded on purpose: no alarm)
                {
                    // not loaded (missing, failed or crashed on load): red name, right-click > Reload
                    g.setColour (Colour (0xffff5a5a));
                    g.drawText ("! " + s.plugin->getName(), tr.toNearestInt(), Justification::centredLeft, true);
                }
                else
                {
                    auto name = s.plugin->getName();
                    if (auto id = s.plugin->getSidechainSourceID(); id.isValid())
                        if (auto src = te::findTrackForID (project.getEdit(), id))
                            name << String (juce::CharPointer_UTF8 (" \xe2\x86\x90 ")) << src->getName();   // "Comp <- Kick"
                    g.drawText (name, tr.toNearestInt(), Justification::centred, true);
                }
            }
            else if (! s.isInstrument)    // tracks and the master alike: dark rows, "+" on the next free one
                paintQuietSlot (g, s.area, s.slot == firstFreeSlot(), s.area.contains (getMouseXYRelative()) && isMouseOver (true));   // Logic: the next free slot shows
            else
                paintEmptySlot (g, s.area, s.area.contains (getMouseXYRelative()) && isMouseOver (true));
        }

        // sends
        for (auto& sr : sendRects)
        {
            if (! g.clipRegionIntersects (sr.area.expanded (3))) continue;
            if (! sr.more.empty()) { paintMoreRow (g, sr.area, (int) sr.more.size()); continue; }
            if (sr.plugin == nullptr)
            {
                bool firstFree = true;
                for (auto& o : sendRects) if (o.plugin == nullptr) { firstFree = &o == &sr; break; }
                paintQuietSlot (g, sr.area, firstFree, sr.area.contains (getMouseXYRelative()) && isMouseOver (true));
                continue;
            }
            // (user 2026-12-28, design/slots_v5.png) one quiet grey row: name, level, a small knob; the same in the mixer and the inspector
            Graphics::ScopedSaveState keepClip (g);
            g.reduceClipRegion (sr.area);                 // (nothing of a send row draws outside it)
            const auto kr = sendKnobArea (sr.area);
            const bool wide = sr.area.getWidth() > 130, on = sr.plugin->isEnabled();
            const bool hot = draggingSend == sr.plugin, hover = sr.area.contains (getMouseXYRelative()) && isMouseOver (true);
            const auto base = Colour (greyTheme ? 0xff4d4d4d : 0xff2a2a2a);
            g.setColour (hot || hover ? base.brighter (0.12f) : base);
            g.fillRoundedRectangle (sr.area.toFloat(), 3.5f);
            auto rr = sr.area.withTrimmedLeft (6);
            if (! kr.isEmpty()) { drawSendKnob (g, kr.toFloat(), sr.plugin->getGainDb(), on); rr.setRight (kr.getX() - 3); }
            if (const auto dot = sendDotArea (sr.area); ! dot.isEmpty())
            {
                if (on) { g.setColour (c.text.withAlpha (0.9f)); g.fillEllipse (dot.toFloat()); }
                else { g.setColour (c.text.withAlpha (0.35f)); g.drawEllipse (dot.toFloat().reduced (0.75f), 1.2f); }
                if (kr.isEmpty()) rr.setRight (dot.getX() - 3);
            }
            const auto ink = c.text.withAlpha (on ? 1.0f : 0.45f);
            const float db = sr.plugin->getGainDb();
            const auto level = db > -60.0f && std::abs (db - std::round (db)) < 0.05f ? String (roundToInt (db)) : UI::dbToString (db);
            const FontOptions small (UI::fs (9.0f)), plain (UI::fs (10.0f));
            g.setFont (small); g.setColour (ink.withMultipliedAlpha (0.8f));
            g.drawText (level, rr.removeFromRight (GlyphArrangement::getStringWidthInt (small, level) + 2), Justification::centredRight, false);
            if (const int tap = sendTap (*sr.plugin); tap != tapPostFader)          // (where it leaves the channel, when that is not after the fader)
            {
                const String word (tap == tapPreFX ? (wide ? "pre-FX" : "fx") : "pre");
                g.setColour (ink.withMultipliedAlpha (0.55f));
                rr.removeFromRight (wide ? 6 : 2);
                g.drawText (word, rr.removeFromRight (GlyphArrangement::getStringWidthInt (small, word) + 2), Justification::centredRight, false);
            }
            rr.removeFromRight (2);
            g.setFont (plain); g.setColour (ink);
            g.drawText (wide || ! sr.name.endsWithIgnoreCase (" Bus") ? sr.name : sr.name.dropLastCharacters (4), rr, Justification::centredLeft, true);
        }

    }

    // (user 2026-12-28) the ground of the insert and the send slots: one calm dark column with hairlines, not a pile of empty boxes
    void paintWells (Graphics& g, bool greyTheme) const
    {
        auto well = [&] (const Array<Rectangle<int>>& rows)
        {
            if (rows.isEmpty()) return;
            const auto all = rows.getFirst().getUnion (rows.getLast()).expanded (1);
            if (! g.clipRegionIntersects (all)) return;
            g.setColour (Colour (greyTheme ? 0xff383838 : 0xff141414));
            g.fillRoundedRectangle (all.toFloat(), 4.5f);
            g.setColour (Colours::white.withAlpha (greyTheme ? 0.05f : 0.04f));
            for (int i = 1; i < rows.size(); ++i) g.fillRect (all.getX() + 5, rows[i].getY() - 1, all.getWidth() - 10, 1);
        };
        Array<Rectangle<int>> fx, snd;
        for (auto& sl : slotRects) if (! sl.isInstrument) fx.add (sl.area);
        for (auto& sr : sendRects) snd.add (sr.area);
        well (fx); well (snd);
    }


    //==============================================================================
    // The master strip (and, while no project is open, an empty one)
    void layoutCompact()
    {
        if (isMaster) { layoutMaster(); return; }
        slotRects.clear(); sendRects.clear();
        if (project.getEditPtr() == nullptr) return;
        for (auto* c : getChildren()) c->setVisible (false);
        repaint();
    }

    void paintCompact (Graphics& g)
    {
        if (isMaster) { paintMaster (g); return; }
        g.fillAll (P().sidePanel);
    }

    String panText() const
    {
        if (volume == nullptr) return "center";
        auto p = volume->getPan();
        if (std::abs (p) < 0.005f) return "center";
        return String (roundToInt (std::abs (p) * 100.0f)) + (p < 0 ? "%L" : "%R");
    }

    String peakText (int ch) const
    {
        auto pk = meter.getPeakDb (ch);
        return pk > -99 ? String (pk, 1) : String (CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e"));
    }

    //==============================================================================
    // input selector / monitoring for the compact track strip
    uint64 inputsKey = 0;
    void refreshInputs()
    {
        // (291) asked once a second by every mixer strip: the box is filled again only when its choices changed
        // (clearing and filling it each time repainted the box and its label on every strip)
        {
            RedrawGate k;
            k.add ((int64) (pointer_sized_int) currentTrack.get());
            if (project.getEditPtr() != nullptr && currentTrack != nullptr)
                for (auto in : project.getEdit().getAllInputDevices())
                {
                    auto& dev = in->getInputDevice();
                    k.add ((int64) (pointer_sized_int) in);       // (2026-12-24) a restarted device makes new ones under the same names
                    k.add (dev.getName()).add ((int) dev.getDeviceType()).add (te::isOnTargetTrack (*in, *currentTrack, 0))
                     .add ((int) dev.getMonitorMode());
                }
            if (k.peekKey() == inputsKey && inputBox.getNumItems() > 0) return;
            inputsKey = k.peekKey();
        }
        inputBox.clear (dontSendNotification);
        inputChoices.clear();
        if (project.getEditPtr() == nullptr || currentTrack == nullptr) return;
        inputBox.addItem ("No Input", 1);
        bool midiHead = false;
        int sel = 1, id = 2;
        for (auto in : project.getEdit().getAllInputDevices())
        {
            auto& dev = in->getInputDevice();
            auto isMidi = dev.getDeviceType() == te::InputDevice::physicalMidiDevice;
            if (! isMidi && dev.getDeviceType() != te::InputDevice::waveDevice) continue;
            inputChoices.add (in);
            if (isMidi && ! midiHead) { midiHead = true; inputBox.addSectionHeading ("MIDI"); }       // (the box shows the name alone: "MIDI: KOMPLETE ..." was squeezed)
            inputBox.addItem (dev.getName(), id);
            if (te::isOnTargetTrack (*in, *currentTrack, 0)) sel = id;
            ++id;
        }
        inputBox.setSelectedId (sel, dontSendNotification);
        auto mon = false;
        for (auto in : inputChoices)
            if (te::isOnTargetTrack (*in, *currentTrack, 0))
                mon = in->getInputDevice().getMonitorMode() == te::InputDevice::MonitorMode::on;
        inB.setToggleState (mon, dontSendNotification);
    }

    void applyInputChoice()
    {
        if (currentTrack == nullptr) return;
        auto& edit = project.getEdit();
        auto idx = inputBox.getSelectedId() - 2;
        if (! inputsAlive()) { inputsKey = 0; refreshInputs(); return; }
        // (2026-12-26, mixer-16) while recording the engine refuses: the box goes back to the input that is set, and it is said
        // (and an armed track stays armed on its new input)
        edit.getUndoManager().beginNewTransaction ("Track input");
        String why;
        if (auto* at = audioTrack()) why = Inputs::set (*at, isPositiveAndBelow (idx, inputChoices.size()) ? inputChoices[idx] : nullptr);
        if (why.isEmpty()) edit.restartPlayback();
        else if (say) say (why);
        inputsKey = 0;
        refreshInputs();
        refreshButtons();
    }

    // (2026-12-24) the listed inputs are plain pointers: after a device restart they may be gone until the next refresh
    bool inputsAlive()
    {
        const auto all = project.getEdit().getAllInputDevices();
        for (auto in : inputChoices) if (! all.contains (in)) return false;
        return true;
    }

    void toggleMonitoring()
    {
        if (currentTrack == nullptr) return;
        if (! inputsAlive()) { inputsKey = 0; refreshInputs(); }
        for (auto in : inputChoices)
            if (te::isOnTargetTrack (*in, *currentTrack, 0))
            {
                auto& dev = in->getInputDevice();
                dev.setMonitorMode (dev.getMonitorMode() == te::InputDevice::MonitorMode::on ? te::InputDevice::MonitorMode::automatic
                                                                                            : te::InputDevice::MonitorMode::on);
            }
        refreshInputs();
    }

    void resized() override
    {
        layout();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (style == Style::mixer && cLevelLcd.contains (e.getPosition())) { meter.resetPeak(); repaint (cLevelLcd); return; }
        if (style == Style::mixer && cNameRow.contains (e.getPosition()) && ! e.mods.isPopupMenu()) { startRename(); return; }     // (2026-12-26, mixer-27)
        if (isMaster && style == Style::master && (specArea.contains (e.getPosition()) || lufsBox.contains (e.getPosition())))
        {
            if (onBigAnalyzer) onBigAnalyzer(); else SpectrumWindow::show();
        }
    }
public:
    static inline std::function<void()> onBigAnalyzer;

    // (2026-12-26, mixer-27) the track's name typed on the strip: Return or a click elsewhere keeps it, Esc does not
    std::unique_ptr<TextEditor> renameEd;
    void startRename()
    {
        if (currentTrack == nullptr || cNameRow.isEmpty()) return;
        renameEd = std::make_unique<TextEditor>();
        renameEd->setFont (FontOptions (UI::fs (11.0f), Font::bold));
        renameEd->setText (currentTrack->getName(), false);
        renameEd->setBounds (cNameRow.reduced (1));
        addAndMakeVisible (*renameEd);
        renameEd->grabKeyboardFocus(); renameEd->selectAll();
        auto end = [this, t = te::Track::Ptr (currentTrack)] (bool keep)
        {
            if (renameEd == nullptr || ! renameEd->isVisible()) return;
            const auto text = renameEd->getText().trim();
            renameEd->setVisible (false);                    // (deleted after its own callback)
            if (keep && text.isNotEmpty() && text != t->getName()) { t->edit.getUndoManager().beginNewTransaction ("Rename track"); t->setName (text); }
            MessageManager::callAsync ([sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr && sp->renameEd != nullptr && ! sp->renameEd->isVisible()) sp->renameEd.reset(); });
        };
        renameEd->onReturnKey = [end] { end (true); };
        renameEd->onFocusLost = [end] { end (true); };
        renameEd->onEscapeKey = [end] { end (false); };
    }

    // the fader's dB read-out: click = type how much up / down (or the value)
    void askFaderValue (Rectangle<int> area)
    {
        auto vp = volume;
        if (vp == nullptr) return;
        te::Plugin::Ptr keep (vp);
        UI::askValue (localAreaToGlobal (area), "Fader (dB)", UI::dbToString (vp->getVolumeDb()), "-6 = set   +3 / --3 = up / down by 3   -inf = off",
                      [this, keep, vp] (const String& t)
        {
            if (auto v = UI::parseValueEdit (t, vp->getVolumeDb(), -100.0, 6.0))
            {
                project.getEdit().getUndoManager().beginNewTransaction ("Fader");
                vp->setVolumeDb ((float) *v);
                TrackHelpers::forgetMuteLevel (*vp);
                updateDb();
            }
        });
    }

    // (302) right-click on the pan display: how a stereo track pans (balance / stereo pan) and its width
    void showPanMenu (Rectangle<int> area)
    {
        auto vp = volume;
        if (vp == nullptr) return;
        te::Plugin::Ptr keep (vp);
        PopupMenu m;
        m.addSectionHeader ("Stereo track");
        const int mode = vp->stereoPanMode.get();
        m.addItem ("Balance (each side turned down)", true, mode == 0, [this, keep, vp] { vp->stereoPanMode = 0; repaint(); });
        m.addItem ("Stereo Pan (the whole image moves)", true, mode == 1, [this, keep, vp] { vp->stereoPanMode = 1; repaint(); });
        m.addItem ("Dual Pan (left and right placed each by itself)", true, mode == 2, [this, keep, vp]
        {
            project.getEdit().getUndoManager().beginNewTransaction ("Dual pan");
            if (vp->stereoPanMode.get() != 2 && std::abs (vp->getPan()) < 1.0e-4f) { vp->setPan (-1.0f); vp->stereoPanRight = 1.0f; }   // start wide
            vp->stereoPanMode = 2; repaint();
        });
        if (mode == 2)
            m.addItem ("Right Channel Pan: " + String (roundToInt (vp->stereoPanRight.get() * 100.0f)) + String (CharPointer_UTF8 ("\xe2\x80\xa6 (the pan knob places the left)")), [this, keep, vp, area]
            {
                UI::askValue (localAreaToGlobal (area), "Right channel pan (-100 left ... 100 right)", String (roundToInt (vp->stereoPanRight.get() * 100.0f)), "the pan knob places the left channel",
                              [this, keep, vp] (const String& t)
                {
                    if (auto v = UI::parseValueEdit (t, vp->stereoPanRight.get() * 100.0, -100.0, 100.0))
                    {
                        project.getEdit().getUndoManager().beginNewTransaction ("Right channel pan");
                        vp->stereoPanRight = (float) (*v / 100.0);
                        repaint();
                    }
                });
            });
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Type the pan\xe2\x80\xa6")), [this, keep, vp, area] { if (volume == vp) askPanValue (area); });      // (2026-12-26, mixer-25)
        m.addItem ("Width: " + String (roundToInt (vp->stereoWidth.get() * 100.0f)) + String (CharPointer_UTF8 (" %\xe2\x80\xa6")), [this, keep, vp, area]
        {
            UI::askValue (localAreaToGlobal (area), "Width (%)", String (roundToInt (vp->stereoWidth.get() * 100.0f)), "100 = as recorded   0 = mono   -100 = sides swapped",
                          [this, keep, vp] (const String& t)
            {
                if (auto v = UI::parseValueEdit (t, vp->stereoWidth.get() * 100.0, -100.0, 100.0))
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Width");
                    vp->stereoWidth = (float) (*v / 100.0);
                    repaint();
                }
            });
        });
        m.addItem ("Width Back to 100 %", vp->stereoWidth.get() != 1.0f, false, [this, keep, vp] { vp->stereoWidth = 1.0f; repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void askPanValue (Rectangle<int> area)
    {
        auto vp = volume;
        if (vp == nullptr) return;
        te::Plugin::Ptr keep (vp);
        auto cur = roundToInt (vp->getPan() * 100.0f);
        UI::askValue (localAreaToGlobal (area), "Pan (-100 left ... 100 right)", String (cur), "L30 / R30 or -30 / 30   0 = centre",
                      [this, keep, vp] (const String& t)
        {
            auto txt = t.trim().toUpperCase();
            double v = 0;
            if (txt.startsWith ("L")) v = -txt.substring (1).getDoubleValue();
            else if (txt.startsWith ("R")) v = txt.substring (1).getDoubleValue();
            else if (txt.containsAnyOf ("0123456789")) v = txt.getDoubleValue();
            else return;
            project.getEdit().getUndoManager().beginNewTransaction ("Pan");
            vp->setPan ((float) jlimit (-1.0, 1.0, v / 100.0));
            repaint();
        });
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (dbLabel.isVisible() && dbLabel.getBounds().contains (e.getPosition()) && ! e.mods.isPopupMenu()) { askFaderValue (dbLabel.getBounds()); return; }
        if (style == Style::mixer && e.mods.isPopupMenu() && cPanLcd.contains (e.getPosition())) { showPanMenu (cPanLcd); return; }
        if (style == Style::mixer && e.getNumberOfClicks() == 1 && ! e.mods.isPopupMenu())
        {
            if (cLevelLcd.contains (e.getPosition()) && e.x < cLevelLcd.getCentreX()) { askFaderValue (cLevelLcd); return; }
            if (cPanLcd.contains (e.getPosition())) { askPanValue (cPanLcd); return; }
        }
        // (selecting the track / master can swap the strip that shows it, and then this strip never gets the mouse-up:
        // a plugin clicked on a strip that was not selected yet opens on the mouse-down - one click, not two)
        const bool selectionChanges = isMaster ? ! project.masterSelected
                                               : (currentTrack != nullptr && project.selectedTrack.get() != (te::Track*) currentTrack.get());
        // (2026-12-26, mixer-26) on the strip itself the arrange's click rule (Cmd / Shift add tracks); on a slot or a send the
        // same keys mean something else there
        bool onRow = false;
        for (auto& s : slotRects) onRow = onRow || s.area.contains (e.getPosition());
        for (auto& s : sendRects) onRow = onRow || s.area.contains (e.getPosition());
        const bool nameMenu = style == Style::mixer && ! isMaster && currentTrack != nullptr && e.mods.isPopupMenu() && cNameRow.contains (e.getPosition());
        if (! isMaster && currentTrack != nullptr && onTrackClick && ! onRow && ! e.mods.isPopupMenu()) onTrackClick (*currentTrack, e.mods);
        else if (onSelect && ! isMaster) onSelect (currentTrack.get());
        if (nameMenu)          // (mixer-27) the track header's menu
        {
            auto rename = [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->startRename(); };
            if (onNameMenu && onNameMenu (*currentTrack, rename)) return;
            PopupMenu m;       // (a track hidden in the arrange has no header there)
            m.addItem ("Rename", rename);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }
        if (isMaster && ! project.masterSelected) { project.selectMaster(); repaint(); }
        if (isMaster && style == Style::master && e.mods.isPopupMenu() && lufsBox.contains (e.getPosition()))      // (mixer-21)
        {
            PopupMenu m;
            m.addItem ("Reset the measurement", [] { if (resetLoudness) resetLoudness(); else LoudnessMeter::get().reset(); });
            m.addItem (String (CharPointer_UTF8 ("Big meters\xe2\x80\xa6")), [] { if (onBigAnalyzer) onBigAnalyzer(); else SpectrumWindow::show(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
            return;
        }

        for (auto& s : slotRects)
        {
            if (! s.area.contains (e.getPosition())) continue;
            if (! s.more.empty()) { showMorePlugins (s.more); return; }
            if (s.plugin != nullptr)
            {
                // (user 2026-11-19 00:29) Shift-click = bypass on / off, Option-click = delete it, Cmd-drag = copy it
                if (e.mods.isPopupMenu()) showPluginMenu (s.plugin, s.slot);
                else if (e.mods.isShiftDown())
                {
                    project.getEdit().getUndoManager().beginNewTransaction (s.plugin->isEnabled() ? "Bypass plug-in" : "Plug-in on");
                    s.plugin->setEnabled (! s.plugin->isEnabled());
                }
                else if (e.mods.isAltDown())
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Delete plug-in " + s.plugin->getName());
                    TrackHelpers::leavePair (*s.plugin, &project.getEdit().getUndoManager());
                    if (auto* ws = s.plugin->windowState.get()) ws->closeWindowExplicitly();
                    s.plugin->deleteFromParent();
                    triggerAsyncUpdate();
                }
                // (2026-12-26, ui-6) the mixer's strips stay when another track is chosen: there it waits for the release and can be dragged
                else if (selectionChanges && (inspectorStrip || isMaster) && e.getNumberOfClicks() == 1 && ! e.mods.isCommandDown()) TrackHelpers::openWhenReady (s.plugin, 0);
                else pressedPlugin = s.plugin;          // opens on mouse-up unless it gets dragged
            }
            else if (onEmptySlotClicked)
            {
                onEmptySlotClicked (isMaster ? nullptr : currentTrack.get(), s.slot, this);
            }
            repaint();
            return;
        }

        for (auto& sr : sendRects)
            if (sr.area.contains (e.getPosition()))
            {
                if (! sr.more.empty()) { showMoreSends (sr.more); return; }
                if (sr.plugin == nullptr) { showAddSendMenu(); return; }
                if (onSendPicked && ! e.mods.isPopupMenu()) onSendPicked (sr.plugin->getBusNumber());
                if (e.mods.isPopupMenu()) { if (sr.plugin) showSendMenu (sr.plugin.get()); return; }
                // (user 2026-12-28, TODO 375) the dot, or Shift + click anywhere on the row: the send off / on
                if (e.mods.isShiftDown() || sendDotArea (sr.area).expanded (2).contains (e.getPosition()))
                {
                    project.getEdit().getUndoManager().beginNewTransaction (sr.plugin->isEnabled() ? "Send off" : "Send on");
                    sr.plugin->setEnabled (! sr.plugin->isEnabled());
                    repaint();
                    return;
                }
                // (2026-12-26, user) the knob and the number: a drag turns it, one click = type the level (when the second click did not come),
                // double-click or Option-click = 0 dB
                if (sendKnobArea (sr.area).expanded (2).contains (e.getPosition()) || e.x > sr.area.getX() + sr.area.getWidth() * 0.55f)
                {
                    ++askSendToken;
                    if (e.mods.isAltDown() || e.getNumberOfClicks() == 2)
                    {
                        project.getEdit().getUndoManager().beginNewTransaction ("Send level");
                        sr.plugin->setGainDb (0.0f);
                        triggerAsyncUpdate();
                        return;
                    }
                    if (e.getNumberOfClicks() > 2) return;
                    clickedSend = sr.plugin;
                }
                draggingSend = sr.plugin; dragStartDb = jmax (-60.0f, sr.plugin->getGainDb()); sendMoved = false;
                repaint();
                return;
            }

    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (pressedPlugin != nullptr && e.getDistanceFromDragStart() > 5)
        {
            if (auto* dc = DragAndDropContainer::findParentDragContainerFor (this))
            {
                draggedPlugin() = pressedPlugin;
                // a small pill with the plugin's name follows the cursor (not a snapshot of the whole strip)
                auto name = pressedPlugin->getName();
                dc->startDragging ("maxplugin:" + name, this, dragPill (name), false, nullptr, &e.source);
            }
            pressedPlugin = nullptr;
            return;
        }
        if (draggingSend != nullptr)
        {
            // (user 2026-12-28) pulled sideways: the send itself is carried, to drop on another track (a copy with its level)
            if (std::abs (e.getDistanceFromDragStartX()) > 24 && std::abs (e.getDistanceFromDragStartX()) > 2 * std::abs (e.getDistanceFromDragStartY()))
                if (auto* dc = DragAndDropContainer::findParentDragContainerFor (this))
                {
                    if (sendMoved) draggingSend->setGainDb (Buses::sendDb (dragStartDb));
                    draggedSend() = draggingSend;
                    const auto name = sendTargetName (project.getEdit(), draggingSend->getBusNumber());
                    dc->startDragging ("maxsend:" + name, this, dragPill (name), false, nullptr, &e.source);
                    draggingSend = nullptr; clickedSend = nullptr; triggerAsyncUpdate();
                    return;
                }
            if (! sendMoved)
            {
                if (! reallyDragged (e)) return;
                sendMoved = true; clickedSend = nullptr;
                project.getEdit().getUndoManager().beginNewTransaction ("Send level");
            }
            draggingSend->setGainDb (Buses::sendDb (dragStartDb + FineDrag::up (e) * 0.25f));      // (2026-12-26, mixer-31: the lower end is off)
            triggerAsyncUpdate();
        }
    }

    void mouseUp (const MouseEvent&) override
    {
        if (draggingSend != nullptr) repaint();
        draggingSend = nullptr;
        if (auto send = std::exchange (clickedSend, nullptr); send != nullptr)
            Timer::callAfterDelay (MouseEvent::getDoubleClickTimeout(), [sp = SafePointer<ChannelStrip> (this), id = send->itemID, n = askSendToken]
            {
                if (sp == nullptr || sp->askSendToken != n || ! sp->isShowing() || ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) return;
                for (auto& sr : sp->sendRects) if (sr.plugin != nullptr && sr.plugin->itemID == id) { sp->askSendLevel (*sr.plugin, sr.area); return; }
            });
        if (pressedPlugin != nullptr) { TrackHelpers::openWhenReady (pressedPlugin, 0); pressedPlugin = nullptr; }
    }

    //==============================================================================
    // drag plugins between slots and strips (Cmd - or Option - held while dropping = copy)
    static te::Plugin::Ptr& draggedPlugin() { static te::Plugin::Ptr p; return p; }
    static te::Plugin::Ptr& draggedSend()   { static te::Plugin::Ptr p; return p; }
    std::function<void (int bus)> onSendPicked;        // a send pressed (the inspector shows that bus beside the track)

    // a small pill with the name follows the cursor (not a snapshot of the whole strip)
    static ScaledImage dragPill (const String& name)
    {
        auto w = jlimit (60, 220, GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f), Font::bold), name) + 20);
        Image img (Image::ARGB, w, 20, true);
        Graphics g (img);
        g.setColour (P().accent.withAlpha (0.9f)); g.fillRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, 19.0f, 5.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawText (name, 0, 0, w, 20, Justification::centred, true);
        return ScaledImage (img);
    }

    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        const auto what = d.description.toString();
        return what.startsWith ("maxplugin:") || what.startsWith ("maxchoice:") || (what.startsWith ("maxsend:") && ! isMaster && currentTrack != nullptr);
    }

    // (user 2026-12-28) a send dropped on a track: that track gets the same send, with its level and its tap
    void dropSend()
    {
        auto keep = std::exchange (draggedSend(), nullptr);
        auto* from = dynamic_cast<te::AuxSendPlugin*> (keep.get());
        if (from == nullptr || isMaster || currentTrack == nullptr || project.getEditPtr() == nullptr || from->getOwnerTrack() == currentTrack.get()) return;
        auto& t = *currentTrack;
        const int bus = from->getBusNumber();
        const auto name = sendTargetName (project.getEdit(), bus);
        if (Buses::receives (t, bus)) { if (say) say (name + " cannot send to itself"); return; }
        if (TrackHelpers::faderOf (t) == nullptr) { if (say) say (t.getName() + " has no fader: nothing to send from"); return; }
        auto& um = project.getEdit().getUndoManager();
        um.beginNewTransaction ("Copy send");
        te::AuxSendPlugin* to = nullptr;
        for (auto* p : t.pluginList) if (auto s = dynamic_cast<te::AuxSendPlugin*> (p); s != nullptr && s->getBusNumber() == bus) to = s;
        if (to == nullptr) to = Buses::addSend (t, bus);
        if (to == nullptr) return;
        te::Plugin::Ptr made (to);
        if (const int tap = sendTap (*from); sendTap (*to) != tap)
        {
            made->removeFromParent();
            made->state.setProperty (TrackHelpers::maxTap, tap, &um);
            t.pluginList.insertPlugin (made, TrackHelpers::indexForTap (t, tap), nullptr);
        }
        to->setGainDb (from->getGainDb());
        to->setEnabled (from->isEnabled());
        if (say) say (name + String (CharPointer_UTF8 (": the send was copied to ")) + t.getName());
        triggerAsyncUpdate(); repaint();
    }

    int dropSlotAt (Point<int> p) const
    {
        for (auto& sl : slotRects) if (! sl.isInstrument && sl.area.expanded (0, 1).contains (p)) return sl.slot;
        return -1;
    }

    void itemDragMove (const SourceDetails& d) override
    {
        if (d.description.toString().startsWith ("maxsend:")) { if (! sendDropHover) { sendDropHover = true; repaint(); } return; }
        auto s2 = dropSlotAt (d.localPosition); if (s2 != dropHover) { dropHover = s2; repaint(); }
    }
    void itemDragExit (const SourceDetails&) override { dropHover = -1; sendDropHover = false; repaint(); }
    bool sendDropHover = false;

    void itemDropped (const SourceDetails& d) override
    {
        dropHover = -1; sendDropHover = false;
        if (d.description.toString().startsWith ("maxsend:")) { dropSend(); repaint(); return; }
        if (d.description.toString().startsWith ("maxchoice:"))          // out of the browser
        {
            auto drop = std::exchange (TrackHelpers::browserDrop(), nullptr);
            if (drop && project.getEditPtr() != nullptr && (isMaster || currentTrack != nullptr)) drop (isMaster ? nullptr : currentTrack.get(), dropSlotAt (d.localPosition), isMaster);
            triggerAsyncUpdate(); repaint(); return;
        }
        auto plugin = draggedPlugin();
        draggedPlugin() = nullptr;
        auto slot = dropSlotAt (d.localPosition);
        if (plugin == nullptr || project.getEditPtr() == nullptr) return;
        auto& edit = project.getEdit();
        auto* target = isMaster ? nullptr : (te::Track*) currentTrack.get();
        if (slot < 1) slot = TrackHelpers::nextSlot (edit, target);
        // (user 2026-12-28) dropped on another track: a copy (Shift = moved there). On its own track it moves (Cmd / Option = a copy)
        const auto mods = ModifierKeys::getCurrentModifiers();
        const bool sameTrack = plugin->getOwnerTrack() == target && (target != nullptr || edit.getMasterPluginList().contains (plugin.get()));
        const bool copy = sameTrack ? (mods.isCommandDown() || mods.isAltDown()) : ! mods.isShiftDown();
        edit.getUndoManager().beginNewTransaction (copy ? "Copy plug-in" : "Move plug-in");
        if (copy)
        {
            { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true); plugin->flushPluginStateToValueTree(); }      // (2026-12-26, code-8)
            auto v = plugin->state.createCopy();
            v.removeProperty (te::IDs::id, nullptr);
            v.removeProperty ("maxAB", nullptr); v.removeProperty ("maxABheard", nullptr);          // (2026-12-28) a copy of one of two compared plug-ins (Quick FX, A / B) is a plain plug-in
            // (2026-12-26, c4-17) switched off by "Bypass all" of the strip it comes from: the copy is on, without that strip's mark
            if ((bool) v.getProperty ("maxBypassAll", false)) { v.removeProperty ("maxBypassAll", nullptr); v.setProperty (te::IDs::enabled, true, nullptr); }
            if (auto copy = edit.getPluginCache().createNewPlugin (v))
                TrackHelpers::insertAtSlot (edit, target, copy, slot);
        }
        else
        {
            if (! sameTrack) TrackHelpers::leavePair (*plugin, &edit.getUndoManager());
            plugin->removeFromParent();
            TrackHelpers::insertAtSlot (edit, target, plugin, slot);
        }
        triggerAsyncUpdate();
        repaint();
    }
    void mouseMove (const MouseEvent&) override { repaint(); }
    void mouseExit (const MouseEvent&) override { repaint(); }

    void setSelected (bool s) { selected = s; repaint(); }
    bool isSelected() const { return selected; }

private:
    Project& project;
    Style style;
public:
    bool inspectorStrip = false;      // the strip under the track inspector (not the mixer): quieter, auto + group on one row
    bool sideColumn = false;          // (TODO 375) a strip of the left column (one or two): a short fader, no comments box - the height is the slots'
private:
    te::Track::Ptr currentTrack;      // an audio track, or a folder bus (293: the mixer's folder buses are full strips)
    bool isMaster = false, selected = false;
    ValueTree watched;

    FaderGang gang;
    MouseActions::TableSlider<Slider> fader;      // (307) clicks read through the mouse table
    ParamKnob pan;
    LevelMeter meter;
    Label dbLabel;
    UI::FlatButton muteB { "M" }, soloB { "S" }, recB { "R" };
    UI::FlatButton monoB { "Mono" }, phaseB { juce::CharPointer_UTF8 ("\xc3\x98") }, dimB { "Dim" }, streamB { "Stream" };
public:
    // the master's STREAM button: the mix / the analyzer to phones on the network (set by the main window)
    static inline std::function<void()> onStream;
    static inline std::function<bool()> isStreaming;
private:

    // (2026-12-26, mixer-39) more: the last row of a list that does not fit - what it and the rows after it would show
    struct Slot { Rectangle<int> area; te::Plugin::Ptr plugin; int slot = 0; bool isAdd = false, isInstrument = false; std::vector<te::Plugin::Ptr> more = {}; };
    struct Send { Rectangle<int> area; ReferenceCountedObjectPtr<te::AuxSendPlugin> plugin;      /* (review A3) */ int index = 0; String name, level; std::vector<te::Plugin::Ptr> more = {}; };
    Array<Slot> slotRects;
    Array<Send> sendRects;
    // compact (side / master) strip
    // the power switch for all of a strip's effects (Session.h toggleAllFx)
    struct BypassAllButton : public Button
    {
        BypassAllButton() : Button ("bypassAll") { setTooltip ("Bypass all plug-ins (click again: the same ones back on)"); }
        bool bypassed = false;
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat();
            if (over || down) { g.setColour (Colours::white.withAlpha (down ? 0.16f : 0.09f)); g.fillRoundedRectangle (r, 3.0f); }
            auto d = jmin (r.getWidth(), r.getHeight()) - 4.0f;
            auto c = r.withSizeKeepingCentre (d, d);
            auto ink = bypassed ? P().yellow : (over ? P().text : P().text2);
            Path arc; arc.addCentredArc (c.getCentreX(), c.getCentreY() + d * 0.04f, d * 0.40f, d * 0.40f, 0.0f,
                                         MathConstants<float>::pi * 0.22f, MathConstants<float>::pi * 1.78f, true);
            g.setColour (ink);
            g.strokePath (arc, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
            g.drawLine (c.getCentreX(), c.getY() + d * 0.02f, c.getCentreX(), c.getCentreY(), 1.4f);
        }
    };
    BypassAllButton bypassAllB;
    te::PluginList* fxList() { return project.getEditPtr() == nullptr ? nullptr : TrackHelpers::pluginListFor (project.getEdit(), isMaster ? nullptr : (te::Track*) currentTrack.get()); }
    void refreshBypassAll()
    {
        auto* l = fxList();
        const bool b = l != nullptr && TrackHelpers::allFxBypassed (*l);
        if (b != bypassAllB.bypassed) { bypassAllB.bypassed = b; bypassAllB.repaint(); repaint(); }
    }
    Rectangle<int> readoutsArea;      // master: measurements beside the fader

    UI::FlatButton fxBarB { "FX" }, trkPhaseB { juce::CharPointer_UTF8 ("\xc3\x98") }, inB { "IN" };
    ComboBox inputBox;
    Array<te::InputDeviceInstance*> inputChoices;
    Rectangle<int> listArea, greyBox, panLabelArea, dbArea, peakArea, bottomBox, outputRow;
    // master: loudness + reference
    UI::FlatButton abA { juce::CharPointer_UTF8 ("Mix") }, abB { juce::CharPointer_UTF8 ("Reference") }, matchB { "Level match" }, refB { "Ref" }, abCol { "AB" };
    ComboBox targetBox;
    int loudListen = 0;     // (Settings > Mixing > Loudness target changes the box too)
    Rectangle<int> lufsBox, refBox, lufsBarArea, specArea, phaseBox;

    void changeListenerCallback (ChangeBroadcaster*) override
    {
        auto& rp = ReferencePlayer::get();
        abA.setToggleState (! rp.isB(), dontSendNotification);
        abB.setToggleState (rp.isB(), dontSendNotification);
        abCol.setToggleState (rp.isB(), dontSendNotification);
        matchB.setToggleState (rp.levelMatch, dontSendNotification);
        refB.setButtonText (rp.getError().isNotEmpty() ? rp.getError() : rp.hasFile() ? rp.getFile().getFileNameWithoutExtension() : String (juce::CharPointer_UTF8 ("Choose reference\xe2\x80\xa6")));
        repaint();
    }

    void chooseReference()
    {
        auto fc = std::make_shared<FileChooser> ("Reference track", File::getSpecialLocation (File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a");
        fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [fc] (const FileChooser& c)
        {
            if (c.getResult().existsAsFile()) ReferencePlayer::get().choose (c.getResult());
        });
    }

    void showReferenceMenu()
    {
        PopupMenu m;
        auto& rp = ReferencePlayer::get();
        m.addItem (String (juce::CharPointer_UTF8 ("Choose Reference File\xe2\x80\xa6")), [this] { chooseReference(); });
        if (rp.hasFile())
        {
            if (rp.getRefLufs() > -70.0f) m.addSectionHeader ("Reference: " + String (rp.getRefLufs(), 1) + " LUFS integrated");
            m.addItem ("Remove Reference", [] { ReferencePlayer::get().clear(); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&refB));
    }

    float targetLufs() const
    {
        return loudTarget ? loudTarget() : targetOf (Prefs::choice ("loud.target"));
    }
    float shownTarget = 1.0f;
    // the box shows the target in use, also one that only the big meter window has ("-12 LUFS")
    void syncTarget()
    {
        const float t = targetLufs();
        if (t == shownTarget) return;
        shownTarget = t;
        int id = 0;
        for (int i = 0; i < 5; ++i) if (targetOf (i) == t) id = i + 1;
        targetBox.setSelectedId (id, dontSendNotification);
        if (id == 0) targetBox.setText (String (roundToInt (t)) + " LUFS", dontSendNotification);
        repaint();
    }

    static String lufsText (float v) { return v <= -70.0f ? String (CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e")) : String (v, 1); }

    //==============================================================================
    void layoutMaster()
    {
        slotRects.clear(); sendRects.clear();
        auto r = getLocalBounds().reduced (5, 5);
        if (project.getEditPtr() == nullptr) return;
        auto* list = TrackHelpers::pluginListFor (project.getEdit(), nullptr);
        if (list == nullptr) return;
        for (auto* c : std::initializer_list<Component*> { &fader, &pan, &meter, &dbLabel, &fxBarB, &monoB, &phaseB, &dimB, &streamB, &muteB,
                                                          &abA, &abB, &matchB, &refB, &abCol, &targetBox })
            c->setVisible (true);
        soloB.setVisible (false); recB.setVisible (false);

        bottomBox = r.removeFromBottom (20);
        r.removeFromBottom (4);

        // FX list (8 slots + output)
        const int rowH = 17;
        auto slots = TrackHelpers::fxSlots (*list);
        int lastSlot = slots.isEmpty() ? 0 : slots.getLast().first;
        int fxRows = jmax (4, lastSlot + 2);       // 8 to start; one free slot is always added after the last plugin
        // a short window: the fader and its meters keep at least 180 px; the LUFS block gives way first (down to
        // the numbers without the spectrum), then the FX list (to 4 rows), then the reference block hides
        // (at the smallest window size the fader had vanished and the blocks drew over each other)
        int lufsH = 226, refH = 82;
        {
            auto spare = [&] { return r.getHeight() - (fxRows * (rowH + 1) + 26) - 4 - 22 - 4 - 49 - lufsH - 5 - 36 - 5 - refH - 6 - 25 - 180; };
            if (spare() < 0) lufsH = jmax (112, lufsH + spare());
            if (spare() < 0) fxRows = jmax (4, fxRows + spare() / (rowH + 1));
            if (spare() < 0) refH = 0;
        }
        listArea = r.removeFromTop (fxRows * (rowH + 1) + 26);
        auto la = listArea.reduced (0, 3);          // (2026-12-26, design-38: on one edge with the rows under it)
        outputRow = la.removeFromBottom (17);
        la.removeFromBottom (3);
        for (int i = 1; i <= fxRows && la.getHeight() >= rowH; ++i)
        {
            Slot sl; sl.slot = i; sl.area = la.removeFromTop (rowH);
            for (auto& x : slots) if (x.first == i) sl.plugin = x.second;
            slotRects.add (sl);
            la.removeFromTop (1);
        }
        foldSlots (slots);
        r.removeFromTop (4);
        {
            auto fxRow = r.removeFromTop (18);
            bypassAllB.setVisible (true);
            bypassAllB.setBounds (fxRow.removeFromRight (24));
            fxRow.removeFromRight (3);
            fxBarB.setBounds (fxRow);
        }
        r.removeFromTop (4);

        // pan · MONO · Ø · DIM
        greyBox = r.removeFromTop (44);
        {
            auto gb = greyBox.reduced (5);
            auto knob = gb.removeFromLeft (40);
            panLabelArea = knob.removeFromBottom (10);
            pan.setBounds (knob.withSizeKeepingCentre (28, 28));
            gb.removeFromLeft (6);
            auto row = gb.withSizeKeepingCentre (gb.getWidth(), 22);
            auto w = row.getWidth() / 10;
            monoB.setBounds (row.removeFromLeft (w * 3 - 3)); row.removeFromLeft (3);
            phaseB.setBounds (row.removeFromLeft (w * 2 - 3)); row.removeFromLeft (3);
            dimB.setBounds (row.removeFromLeft (w * 2 - 3)); row.removeFromLeft (3);
            streamB.setBounds (row);
        }
        r.removeFromTop (5);

        // LUFS block
        lufsBox = r.removeFromTop (lufsH);
        targetBox.setBounds (lufsBox.reduced (6).removeFromTop (20).removeFromRight (118));
        r.removeFromTop (5);

        // phase scope under the spectrum: full goniometer when there is room, else just the correlation bar
        {
            auto room = r.getHeight() - refH - 6 - 14 - 240;
            int ph = room >= 120 ? jmin (168, room) : 36;
            phaseBox = r.removeFromTop (ph);
            r.removeFromTop (5);
        }

        // Reference A/B
        refBox = r.removeFromTop (refH);
        for (auto* c : std::initializer_list<Component*> { &abA, &abB, &matchB, &refB }) c->setVisible (refH > 0);
        if (refH > 0)
        {
            auto rb = refBox.reduced (6);
            auto top = rb.removeFromTop (16);
            matchB.setBounds (top.removeFromRight (86));
            rb.removeFromTop (4);
            auto ab = rb.removeFromTop (30);
            abA.setBounds (ab.removeFromLeft (ab.getWidth() / 2 - 2));
            ab.removeFromLeft (4);
            abB.setBounds (ab);
            rb.removeFromTop (4);
            refB.setBounds (rb.removeFromTop (20));
        }
        r.removeFromTop (6);

        // meters + fader, like a track channel: the peak meter (dBFS) on the left, the loudness meter (LUFS:
        // momentary + short-term) on the right; M / AB sit on the row above
        dbArea = r.removeFromTop (22);
        {
            auto top = dbArea;
            abCol.setBounds (top.removeFromRight (30).withSizeKeepingCentre (30, 18)); top.removeFromRight (3);
            muteB.setBounds (top.removeFromRight (26).withSizeKeepingCentre (26, 18)); top.removeFromRight (3);
            dbLabel.setBounds (top.removeFromLeft (56));
            peakArea = top;
        }
        r.removeFromTop (3);
        readoutsArea = {};
        auto main = r;
        const int side = (main.getWidth() - 30 - 8) / 2;
        meter.scaleW = 22.0f;
        meter.setBounds (main.removeFromLeft (side));
        main.removeFromLeft (4);
        fader.setBounds (main.removeFromLeft (30));
        main.removeFromLeft (4);
        lufsBarArea = main;
        changeListenerCallback (nullptr);
        repaint();
    }

    bool shownAsSelected = false;

    // modern phase / stereo panel: goniometer + correlation bar + width / balance read-outs
    void drawPhase (Graphics& g)
    {
        if (phaseBox.isEmpty()) return;
        auto& c = P();
        auto& ps = PhaseScope::get();
        g.setColour (Colours::black.withAlpha (0.22f)); g.fillRoundedRectangle (phaseBox.toFloat(), 6.0f);
        auto in = phaseBox.reduced (8, 6);
        auto corrColour = [&] (float v) { return v < 0.0f ? UI::vivid (c.red) : (v < 0.3f ? UI::vivid (c.yellow) : UI::vivid (c.green)); };

        // correlation bar: -1 (out of phase) ... 0 ... +1 (mono)
        auto drawBar = [&] (Rectangle<int> br)
        {
            auto bar = br.toFloat().withSizeKeepingCentre ((float) br.getWidth(), 6.0f);
            // a plain track; the part from the middle to the value is lit in the value's colour (red = out of phase)
            g.setColour (Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (bar, 3.0f);
            if (! ps.isIdle())
            {
                const float vx = bar.getX() + (jlimit (-1.0f, 1.0f, ps.correlation) + 1.0f) * 0.5f * bar.getWidth();
                g.setColour (corrColour (ps.correlation).withAlpha (0.8f));
                g.fillRect (jmin (vx, bar.getCentreX()), bar.getY(), std::abs (vx - bar.getCentreX()), bar.getHeight());
            }
            g.setColour (Colours::white.withAlpha (0.35f)); g.fillRect (bar.getCentreX() - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
            auto x = bar.getX() + (jlimit (-1.0f, 1.0f, ps.correlation) + 1.0f) * 0.5f * bar.getWidth();
            g.setColour (Colours::white);
            g.fillRoundedRectangle (Rectangle<float> (x - 2.0f, bar.getY() - 4.0f, 4.0f, bar.getHeight() + 8.0f), 2.0f);
        };

        auto top = in.removeFromTop (14);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (String (juce::CharPointer_UTF8 ("Phase")), top, Justification::centredLeft);
        // (2026-11-14, review DS5) no signal: a grey dash, not an orange "+0.00" that reads as a warning
        g.setColour (ps.isIdle() ? c.text3 : corrColour (ps.correlation)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawText (ps.isIdle() ? String (CharPointer_UTF8 ("\xe2\x80\x94")) : (ps.correlation >= 0 ? "+" : "") + String (ps.correlation, 2), top, Justification::centredRight);

        if (phaseBox.getHeight() < 80)
        {
            in.removeFromTop (2);
            drawBar (in.removeFromTop (12));
            return;
        }

        auto barRow = in.removeFromBottom (20);
        auto scale = barRow.removeFromBottom (8);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
        g.drawText ("-1", scale, Justification::centredLeft);
        g.drawText ("0", scale, Justification::centred);
        g.drawText ("+1", scale, Justification::centredRight);
        drawBar (barRow);
        in.removeFromBottom (4);

        // goniometer on the left (M up, S across, L / R on the diagonals), numbers on the right
        auto side = jmin (in.getHeight(), in.getWidth() - 70);
        auto scope = in.removeFromLeft (side).toFloat();
        in.removeFromLeft (8);
        auto ctr = scope.getCentre();
        auto rad = scope.getWidth() * 0.5f - 2.0f;
        g.setColour (c.text3.withAlpha (0.25f));
        g.drawEllipse (scope.reduced (2.0f), 1.0f);
        g.drawEllipse (scope.reduced (rad * 0.5f + 2.0f), 0.6f);
        g.drawLine (ctr.x, scope.getY() + 2, ctr.x, scope.getBottom() - 2, 0.8f);
        g.drawLine (scope.getX() + 2, ctr.y, scope.getRight() - 2, ctr.y, 0.8f);
        g.setColour (c.text3.withAlpha (0.15f));
        auto d = rad * 0.7071f;
        g.drawLine (ctr.x - d, ctr.y - d, ctr.x + d, ctr.y + d, 0.6f);
        g.drawLine (ctr.x + d, ctr.y - d, ctr.x - d, ctr.y + d, 0.6f);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
        g.drawText ("M", Rectangle<float> (ctr.x - 6, scope.getY() + 3, 12, 9), Justification::centred);
        g.drawText ("L", Rectangle<float> (ctr.x - d - 2, ctr.y - d - 2, 9, 9), Justification::centred);
        g.drawText ("R", Rectangle<float> (ctr.x + d - 7, ctr.y - d - 2, 9, 9), Justification::centred);

        // points: newest brightest, coloured by correlation
        auto k = rad / jmax (0.02f, ps.gain);
        auto col = corrColour (ps.correlation).interpolatedWith (UI::vivid (c.accent), 0.35f);
        for (int i = 0; i < PhaseScope::numPoints; ++i)
        {
            int idx = (ps.head + i) % PhaseScope::numPoints;
            auto x = ctr.x + ps.px[(size_t) idx] * k, y = ctr.y - ps.py[(size_t) idx] * k;
            auto dx = x - ctr.x, dy = y - ctr.y;
            if (dx * dx + dy * dy > rad * rad) continue;
            float age = (float) i / (float) PhaseScope::numPoints;
            g.setColour (col.withAlpha (0.15f + 0.7f * age));
            g.fillRect (x - 0.7f, y - 0.7f, 1.4f, 1.4f);
        }

        auto num = [&] (const String& label, const String& v, Colour vc)
        {
            auto rr = in.removeFromTop (30);
            g.setColour (vc); g.setFont (FontOptions (UI::fs (13.5f)));
            g.drawText (v, rr.removeFromTop (16), Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText (label, rr, Justification::topLeft);
        };
        num ("Correlation", ps.isIdle() ? String (CharPointer_UTF8 ("\xe2\x80\x94")) : String (ps.correlation, 2), ps.isIdle() ? c.text3 : corrColour (ps.correlation));
        num ("Width", String (roundToInt (ps.width * 100.0f)) + "%", c.text);
        auto b = ps.balance;
        num ("Balance", std::abs (b) < 0.3f ? String ("C") : String (b < 0 ? "L " : "R ") + String (std::abs (b), 1) + " dB", std::abs (b) > 3.0f ? UI::vivid (c.yellow) : c.text);
        if (ps.correlation < -0.05f && ! ps.isIdle())
        {
            g.setColour (c.redText); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText ("Out of phase", in.removeFromTop (12), Justification::centredLeft);
        }
    }

    void paintMaster (Graphics& g)
    {
        auto& c = P();
        g.fillAll (c.sidePanel);
        if (project.masterSelected)
        {
            // selected master: Quick FX and Alt+number work on it
            g.setColour (UI::vivid (c.accent).withAlpha (0.9f));
            g.drawRect (getLocalBounds(), 2);
        }
        auto light = ThemeManager::get().isLogicTheme();
        auto well = light ? c.bg0.withAlpha (0.55f) : c.bg0.darker (0.2f);

        ignoreUnused (well);
        paintSlotsAndSends (g);
        // (291) each part only when it is in what is being drawn: the read-outs repaint 24 times a second
        auto inClip = [&g] (Rectangle<int> r) { return ! r.isEmpty() && g.clipRegionIntersects (r.expanded (4)); };
        g.setColour (c.bg3); g.fillRoundedRectangle (outputRow.toFloat(), 4.0f);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText ("1 / 2", outputRow.reduced (6, 0), Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
        g.drawText ("Out", outputRow.reduced (6, 0), Justification::centredRight);

        g.setColour (light ? c.bg1.brighter (0.06f) : c.bg2);
        g.fillRoundedRectangle (greyBox.toFloat(), 4.0f);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (9.5f)));
        g.drawText (panText(), panLabelArea, Justification::centred);

        // ---- LUFS
        auto& lm = LoudnessMeter::get();
        auto target = targetLufs();
        auto colourFor = [&] (float v)
        {
            if (v <= -70.0f) return c.text3;
            if (v > target + 1.0f) return v > target + 3.0f ? c.redText : UI::vivid (c.yellow);
            return UI::vivid (c.green);
        };
        auto lb = lufsBox.toFloat();
        const bool lufsShown = inClip (lufsBox);
        if (lufsShown) { g.setColour (Colours::black.withAlpha (0.22f)); g.fillRoundedRectangle (lb, 6.0f); }
        auto in = lufsBox.reduced (8, 6);
        if (lufsShown) {
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (String (juce::CharPointer_UTF8 ("Short-term LUFS")), in.removeFromTop (16), Justification::centredLeft);
        g.setColour (colourFor (lm.shortTerm)); g.setFont (FontOptions (UI::fs (28.0f)));
        g.drawText (lufsText (lm.shortTerm), in.removeFromTop (32), Justification::centredLeft);
        auto grid = in.removeFromTop (60);
        auto cellW = grid.getWidth() / 3;
        auto cell = [&] (int i, const String& label, const String& v, Colour vc)
        {
            auto cr = Rectangle<int> (grid.getX() + (i % 3) * cellW, grid.getY() + (i / 3) * 30, cellW, 30);
            g.setColour (vc); g.setFont (FontOptions (UI::fs (13.5f)));
            g.drawText (v, cr.removeFromTop (16), Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText (label, cr, Justification::topLeft);
        };
        cell (0, "Momentary", lufsText (lm.momentary), c.text);
        cell (1, "Integrated", lufsText (lm.integrated), colourFor (lm.integrated));
        cell (2, "Range, LU", lm.lra <= -70.0f ? String (CharPointer_UTF8 ("\xe2\x80\x94")) : String (lm.lra, 1), c.text);
        cell (3, "True peak", lufsText (lm.truePeakDb), lm.truePeakDb > -1.0f ? c.redText : (lm.truePeakDb > -2.0f ? UI::vivid (c.yellow) : c.text));
        cell (4, "Correlation", String (lm.getCorrelation(), 2), lm.getCorrelation() < 0.0f ? c.redText : c.text);
        auto secs = (int) lm.seconds;
        cell (5, "Time", String (secs / 60) + ":" + String (secs % 60).paddedLeft ('0', 2), c.text);
        } else in.removeFromTop (16 + 32 + 60);

        // 1/3-octave spectrum analyzer (replaces the loudness history)
        specArea = in.getHeight() >= 40 ? in.reduced (0, 2) : Rectangle<int>();     // (no room in a short window)
        if (! specArea.isEmpty() && inClip (specArea)) drawSpectrum (g, specArea, false);

        if (inClip (phaseBox)) drawPhase (g);

        // ---- reference
        if (! refBox.isEmpty() && inClip (refBox))
        {
            g.setColour (light ? c.bg1.brighter (0.06f) : c.bg2);
            g.fillRoundedRectangle (refBox.toFloat(), 5.0f);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText ("Compare with", refBox.reduced (6).removeFromTop (16), Justification::centredLeft);
        }

        // ---- dB + peaks
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
        g.drawText ("L " + peakText (0) + "   R " + peakText (1), peakArea, Justification::centred);

        // measurements beside the fader (the column under M / AB): each a small card, label over value
        if (! readoutsArea.isEmpty() && inClip (readoutsArea))
        {
            auto ra = readoutsArea;
            auto txt = [] (float v, int dec = 1) { return v > -69.9f ? String (v, dec) : String ("-"); };
            const float pk = meter.getPeakDb(), tp = lm.truePeakDb, st = lm.shortTerm, in = lm.integrated;
            struct Cell { const char* label; String value; Colour col; };
            const Cell cells[] = {
                { "Peak", pk > -99.0f ? String (pk, 1) : String (CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e")), pk > -0.1f ? c.redText : (pk > -1.0f ? UI::vivid (c.yellow) : c.text) },
                { "True pk", txt (tp), tp > -1.0f ? c.redText : c.text },
                { "Short", txt (st), c.text },
                { "Integr.", txt (in), UI::vivid (Colour (0xff5aa0ff)) },
                { "Max M", txt (lm.maxMomentary), c.text },
                { "LRA", lm.lra > -69.9f ? String (lm.lra, 1) : String ("-"), c.text },
                { "PLR", (tp > -69.9f && in > -69.9f) ? String (tp - in, 1) : String ("-"), c.text },
            };
            for (auto& cl : cells)
            {
                if (ra.getHeight() < 30) break;
                auto cr = ra.removeFromTop (30).toFloat();
                ra.removeFromTop (4);
                g.setColour (light ? c.bg1.brighter (0.06f) : c.bg2); g.fillRoundedRectangle (cr, 4.0f);
                auto lr = cr.reduced (2.0f, 3.0f);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f)));
                g.drawText (cl.label, lr.removeFromTop (9.0f), Justification::centred, false);
                g.setColour (cl.col); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText (cl.value, lr, Justification::centred, false);
            }
        }

        // the loudness meter: momentary + short-term bars, a LUFS scale, the target line, values on top
        if (inClip (lufsBarArea))
        {
            auto la = lufsBarArea.toFloat();
            auto head = la.removeFromTop (12.0f);
            auto scale = la.removeFromRight (22.0f);
            la.removeFromBottom (2.0f);
            const float lo = -54.0f, hi = 0.0f;
            auto toY = [&] (float v) { return la.getBottom() - jlimit (0.0f, 1.0f, (v - lo) / (hi - lo)) * la.getHeight(); };
            const float bw = jmin (24.0f, (la.getWidth() - 3.0f) * 0.5f);
            auto mBar = la.removeFromLeft (bw); la.removeFromLeft (3.0f);
            auto sBar = la.removeFromLeft (bw);
            for (auto* bar : { &mBar, &sBar }) { g.setColour (c.bg0.darker (0.4f)); g.fillRoundedRectangle (*bar, 2.0f); }
            auto fillBar = [&] (Rectangle<float> bar, float v, Colour top, Colour bottom)
            {
                if (v <= lo) return;
                g.setGradientFill (ColourGradient (top, 0, bar.getY(), bottom, 0, bar.getBottom(), false));
                g.fillRoundedRectangle (bar.withTop (toY (v)), 2.0f);
            };
            fillBar (mBar, lm.momentary,  UI::vivid (Colour (0xff8fc4ff)), UI::vivid (Colour (0xff3b7fe0)));
            fillBar (sBar, lm.shortTerm,  UI::vivid (Colour (0xff5aa0ff)), UI::vivid (Colour (0xff2c6fd6)));
            if (lm.maxMomentary > lo) { g.setColour (c.text.withAlpha (0.8f)); g.fillRect (mBar.getX(), toY (lm.maxMomentary) - 0.5f, mBar.getWidth(), 1.0f); }
            g.setColour (UI::vivid (c.yellow)); g.fillRect (mBar.getX() - 2.0f, toY (target) - 1.0f, sBar.getRight() - mBar.getX() + 4.0f, 2.0f);
            g.setFont (FontOptions (UI::fs (9.5f)));
            for (float v : { -6.0f, -9.0f, -14.0f, -18.0f, -23.0f, -30.0f, -40.0f, -54.0f })
            {
                g.setColour (c.text3); g.drawText (String ((int) v), scale.withY (toY (v) - 5.0f).withHeight (10.0f), Justification::centredRight, false);
                g.setColour (c.line2.withAlpha (0.5f)); g.fillRect (sBar.getRight() + 1.0f, toY (v), 2.0f, 1.0f);
            }
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText ("M", mBar.withY (head.getY()).withHeight (head.getHeight()), Justification::centred, false);
            g.drawText ("S", sBar.withY (head.getY()).withHeight (head.getHeight()), Justification::centred, false);
            g.drawText ("LUFS", head, Justification::centredRight, false);
        }

        // name
        auto nb = bottomBox.toFloat();
        g.setColour (c.bg2); g.fillRoundedRectangle (nb, 3.0f);
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        g.drawText ("Master", bottomBox, Justification::centred);
    }
    ReferenceCountedObjectPtr<te::AuxSendPlugin> draggingSend, clickedSend;      // (clickedSend: pressed on its knob or number, not moved yet)
    bool sendMoved = false; int askSendToken = 0;
    te::Plugin::Ptr pressedPlugin;
    int dropHover = -1;
    float dragStartDb = 0;
    te::VolumeAndPanPlugin::Ptr volume;
    TrackHelpers::HeldParam heldVolume;

    te::Track* track() const { return currentTrack.get(); }
    te::AudioTrack* audioTrack() const { return dynamic_cast<te::AudioTrack*> (currentTrack.get()); }
    te::FolderTrack* folderBus() const { return dynamic_cast<te::FolderTrack*> (currentTrack.get()); }

    // classic empty slot: recessed, clearly clickable, number on the left, "+" on hover
    void paintEmptySlot (Graphics& g, Rectangle<int> area, bool hover)
    {
        auto& c = P();
        auto sr = area.toFloat();
        auto light = ThemeManager::get().isLogicTheme();
        g.setColour (hover ? c.accent.withAlpha (0.18f) : (light ? c.bg0.withAlpha (0.55f) : c.bg0.darker (0.25f)));
        g.fillRoundedRectangle (sr, 4.0f);
        if (hover) { g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold)); g.drawText ("+", area, Justification::centred); }
    }

    // the first insert slot after the last plugin (where a new one goes)
    int firstFreeSlot() const
    {
        int last = 0;
        for (auto& sl : slotRects) if (sl.plugin != nullptr && ! sl.isInstrument) last = jmax (last, sl.slot);
        return last + 1;
    }

    // a slot with nothing in it: only the column's ground; the next free one shows "+", the one under the mouse lights up
    void paintQuietSlot (Graphics& g, Rectangle<int> area, bool next, bool hover)
    {
        if (hover) { g.setColour (Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (area.toFloat(), 3.5f); }
        if (next || hover)
        {
            g.setColour (Colours::white.withAlpha (hover ? 0.9f : 0.45f)); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText ("+", area, Justification::centred);
        }
    }

    //==============================================================================
    // Console strip (F3 mixer): colour, inserts, sends, I/O, auto, group, pan, I/R, S/M,
    // fader with dB scale + meter with scale, level read-out, name, delay comp, comments, colour
    ConsoleFaderLook consoleLook;
    ComboBox autoBox, groupBox;
    struct OutputField : public UI::FlatButton       // (2026-12-26, design-38: a field like Input, Automation and Group beside it, not a bold button)
    {
        using UI::FlatButton::FlatButton;
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (P().bg3.withMultipliedAlpha (0.8f).brighter (over ? 0.10f : 0.0f)); g.fillRoundedRectangle (r, 4.0f);
            Path p; const float ax = (float) getWidth() - 8.0f, ay = (float) getHeight() * 0.5f;
            p.startNewSubPath (ax - 2.5f, ay - 1.2f); p.lineTo (ax, ay + 1.3f); p.lineTo (ax + 2.5f, ay - 1.2f);
            g.setColour (Colours::white.withAlpha (0.5f)); g.strokePath (p, PathStrokeType (1.2f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (Colours::white.withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (9.5f)));
            g.drawText (getButtonText(), getLocalBounds().withTrimmedLeft (8).withTrimmedRight (14), Justification::centredLeft, true);
        }
    };
    OutputField outB { "Master" };
    TextEditor commentEd;
    String cLblInsText;
    int lcdKey = 0x7fffffff;
    Rectangle<int> cColTop, cIconRow, cColBot, cLblIns, cLblSends, cLblIO, cLblAuto, cPanLcd, cLevelLcd, cTypeRow, cNameRow, cFaderScale, cMeterScale, cMeterBox;      // (2026-12-26, mixer-44: the delay box had no place, yet it was worked out every second)

    void refreshConsole()
    {
        auto t = track();
        if (t == nullptr) return;
        refreshInputs();
        const te::AutomationMode modes[] = { te::AutomationMode::read, te::AutomationMode::touch, te::AutomationMode::latch, te::AutomationMode::write };
        for (int i = 0; i < 4; ++i) if (t->automationMode.get() == modes[i]) autoBox.setSelectedItemIndex (i, dontSendNotification);
        groupBox.setSelectedId (Groups::groupOf (*t) + 1, dontSendNotification);
        // quiet unless something is set: Read and No Group in grey; Touch orange, Latch violet, Write red; a group in its colour
        {
            const Colour modeCols[] = { Colours::white.withAlpha (0.62f), Colour (0xffff7329), Colour (0xffb47cff), Colour (0xffff5a52) };
            autoBox.setColour (ComboBox::textColourId, modeCols[jlimit (0, 3, autoBox.getSelectedItemIndex())]);
            auto grp = Groups::groupOf (*t);
            groupBox.setColour (ComboBox::textColourId, grp > 0 ? Groups::colour (grp) : Colours::white.withAlpha (0.62f));
        }
        if (auto ft = folderBus())        // a folder bus goes to the folder it is in, or the master
        {
            auto* parent = ft->getParentFolderTrack();
            outB.setButtonText (parent != nullptr ? parent->getName() : String ("Master"));
            outB.setTooltip ("Output: a folder bus goes to the folder it is in, or the master");
        }
        else
        {
            outB.setButtonText (outputTargetName (*audioTrack()));
        }
        auto cm = t->state.getProperty ("maxComment").toString();
        if (cm != commentEd.getText()) commentEd.setText (cm, false);
    }

    void showOutputMenu()
    {
        auto t = audioTrack(); if (t == nullptr) return;      // (a folder bus: fixed - into its folder or the master)
        te::AudioTrack::Ptr keep (t);
        PopupMenu m;
        auto* cur = t->getOutput().getDestinationTrack();
        m.addItem (defaultTargetName (*t), true, goesToMaster (*t), [this, keep] { keep->edit.getUndoManager().beginNewTransaction ("Track output"); keep->getOutput().setOutputToDefaultDevice (false); refreshConsole(); });
        if (cur == nullptr && ! goesToMaster (*t)) m.addItem (outputTargetName (*t), false, true, [] {});
        for (auto o : te::getAudioTracks (project.getEdit()))
            if (o != t && ! o->getOutput().feedsInto (t))       // (2026-12-24: also not in a longer circle: silence, and a crash with Solo)
            {
                te::AudioTrack::Ptr dst (o);
                m.addItem (String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + o->getName(), true, cur == o, [this, keep, dst] { keep->edit.getUndoManager().beginNewTransaction ("Track output"); keep->getOutput().setOutputToTrack (dst.get()); refreshConsole(); });
            }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&outB));
    }

    // rows every console strip shows (the same on all strips, so they line up): enough for the strip with the most
    // plugins / sends, plus one free row for the "+"
    static void usedRows (te::Edit& e, int& fx, int& sends)
    {
        fx = sends = 0;
        for (auto t : te::getAllTracks (e))        // (2026-12-26, c4-14: the folder buses too)
        {
            if (TrackHelpers::faderOf (*t) == nullptr) continue;
            auto sl = TrackHelpers::fxSlots (t->pluginList);
            if (! sl.isEmpty()) fx = jmax (fx, sl.getLast().first);
            int n = 0; for (auto p : t->pluginList.getPlugins()) if (dynamic_cast<te::AuxSendPlugin*> (p)) ++n;
            sends = jmax (sends, n);
        }
    }
    static std::pair<int, int> consoleRows (te::Edit& e)
    {
        int fx = 0, sends = 0;
        usedRows (e, fx, sends);
        return { jlimit (3, 16, fx + 1), jlimit (5, 12, sends + 1) };       // (user 2026-12-27 00:50: two send rows were too few)
    }
    std::pair<int, int> laidRows { -1, -1 };
public:
    std::function<void()> onRowsChanged;       // (c4-12) laid out with another number of rows
    // the names of the rows for the mixer's left column: the text and the middle of its row
    std::vector<std::pair<String, int>> rowNames() const
    {
        std::vector<std::pair<String, int>> v;
        if (slotRects.isEmpty() || cLblIns.isEmpty()) return v;
        v.push_back ({ "Instrument", cLblIns.getBottom() + 8 });
        for (auto& s : slotRects) if (! s.isInstrument) { v.push_back ({ "Audio FX", s.area.getCentreY() }); break; }
        if (! sendRects.isEmpty()) v.push_back ({ "Sends", sendRects.getReference (0).area.getCentreY() });
        v.push_back ({ "Input", inputBox.getBounds().getCentreY() }); v.push_back ({ "Output", outB.getBounds().getCentreY() });
        v.push_back ({ "Automation", autoBox.getBounds().getCentreY() }); v.push_back ({ "Group", groupBox.getBounds().getCentreY() });
        v.push_back ({ "Pan", pan.getBounds().getCentreY() }); v.push_back ({ "dB", cLevelLcd.getCentreY() });
        v.push_back ({ "Rec / In / Phase", recB.getBounds().getCentreY() });
        v.push_back ({ "Mute / Solo", muteB.getBounds().getCentreY() }); v.push_back ({ "Name", cNameRow.getCentreY() });
        return v;
    }
private:

    void layoutConsole()
    {
        slotRects.clear(); sendRects.clear();
        auto r = getLocalBounds().reduced (4, 2);
        if (project.getEditPtr() == nullptr || currentTrack == nullptr) return;
        const int rowH = 16, ctl = 16;

        // ---- from the bottom up: name, comments (tall windows), M S, R I, fader, dB boxes, pan, group, auto, out, in
        cColTop = r.removeFromTop (3); r.removeFromTop (6);
        cColBot = {}; cTypeRow = {}; cLblIns = cLblSends = cLblIO = cLblAuto = cPanLcd = {};
        dbLabel.setVisible (false);
        cNameRow = r.removeFromBottom (22).expanded (4, 0).withBottom (getHeight()); r.removeFromBottom (5);
        bool roomy = r.getHeight() > 900 && ! sideColumn;
        if (roomy) { commentEd.setVisible (true); commentEd.setBounds (r.removeFromBottom (30)); r.removeFromBottom (5); }
        else commentEd.setVisible (false);
        {
            auto row = r.removeFromBottom (19); row = row.withSizeKeepingCentre (jmin (row.getWidth(), 112), 19); auto w = row.getWidth() / 2;
            muteB.setBounds (row.removeFromLeft (w).reduced (2, 0)); soloB.setBounds (row.reduced (2, 0));
        }
        r.removeFromBottom (3);
        {
            // (user 2026-12-22) with the polarity button: record, input, phase
            const bool phase = style != Style::master && volume != nullptr;
            trkPhaseB.setVisible (phase);
            auto row = r.removeFromBottom (18); row = row.withSizeKeepingCentre (jmin (row.getWidth() - (phase ? 2 : 14), 112), 18); auto w = row.getWidth() / (phase ? 3 : 2);
            recB.setBounds (row.removeFromLeft (w).reduced (phase ? 1 : 2, 0));
            if (phase) { inB.setBounds (row.removeFromLeft (w).reduced (1, 0)); trkPhaseB.setBounds (row.reduced (1, 0)); }
            else inB.setBounds (row.reduced (2, 0));
        }
        r.removeFromBottom (6);
        // the fader: compact (Logic's height), the rest of the strip stays free above the controls
        // (2026-12-22) the slots take only the rows in use (one count for all strips), the fader stays short
        // (user 20:49: "aren't the faders too long?"); the height that is left goes to the slots
        const auto wanted = consoleRows (project.getEdit());
        const int topNeeds = 11 + (rowH + 2) * (1 + wanted.first) + 4 + 11 + (rowH + 2) * wanted.second, between = 6 + 16 + 5 + 42 + 12 + 6 + 4 * (ctl + 2) + 6;
        auto faderZone = r.removeFromBottom (jlimit (150, sideColumn ? 150 : 210, r.getHeight() - between - topNeeds));
        r.removeFromBottom (6);
        cLevelLcd = r.removeFromBottom (16); r.removeFromBottom (5);
        // (user 2026-11-12 20:50) no track icon over the pan any more; the pan knob a little bigger (32 -> 40)
        cPanLcd = r.removeFromBottom (12);          // (2026-12-26, mixer-25) the pan's value under its knob: click = type it
        pan.setBounds (r.removeFromBottom (42).withSizeKeepingCentre (40, 40)); r.removeFromBottom (6);
        cIconRow = {};
        if (inspectorStrip)
        {
            // the track inspector's strip: automation mode and group side by side on one row
            auto row = r.removeFromBottom (ctl); r.removeFromBottom (2);
            autoBox.setBounds (row.removeFromLeft (row.getWidth() / 2 - 1)); row.removeFromLeft (2);
            groupBox.setBounds (row);
        }
        else
        {
            groupBox.setBounds (r.removeFromBottom (ctl)); r.removeFromBottom (2);
            autoBox.setBounds (r.removeFromBottom (ctl)); r.removeFromBottom (2);
        }
        outB.setBounds (r.removeFromBottom (ctl)); r.removeFromBottom (2);
        inputBox.setBounds (r.removeFromBottom (ctl)); r.removeFromBottom (6);

        // ---- the strip under the inspector has its plug-in and send slots, as every mixer strip (user 2026-11-10 20:29;
        // 2026-11-12 23:54: back again - the inspector's own chain / sends cards are the ones taken out)
        {
            // ---- from the top: icon, inserts, sends (row counts shared by all strips), down against the controls
            // (user 2026-12-22 23:38: "our mixer is good, only the plug-in slots have to be there") the free height is filled with
            // empty insert slots, the same number on every strip; what is left under one row stays at the top
            const int moreRows = jmax (0, (r.getHeight() - topNeeds - 6) / (rowH + 2));
            if (const int over = r.getHeight() - topNeeds - 6 - moreRows * (rowH + 2); over > 0) r.removeFromTop (over);
            auto slots = TrackHelpers::fxSlots (currentTrack->pluginList);
            const auto before = std::exchange (laidRows, consoleRows (project.getEdit()));
            if (before != laidRows && onRowsChanged) onRowsChanged();
            // (user 2026-12-28, TODO 375: many plug-in rows AND many send rows) of the free rows two go to the inserts, one to the sends
            // (all the rows of the strip together: a third for the sends, never fewer than the sends in use + 1 or four; the rest inserts)
            int fxRows = 0, sendRows = 0;
            {
                int fxUsedNow = 0, sendsUsedNow = 0;
                usedRows (project.getEdit(), fxUsedNow, sendsUsedNow);
                const int total = laidRows.first + laidRows.second + moreRows;
                sendRows = jmax (jmax (4, sendsUsedNow + 1), total / 3);
                fxRows = jmax (laidRows.first, total - sendRows);
            }
            {
                // (user 2026-11-12 23:35) too few rows fit under the inspector: the slots ran over the input box. (2026-12-26, mixer-39: in a
                // low mixer window too; what does not fit is in the last row's "more") (user 2026-12-27 00:50) the empty rows go first, of the
                // inserts and the sends by turns: the sends went alone, down to one or two
                const int avail = r.getHeight() - 11 - 11 - 4 - (rowH + 2);
                int fxUsed = 0, sendsUsed = 0;
                usedRows (project.getEdit(), fxUsed, sendsUsed);
                while ((fxRows + sendRows) * (rowH + 2) > avail && fxRows + sendRows > 2)
                {
                    const int fxSpare = fxRows - jmax (3, fxUsed + 1), sendSpare = sendRows - jmax (3, sendsUsed + 1);
                    if (fxSpare > 0 || sendSpare > 0) { if (fxSpare >= sendSpare) --fxRows; else --sendRows; }
                    else if (fxRows > sendRows) --fxRows; else --sendRows;
                }
            }
            cLblIns = r.removeFromTop (11);   // small section names, as on Logic's inspector strip
            cLblInsText = TrackHelpers::isInstrumentTrack (*currentTrack) ? "Inst / FX" : "Audio FX";
            bypassAllB.setVisible (TrackHelpers::hasFx (currentTrack->pluginList));
            bypassAllB.setBounds (cLblIns.withLeft (cLblIns.getRight() - 16).withSizeKeepingCentre (16, 15));
            refreshBypassAll();
            {
                // the instrument row is always there (empty on audio tracks) so the inserts line up across strips
                Slot sl; sl.area = r.removeFromTop (rowH); sl.plugin = TrackHelpers::findInstrument (currentTrack.get()); sl.isInstrument = true; sl.slot = 0;
                if (sl.plugin != nullptr) slotRects.add (sl);
                r.removeFromTop (2);
            }
            for (int i = 1; i <= fxRows; ++i)
            {
                Slot sl; sl.slot = i; sl.area = r.removeFromTop (rowH);
                for (auto& x : slots) if (x.first == i) sl.plugin = x.second;
                slotRects.add (sl); r.removeFromTop (2);
            }
            foldSlots (slots);
            r.removeFromTop (4);
            cLblSends = r.removeFromTop (11);
            {
                int idx = 0, total = 0;
                for (auto p : currentTrack->pluginList.getPlugins()) if (dynamic_cast<te::AuxSendPlugin*> (p) != nullptr) ++total;
                for (auto p : currentTrack->pluginList.getPlugins())
                    if (auto send = dynamic_cast<te::AuxSendPlugin*> (p))
                    {
                        if (total > sendRows && idx >= sendRows - 1)        // (2026-12-26, mixer-39)
                        {
                            if (idx == sendRows - 1) { Send last; last.area = r.removeFromTop (rowH); last.index = idx++; sendRects.add (last); r.removeFromTop (2); }
                            sendRects.getReference (sendRects.size() - 1).more.push_back (p);
                            continue;
                        }
                        Send sd; sd.area = r.removeFromTop (rowH); sd.plugin = send; sd.index = idx++;
                        sd.name = sendTargetName (project.getEdit(), send->getBusNumber());
                        sd.level = UI::dbToString (send->getGainDb());
                        sendRects.add (sd); r.removeFromTop (2);
                    }
                while (idx < sendRows) { Send sd; sd.area = r.removeFromTop (rowH); sd.index = idx++; sendRects.add (sd); r.removeFromTop (2); }
            }

        }

        // fader zone: lines | fader | the meter's numbers | meter
        auto z = faderZone;
        auto groupW = 8 + 26 + 20 + 14;
        z = z.withSizeKeepingCentre (jmin (z.getWidth(), groupW), z.getHeight());
        cFaderScale = z.removeFromLeft (8);
        fader.setBounds (z.removeFromLeft (26));
        auto scale = z.removeFromLeft (20);
        cMeterBox = z.removeFromLeft (14).reduced (0, 16);
        meter.showScale = false;
        meter.setBounds (cMeterBox);
        cMeterScale = scale.withY (cMeterBox.getY()).withHeight (cMeterBox.getHeight());
        repaint();
    }

    // (2026-12-26, mixer-39) plug-ins after the last row that fits: that row becomes "+3 more" and a click lists them
    void foldSlots (const Array<std::pair<int, te::Plugin::Ptr>>& slots)
    {
        if (slotRects.isEmpty()) return;
        auto& last = slotRects.getReference (slotRects.size() - 1);
        if (last.isInstrument) return;
        std::vector<te::Plugin::Ptr> hidden;
        for (auto& x : slots) if (x.first > last.slot) hidden.push_back (x.second);
        if (hidden.empty()) return;
        if (last.plugin != nullptr) hidden.insert (hidden.begin(), last.plugin);
        last.more = std::move (hidden); last.plugin = nullptr;
    }
    static void paintMoreRow (Graphics& g, Rectangle<int> area, int n)
    {
        g.setColour (P().bg3); g.fillRoundedRectangle (area.toFloat(), 3.5f);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText ("+" + String (n) + " more", area, Justification::centred, false);
    }
    void showMorePlugins (const std::vector<te::Plugin::Ptr>& list)
    {
        PopupMenu m;
        for (auto& p : list)
        {
            PopupMenu s;
            s.addItem ("Open", [p] { TrackHelpers::openWhenReady (p, 0); });
            s.addItem (p->isEnabled() ? "Bypass" : "Enable", [p] { p->edit.getUndoManager().beginNewTransaction (p->isEnabled() ? "Bypass plugin" : "Plugin on"); p->setEnabled (! p->isEnabled()); });
            s.addItem ("Remove", [p] { p->edit.getUndoManager().beginNewTransaction ("Delete plugin " + p->getName()); p->deleteFromParent(); });
            m.addSubMenu (p->getName() + (p->isEnabled() ? "" : "  (off)"), s);
        }
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Add a plugin\xe2\x80\xa6")), [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->addPluginAfter(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void addPluginAfter()
    {
        if (! onEmptySlotClicked || project.getEditPtr() == nullptr) return;
        auto* t = isMaster ? nullptr : currentTrack.get();
        if (t != nullptr || isMaster) onEmptySlotClicked (t, TrackHelpers::nextSlot (project.getEdit(), t), this);
    }
    void showMoreSends (const std::vector<te::Plugin::Ptr>& list)
    {
        PopupMenu m;
        for (auto& p : list)
            if (auto* s = dynamic_cast<te::AuxSendPlugin*> (p.get()))
                m.addItem (Buses::letter (s->getBusNumber()) + "  " + sendTargetName (s->edit, s->getBusNumber()) + "   " + UI::dbToString (s->getGainDb()) + " dB", [p, sp = SafePointer<ChannelStrip> (this)]
                { if (auto* s2 = dynamic_cast<te::AuxSendPlugin*> (p.get()); s2 != nullptr && sp != nullptr) sp->showSendMenu (s2); });
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Add a send\xe2\x80\xa6")), [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->showAddSendMenu(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void paintConsole (Graphics& g)
    {
        auto& c = P();
        auto b = getLocalBounds().toFloat();
        auto col = currentTrack ? TrackHelpers::colourOf (*currentTrack) : c.bg4;
        const bool greyTheme = ThemeManager::get().isLogicTheme();
        {
            // the strip: Logic's greys (#4b4b4b on the #535353 mixer / #1d1d1d on #171717), a little light at the top,
            // hairline separators; the selected strip is a shade lighter with a light edge
            auto top = greyTheme ? Colour (0xff525252) : Colour (0xff202020);          // (dark: one flat tone, no gradient)
            auto bot = greyTheme ? Colour (0xff474747) : Colour (0xff202020);
            if (selected) { top = greyTheme ? top.brighter (0.10f) : Colour (0xff292929); bot = greyTheme ? bot.brighter (0.10f) : Colour (0xff292929); }
            g.setGradientFill (ColourGradient (top, 0, 0, bot, 0, b.getBottom(), false));
            g.fillRect (b);
            g.setColour (Colours::black.withAlpha (greyTheme ? 0.35f : 0.6f)); g.fillRect (b.getRight() - 1.0f, 0.0f, 1.0f, b.getHeight());
            g.setColour (Colours::white.withAlpha (greyTheme ? 0.07f : 0.04f)); g.fillRect (b.getX(), 0.0f, 1.0f, b.getHeight());
            if (selected && greyTheme) { g.setColour (Colours::white.withAlpha (0.25f)); g.drawRect (UI::crisp (b, 1.0f), 1.0f); }
        }
        if (! inspectorStrip) { g.setColour (col); g.fillRect (cColTop.toFloat().withX (0).withWidth (b.getWidth())); }
        auto inClip = [&g] (Rectangle<int> r, int mx = 4, int my = 4) { return ! r.isEmpty() && g.clipRegionIntersects (r.expanded (mx, my)); };
        if (! cIconRow.isEmpty() && currentTrack != nullptr && inClip (cIconRow))
            TrackIcons::drawTile (g, TrackIcons::keyFor (*currentTrack), cIconRow.toFloat().withSizeKeepingCentre (26.0f, 20.0f), col);
        {
            g.setColour (P().text3.withAlpha (0.85f)); g.setFont (FontOptions (UI::fs (9.5f)));
            // (in the mixer the names stand once, in the column on the left: MixerView)
            if (style == Style::mixer && ! inspectorStrip) {}
            else if (! cLblIns.isEmpty())   g.drawText (cLblInsText, cLblIns.withTrimmedLeft (2), Justification::centredLeft, true);
            if ((style != Style::mixer || inspectorStrip) && ! cLblSends.isEmpty()) g.drawText ("Sends", cLblSends.withTrimmedLeft (2), Justification::centredLeft, true);
        }
        paintSlotsAndSends (g);

        auto box = [&] (Rectangle<float> r)
        {
            g.setColour (Colours::black.withAlpha (greyTheme ? 0.42f : 0.55f)); g.fillRoundedRectangle (r, 4.0f);
        };
        // dB boxes under the pan: fader level | peak (green, yellow near 0, red over)
        if (inClip (cLevelLcd))
        {
            auto lr = cLevelLcd.toFloat();
            auto left = lr.removeFromLeft (lr.getWidth() * 0.5f - 1.5f); lr.removeFromLeft (3.0f);
            box (left); box (lr);
            g.setFont (FontOptions (UI::fs (10.5f)).withStyle ("Regular"));
            g.setColour (c.text);
            if (volume) g.drawText (UI::dbToString (volume->getVolumeDb()), left, Justification::centred);
            auto pk = meter.getPeakDb();
            g.setColour (pk > 0.0f ? Colour (0xffff5a4e) : pk > -3.0f ? Colour (0xffff8a3d) : Colour (0xff3fc470));
            if (pk > -99.0f) g.drawText (String (pk, 1), lr, Justification::centred);      // (silent: an empty box)
        }

        // (2026-12-26, mixer-25) the pan's value, small under the knob
        if (inClip (cPanLcd))
        {
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (9.0f)));
            g.drawText (panText(), cPanLcd, Justification::centred, false);
        }

        // the fader's scale: short lines only, 0 dB longer (the level itself stands in the box above)
        if (inClip (cFaderScale.getUnion (fader.getBounds().withWidth (1)), 8, 8))
            for (float db : { 6.0f, 3.0f, 0.0f, -3.0f, -6.0f, -9.0f, -12.0f, -15.0f, -20.0f, -30.0f, -40.0f, -60.0f })
            {
                const float y = std::round ((float) fader.getY() + (float) fader.getPositionOfValue (te::decibelsToVolumeFaderPosition (db)));
                const bool unity = db == 0.0f;
                const float w = unity ? 9.0f : 6.0f;
                g.setColour (Colours::white.withAlpha (unity ? 0.8f : 0.28f));
                g.fillRect ((float) cFaderScale.getRight() + 2.0f - w, y - 0.5f, w, 1.0f);
            }
        // the meter's numbers, between the fader and the meter
        g.setFont (FontOptions (UI::fs (9.5f)));
        const int mticks[] = { 0, 3, 6, 9, 12, 15, 18, 24, 30, 36, 42, 48, 60 };
        auto mb = cMeterBox.toFloat();
        float lastM = -100.0f;
        if (inClip (cMeterScale, 6, 8))
            for (auto d : mticks)
            {
                const float y = LevelMeter::dbToY ((float) -d, mb);
                if (y - lastM < 10.5f) continue;
                lastM = y;
                g.setColour (c.text2.withAlpha (d == 0 ? 1.0f : 0.75f));
                g.drawText (String (d), Rectangle<float> ((float) cMeterScale.getX(), y - 5.0f, (float) cMeterScale.getWidth() - 3.0f, 10.0f), Justification::centredRight);
            }

        // name block in the track colour across the strip's foot
        if (inClip (cNameRow))
        {
            auto nr = cNameRow.toFloat();
            if (inspectorStrip)
            {
                // the track inspector: just the name on the strip's own grey
                g.setColour (P().text);
            }
            else
            {
                g.setColour (col); g.fillRect (nr);
                g.setColour (col.getPerceivedBrightness() > 0.68f ? Colour (0xff141414) : Colours::white);
            }
            g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText (getName(), nr.reduced (4, 0), Justification::centred, true);
        }
    }

    void bindVolume (te::VolumeAndPanPlugin& vp)
    {
        volume = &vp;
        fader.setRange (0.0, 1.0, 0.0);
        fader.setValue (vp.getSliderPos(), dontSendNotification);
        fader.onValueChange = [this] { if (volume) { volume->setSliderPos ((float) fader.getValue()); if (auto t = track()) gang.moved (*t); TrackHelpers::forgetMuteLevel (*volume); updateDb(); } };
        // each fader move is one undo step (Cmd+Z / Shift+Cmd+Z)
        fader.onDragStart = [this]
        {
            if (project.getEditPtr() == nullptr) return;
            project.getEdit().getUndoManager().beginNewTransaction ("Fader");
            if (volume) heldVolume.begin (volume->volParam.get());        // (2026-12-26, arrange-12)
            if (auto t = track()) gang.begin (project, *t);               // (2026-12-26, mixer-26: the other selected tracks)
        };
        fader.onDragEnd = [this] { gang.end(); heldVolume.end(); };
        fader.setDoubleClickReturnValue (true, te::decibelsToVolumeFaderPosition (0.0f));
        pan.bind (vp.panParam.get());
        updateDb();
    }

    void updateDb()
    {
        if (volume) dbLabel.setText (UI::dbToString (volume->getVolumeDb()), dontSendNotification);
    }

public:
    void shotDim() { setMonitorMode (dimB, 3); }      // (logictest)
private:
    void setMonitorMode (UI::FlatButton& b, int mode)
    {
        b.setToggleState (! b.getToggleState(), dontSendNotification);
        auto& edit = project.getEdit();
        auto& list = edit.getMasterPluginList();
        // monitoring utilities live in a dedicated, non-rendered utility plugin
        {
            // Mono / phase / dim live in a monitor-only plugin at the very end of the master chain
            if (list.findFirstPluginOfType<MonitorPlugin>() == nullptr)
                if (auto mp = edit.getPluginCache().createNewPlugin (MonitorPlugin::xmlTypeName, {}))
                    list.insertPlugin (mp, -1, nullptr);
            if (mode == 1) MonitorPlugin::mono = b.getToggleState();
            if (mode == 2) MonitorPlugin::polarity = b.getToggleState();
            // (2026-12-24) it moved the master fader itself: saved with the song, rendered 20 dB down, and a fader touched while dimmed jumped back
            if (mode == 3) MonitorPlugin::dimGain = b.getToggleState() ? Decibels::decibelsToGain (-(float) Prefs::number ("mix.dimDb")) : 1.0f;
        }
        updateDb();
    }

    void toggleArm()
    {
        if (auto t = track())
        {
            auto& edit = project.getEdit();
            bool armed = false;
            for (auto in : edit.getAllInputDevices())
                if (te::isOnTargetTrack (*in, *t, 0))
                    armed = armed || in->isRecordingEnabled (t->itemID);

            if (auto* at = audioTrack(); ! armed && (at == nullptr || ! TrackHelpers::giveInputForArm (*at))) { refreshButtons(); return; }       // (2026-12-26, midi-1)

            for (auto in : edit.getAllInputDevices())
                if (te::isOnTargetTrack (*in, *t, 0))
                    in->setRecordingEnabled (t->itemID, ! armed);

            refreshButtons();
        }
    }

    void refreshButtons()
    {
        if (auto t = track())
        {
            muteB.setToggleState (t->isMuted (false), dontSendNotification);
            soloB.setToggleState (t->isSolo (false), dontSendNotification);
            bool armed = false;
            for (auto in : project.getEdit().getAllInputDevices())
                if (te::isOnTargetTrack (*in, *t, 0))
                    armed = armed || in->isRecordingEnabled (t->itemID);
            recB.setToggleState (armed, dontSendNotification);
        }
        muteB.onColour = P().mute; soloB.onColour = P().solo; recB.onColour = P().rec;
    }

    void layout()
    {
        if (style != Style::mixer) { layoutCompact(); return; }
        layoutConsole();
    }

    void showPluginMenu (te::Plugin::Ptr plugin, int slot)
    {
        PopupMenu m;
        auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get());
        if (ext != nullptr && ext->isMissing())
        {
            auto err = ext->getLoadError();
            m.addSectionHeader (! ext->isProcessingEnabled() ? String ("The track is off: its plug-ins are not loaded")
                                                             : err.isNotEmpty() ? err.substring (0, 60) : String ("Plug-in not loaded"));
        }
        m.addItem ("Open", [plugin] { TrackHelpers::openWhenReady (plugin, 0); });
        if (ext != nullptr)
            m.addItem ("Generic Controls (if the plug-in window stays blank)", [plugin] { showGenericControls (plugin); });     // (dsp-20: the same window as from the plug-in's own menu)
        if (ext != nullptr)
            m.addItem ("Reload Plug-in", [this, plugin]
            {
                if (auto e = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                {
                    e->forceFullReinitialise();
                    repaint();
                }
            });
        m.addItem (plugin->isEnabled() ? "Bypass" : "Enable", [plugin] { plugin->setEnabled (! plugin->isEnabled()); });

        PopupMenu sc;
        sc.addItem ("None", [plugin] { plugin->setSidechainSourceID ({}); });
        for (auto t : te::getAudioTracks (project.getEdit()))
            if (t != currentTrack.get())
                sc.addItem (t->getName(), true, plugin->getSidechainSourceID() == t->itemID,
                            [plugin, id = t->itemID, this] { plugin->setSidechainSourceID (id); plugin->guessSidechainRouting(); triggerAsyncUpdate(); });
        m.addSubMenu ("Side Chain", sc);

        PopupMenu move;
        for (int i = 1; i <= 16; ++i)
            move.addItem ("Slot " + String (i), i != slot, i == slot, [this, plugin, i]
            {
                auto* t = isMaster ? nullptr : (te::Track*) currentTrack.get();
                if (plugin->getOwnerTrack() != t && ! isMaster) return;        // (another track is shown here by now)
                project.getEdit().getUndoManager().beginNewTransaction ("Move " + plugin->getName());      // (2026-12-26, session-33)
                plugin->removeFromParent();
                TrackHelpers::insertAtSlot (project.getEdit(), t, plugin, i);
            });
        m.addSubMenu ("Move to Slot", move);
        m.addItem (String (CharPointer_UTF8 ("Add a plug-in\xe2\x80\xa6")), [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->addPluginAfter(); });      // (2026-12-26, c4-11: a low strip that is full has no "+" row)
        m.addSeparator();
        m.addItem ("Remove", [plugin] { plugin->edit.getUndoManager().beginNewTransaction ("Remove " + plugin->getName()); TrackHelpers::leavePair (*plugin, &plugin->edit.getUndoManager()); plugin->deleteFromParent(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    // the send knob: its own round control right of the row (as in Logic's mixer)
    // (2026-11-14 16:10, the user's screenshot: the knobs of A / B ran over each other and off the strip) the knob stays
    // inside its own row: at most the row's height less 2 px, 2 px in from the right edge
    // (user 2026-12-28, TODO 375, design/inspector_collapse_v5.png) the on / off dot of a send, at the right end of its row (sends only)
    static Rectangle<int> sendDotArea (Rectangle<int> row)
    {
        if (row.getWidth() < 84 || row.getHeight() < 12) return row.removeFromRight (0);
        row.removeFromRight (3);
        return row.removeFromRight (9).withSizeKeepingCentre (9, 9);
    }
    static Rectangle<int> sendKnobArea (Rectangle<int> row)
    {
        auto d = jmin (20, row.getHeight() - 1);
        if (d < 10) return row.removeFromRight (0);
        if (! sendDotArea (row).isEmpty()) row.removeFromRight (12);
        row.removeFromRight (3);
        return row.removeFromRight (d).withSizeKeepingCentre (d, d);
    }

    // (user 2026-12-27 23:50) small, in the pan knob's manner: grey body, dark ring, the level as a light arc, a white pointer
    static void drawSendKnob (Graphics& g, Rectangle<float> r, float db, bool on)
    {
        const float a0 = MathConstants<float>::pi * -0.75f, a1 = MathConstants<float>::pi * 0.75f;
        // -inf .. +6 dB; 0 dB sits at about two o'clock
        const float norm = db <= -60.0f ? 0.0f : jlimit (0.0f, 1.0f, std::pow ((db + 60.0f) / 66.0f, 2.2f));
        const float ang = a0 + (a1 - a0) * norm, w = 1.8f, rad = r.getWidth() * 0.5f - w * 0.5f, body = rad - w * 0.5f - 0.7f;
        const auto ctr = r.getCentre();
        const bool greyTheme = ThemeManager::get().isLogicTheme();
        g.setColour (Colour (greyTheme ? 0xff6e6e6e : 0xff5c5c5c)); g.fillEllipse (Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (ctr));
        const PathStrokeType stroke (w, PathStrokeType::curved, PathStrokeType::rounded);
        Path ring; ring.addCentredArc (ctr.x, ctr.y, rad, rad, 0.0f, a0, a1, true);
        g.setColour (Colour (greyTheme ? 0xff1a1a1a : 0xff0c0c0c)); g.strokePath (ring, stroke);
        const auto light = Colour (0xffececec).withAlpha (on ? 1.0f : 0.4f);
        g.setColour (light);
        if (norm > 0.0f) { Path arc; arc.addCentredArc (ctr.x, ctr.y, rad, rad, 0.0f, a0, ang, true); g.strokePath (arc, stroke); }
        Path p; p.startNewSubPath (ctr.getPointOnCircumference (body * 0.25f, ang)); p.lineTo (ctr.getPointOnCircumference (body - 0.4f, ang));
        g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
    }

    // (302) where a send taps the channel: after the fader (and pan - the fader plugin pans too), before the fader
    // (after the inserts), or before the inserts (the dry signal, e.g. a parallel chain or a clean cue mix)
    enum { tapPostFader = 0, tapPreFader = 1, tapPreFX = 2 };

    static bool isPreFader (te::AuxSendPlugin& send) { return sendTap (send) != tapPostFader; }

    static int sendTap (te::AuxSendPlugin& send)
    {
        auto* t = send.getOwnerTrack();
        return t != nullptr ? TrackHelpers::sendTapOf (*t, send) : (int) tapPostFader;      // (2026-12-26, mixer-19 / 37: one rule, in Session.h)
    }

    // (2026-12-26, mixer-28 / 33) the send's menu and its level box: the same ones in the Routing window (Routing.h)
    std::function<void()> layoutAgain() { return [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->triggerAsyncUpdate(); }; }
    void showSendMenu (te::AuxSendPlugin* send)
    {
        auto area = Rectangle<int> (getMouseXYRelative(), getMouseXYRelative()).expanded (30, 8);
        for (auto& sr : sendRects) if (sr.plugin == send) area = sr.area;
        Buses::showSendMenu (project, *send, *this, localAreaToGlobal (area), layoutAgain(), [sp = SafePointer<ChannelStrip> (this)] { if (sp != nullptr) sp->showAddSendMenu(); });      // (c4-11)
    }
    void askSendLevel (te::AuxSendPlugin& send, Rectangle<int> area) { Buses::askLevel (send, localAreaToGlobal (area), layoutAgain()); }

    void showAddSendMenu()
    {
        auto& edit = project.getEdit();
        PopupMenu m;
        auto me0 = track();
        const auto all = me0 != nullptr ? Buses::sendTracks (project, *me0) : std::vector<te::Track::Ptr>();       // (2026-12-26, ideas-A 7: every selected track)
        m.addSectionHeader (all.size() > 1 ? "Send to bus (" + String ((int) all.size()) + " tracks)" : String ("Send to bus"));
        // every bus in use, under the name of the track that receives it (2026-12-26, mixer-18: not the names left by deleted buses)
        for (auto& [bus, hasReturn] : Buses::inUse (edit))
        {
            int have = 0, open = 0;
            for (auto& t : all) { if (Buses::sendsTo (*t, bus)) ++have; else if (! Buses::receives (*t, bus)) ++open; }
            m.addItem (Buses::label (edit, bus, hasReturn) + (have > 0 && open > 0 ? "  (" + String (have) + " have it)" : String()), open > 0, have > 0 && open == 0, [this, b = bus]
            {
                if (track() == nullptr) return;
                project.getEdit().getUndoManager().beginNewTransaction ("Add send");
                addSends (Buses::sendTracks (project, *track()), b);
            });
        }
        const bool room = Buses::freeBus (edit) >= 0;
        // any other track can receive: it becomes a bus (a return is put at the top of its chain)
        PopupMenu toTrack;
        auto me = track();
        for (auto t : te::getAudioTracks (edit))
        {
            if (t == me || t->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() != nullptr) continue;
            te::AudioTrack::Ptr target (t);
            toTrack.addItem (t->getName(), [this, target] { makeTrackABus (*target); });
        }
        if (toTrack.getNumItems() > 0) m.addSubMenu ("Send to track", toTrack, room);
        m.addSeparator();
        if (! room) { m.addItem ("All 32 buses are in use", false, false, [] {}); m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition()); return; }
        m.addItem ("New reverb bus", [this] { newBus ("Reverb", te::ReverbPlugin::xmlTypeName); });
        m.addItem ("New delay bus",  [this] { newBus ("Delay",  te::DelayPlugin::xmlTypeName); });
        m.addItem ("New empty bus",  [this] { newBus ("Bus", {}); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void newBus (const String& kind, const String& fx)
    {
        auto& edit = project.getEdit();
        const int bus = Buses::freeBus (edit);      // (2026-12-26, mixer-5)
        if (bus < 0 || track() == nullptr) return;
        const auto all = Buses::sendTracks (project, *track());       // (before the new track is there and chosen)
        edit.getUndoManager().beginNewTransaction ("New " + kind.toLowerCase() + (kind == "Bus" ? "" : " bus"));
        project.makeBus (kind + " Bus " + String (bus + 1), bus, fx, TrackPalette::named ("Slate"));
        addSends (all, bus);
    }

    void makeTrackABus (te::AudioTrack& t)
    {
        auto& edit = project.getEdit();
        const int bus = Buses::freeBus (edit);      // (2026-12-26, mixer-5)
        if (bus < 0 || track() == nullptr) return;
        const auto all = Buses::sendTracks (project, *track());
        edit.getUndoManager().beginNewTransaction ("Send to track");
        edit.setAuxBusName (bus, t.getName());
        if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (edit.getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
        {
            ret->busNumber = bus;
            t.pluginList.insertPlugin (*ret, 0, nullptr);
        }
        t.state.setProperty (IDs::maxRole, "bus", nullptr);
        TrackHelpers::fixReturnOrder (edit);
        addSends (all, bus);
    }

    void addSends (const std::vector<te::Track::Ptr>& tracks, int bus)      // (Settings > Mixing > Sends: tap and level)
    {
        const int n = Buses::addSends (tracks, bus);
        if (tracks.size() > 1 && say) say (sendTargetName (project.getEdit(), bus) + ": the send was added to " + String (n) + (n == 1 ? " track" : " tracks"));
    }

    void handleAsyncUpdate() override
    {
        PerfLog::Activity act ("laying out a channel strip");
        ++layoutCount;
        String name = isMaster ? String ("Master") : (currentTrack ? currentTrack->getName() : String());
        setName (name);
        layout();
        refreshButtons();
    }

    // The strip watches its whole track, but only a few changes move things on it: the track's own properties,
    // plugins added / removed / reordered, a plugin switched on or off, renamed or a send's bus. Turning a knob,
    // moving the fader or an automation curve changes plugin state many times a second: that only needs a repaint
    // (the fader follows on the timer), not a new layout.
    static bool changesLayout (const Identifier& id)
    {
        static const Identifier ids[] = { te::IDs::enabled, te::IDs::name, te::IDs::type, te::IDs::busNum, te::IDs::sidechainSourceID,
                                          te::IDs::frozen, te::IDs::mute, te::IDs::solo, te::IDs::colour };
        for (auto& i : ids) if (i == id) return true;
        return id.toString().startsWith ("max");     // our own plugin properties (slot number, bypass look...)
    }
    bool isPluginTree (const ValueTree& v) const { return v.hasType (te::IDs::PLUGIN) && v.getParent() == watched; }
    void valueTreeChanged() override {}
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override
    {
        if (v == watched || (isPluginTree (v) && changesLayout (id))) triggerAsyncUpdate();
        else if (isPluginTree (v) && isShowing()) repaint();      // send level / bypass look
    }
    void valueTreeChildAdded (ValueTree& parent, ValueTree&) override              { if (parent == watched) triggerAsyncUpdate(); }
    void valueTreeChildRemoved (ValueTree& parent, ValueTree&, int) override       { if (parent == watched) triggerAsyncUpdate(); }
    void valueTreeChildOrderChanged (ValueTree& parent, int, int) override         { if (parent == watched) triggerAsyncUpdate(); }

    double lastSound = 0, lastQuietDraw = 0;
    void timerCallback() override
    {
        // a hidden strip (the mixer behind the arrange, an inspector that is closed) does no work
        if (! isShowing() && ! isMaster) return;
        PerfLog::Activity act (isMaster ? "master strip timer (loudness, spectrum)" : "channel strip timer");
        if (volume) { auto pos = volume->getSliderPos(); if (std::abs (pos - fader.getValue()) > 1e-4) { fader.setValue (pos, dontSendNotification); updateDb(); } }
        if (style == Style::mixer && ! isMaster && currentTrack != nullptr)
        {
            // the read-outs only when what they show changed (60 strips x 8 a second added up)
            {
                const float vdb = volume ? volume->getVolumeDb() : 0.0f, pk = meter.getPeakDb(), pn = volume ? volume->getPan() : 0.0f;
                const int key = (int) std::round (vdb * 10.0f) * 7919 + (int) std::round (pk * 10.0f) * 31 + (int) std::round (pn * 100.0f);
                if (key != lcdKey) { lcdKey = key; repaint (cLevelLcd); repaint (cPanLcd); }
            }
            if (++consoleTick % 8 == 0) { refreshConsole(); refreshBypassAll(); bypassAllB.setVisible (TrackHelpers::hasFx (currentTrack->pluginList)); }
            // another strip got a plugin / send in a new row: line up with it
            if (consoleTick % 4 == 0 && consoleRows (project.getEdit()) != laidRows) layoutConsole();
        }
        if (isMaster && style == Style::master)
        {
            // MONO / Ø follow the state however it was changed (Shift+M, menus, the other master strip)
            if (isStreaming && streamB.getToggleState() != isStreaming()) streamB.setToggleState (isStreaming(), dontSendNotification);
            if (monoB.getToggleState() != MonitorPlugin::mono.load()) monoB.setToggleState (MonitorPlugin::mono.load(), dontSendNotification);
            if (phaseB.getToggleState() != MonitorPlugin::polarity.load()) phaseB.setToggleState (MonitorPlugin::polarity.load(), dontSendNotification);
            if ((MonitorPlugin::mono || MonitorPlugin::polarity) && project.getEditPtr() != nullptr)
            {
                // the switch only works when the monitor plugin sits at the end of the master chain
                auto& list = project.getEdit().getMasterPluginList();
                if (list.findFirstPluginOfType<MonitorPlugin>() == nullptr)
                    if (auto mp = project.getEdit().getPluginCache().createNewPlugin (MonitorPlugin::xmlTypeName, {}))
                        list.insertPlugin (mp, -1, nullptr);
            }
            if (followPlay) followPlay();            // (2026-12-26, mixer-21) Play starts a new measurement, Stop holds it
            syncTarget();                            // (mixer-41)
            if (volume != nullptr && muteB.getToggleState() != masterMuted (*volume)) muteB.setToggleState (masterMuted (*volume), dontSendNotification);      // (mixer-10)
            LoudnessMeter::get().update();
            SpectrumAnalyzer::get().update();
            PhaseScope::get().update();
            if (++consoleTick % 8 == 0) refreshBypassAll();
            // silent for a while: the read-outs don't move, so draw them only once a second
            auto now = Time::getMillisecondCounterHiRes();
            if (meter.getLevelDb() > -99.0f) lastSound = now;
            if (now - lastSound < 3000.0 || now - lastQuietDraw > 1000.0)
            {
                lastQuietDraw = now;
                repaint (lufsBox); repaint (lufsBarArea); repaint (peakArea); repaint (phaseBox); repaint (readoutsArea);
            }
        }
        if (isMaster && project.masterSelected != shownAsSelected) { shownAsSelected = project.masterSelected; repaint(); }
        // the master meter always follows the current playback context (it is made anew when a project
        // loads or the audio device changes; the mixer's master used to keep listening to the old one)
        if (isMaster && project.getEditPtr())
        {
            auto ctx = project.getEdit().getTransport().getCurrentPlaybackContext();
            // (also once a second, in case a new context landed at the old address)
            if (ctx != attachedCtx || (ctx != nullptr && ++reattachTick % 30 == 0))
            {
                if (attachedCtx != nullptr && ctx != attachedCtx) meter.forget();
                if (ctx != nullptr) meter.attach (&ctx->masterLevels);
                attachedCtx = ctx;
            }
        }
    }

    te::EditPlaybackContext* attachedCtx = nullptr;
    int reattachTick = 0;
    int consoleTick = 0;
};
