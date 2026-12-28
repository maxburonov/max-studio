#pragma once
#include "Project.h"

//==============================================================================
// PreSonus FaderPort (2018, "v2") driver. Our own, so every button, the motor fader and the knob work
// (the generic Mackie driver of the engine only lit a few LEDs). The FaderPort sends the same notes in
// its Studio One mode and in its MCU mode, so either works.
//   buttons: note on, velocity 127 = pressed, 0 = released; LEDs: the same note back (127 = on)
//   fader:   pitch bend on channel 1 (14 bit), touch = note 0x68; the motor follows the pitch bend we send
//   knob:    CC 16, 1..63 = right, 65..127 = left (bit 6 = direction)
namespace FP
{
    enum Note
    {
        arm = 0x00, soloClear = 0x01, muteClear = 0x02, bypass = 0x03, link = 0x05, solo = 0x08, mute = 0x10,
        knobPush = 0x20, pan = 0x2A, prev = 0x2E, next = 0x2F, channel = 0x36, zoom = 0x37, scroll = 0x38,
        master = 0x3A, click = 0x3B, section = 0x3C, marker = 0x3D, shift = 0x46, read = 0x4A, write = 0x4B,
        touchMode = 0x4D, loop = 0x56, rewind = 0x5B, forward = 0x5C, stop = 0x5D, play = 0x5E, record = 0x5F,
        faderTouch = 0x68
    };

    inline String noteName (int n)
    {
        switch (n)
        {
            case arm: return "Arm"; case soloClear: return "Solo clear"; case muteClear: return "Mute clear"; case bypass: return "Bypass";
            case link: return "Link"; case solo: return "Solo"; case mute: return "Mute"; case knobPush: return "Knob push";
            case pan: return "Pan"; case prev: return "Prev"; case next: return "Next"; case channel: return "Channel";
            case zoom: return "Zoom"; case scroll: return "Scroll"; case master: return "Master"; case click: return "Click";
            case section: return "Section"; case marker: return "Marker"; case shift: return "Shift"; case read: return "Read";
            case write: return "Write"; case touchMode: return "Touch"; case loop: return "Loop"; case rewind: return "Rewind";
            case forward: return "Fast Forward"; case stop: return "Stop"; case play: return "Play"; case record: return "Record";
            case faderTouch: return "Fader touch";
            default: return "Note " + String (n);
        }
    }
}

class FaderPortDriver : private AsyncUpdater, private Timer, private MidiInputCallback
{
public:
    enum class Mode { pan, channel, zoom, scroll, master, marker, section };

    explicit FaderPortDriver (Project& p) : project (p) { startTimerHz (25); current() = this; }
    ~FaderPortDriver() override { close(); if (current() == this) current() = nullptr; }
    static FaderPortDriver*& current() { static FaderPortDriver* d = nullptr; return d; }

    // the app's own commands ("playStop", "record", "goStart", "toggleLoop", "toggleClick", "prevTrack",
    // "nextTrack", "addMarker", "undo", "redo", "zoomIn", "zoomOut")
    std::function<void (const char*)> action;
    std::function<void()> moved;                 // (2026-12-26, control-8) the playhead was moved from here: the view goes along

    static bool looksLikeFaderPort (const String& name)
    {
        auto n = name.toLowerCase();
        return n.contains ("faderport") || n.contains ("fp2") || n.contains ("presonus fp");
    }
    static bool enabledSetting() { return Settings::get().getBoolValue ("fp.on", true); }

    // opens the ports from the settings, or the first FaderPort found (plug and play)
    void reconnect()
    {
        close();
        if (! enabledSetting()) { status = "Off"; return; }
        auto pick = [] (const Array<MidiDeviceInfo>& list, const String& saved) -> MidiDeviceInfo
        {
            for (auto& d : list) if (saved.isNotEmpty() && d.name == saved) return d;
            if (saved.isEmpty()) for (auto& d : list) if (looksLikeFaderPort (d.name)) return d;
            return {};
        };
        auto inInfo = pick (MidiInput::getAvailableDevices(), Settings::get().getValue ("fp.in"));
        auto outInfo = pick (MidiOutput::getAvailableDevices(), Settings::get().getValue ("fp.out"));
        if (inInfo.identifier.isNotEmpty())
        {
            input = MidiInput::openDevice (inInfo.identifier, this);
            if (input != nullptr) { input->start(); inName = inInfo.name; inId = inInfo.identifier; }
        }
        if (outInfo.identifier.isNotEmpty())
        {
            output = MidiOutput::openDevice (outInfo.identifier);
            if (output != nullptr) outName = outInfo.name;
        }
        activePort() = inName;
        status = input == nullptr ? "FaderPort not found (connect it by USB, or pick its MIDI ports)"
                                  : "Connected: " + inName + (output != nullptr ? String() : "  (no MIDI out: LEDs and motor fader off)");
        if (input != nullptr) takeOverFromEngine();
        sentLeds.clear(); lastFaderSent = -1;
        if (project.hasEdit()) project.routeMidiTo (project.selectedAudioTrack());     // the FaderPort must not play notes on the instrument
    }

    void close()
    {
        if (input != nullptr) input->stop();
        input.reset();
        if (output != nullptr) allLedsOff();
        output.reset();
        inName.clear(); outName.clear(); inId.clear();
        activePort() = {};
    }

    bool isConnected() const { return input != nullptr; }
    String getStatus() const { return status; }
    String inputName() const { return inName; }
    StringArray recentMessages() const { const std::scoped_lock sl (logLock); return log; }
    Mode getMode() const { return mode; }

    // the MIDI input the FaderPort is on (Project::routeMidiTo skips it)
    static String& activePort() { return Project::surfacePort(); }

    // one message, on the message thread (public for the self-test)
    void handle (const MidiMessage& m)
    {
        auto* edit = project.hasEdit() ? &project.getEdit() : nullptr;
        if (edit == nullptr) return;

        // (2026-12-24) a render runs: nothing of the project moves (a touched fader went into the file)
        // (2026-12-26, c10-18) but a button or the fader let go meanwhile is let go: else the motor stood still or the playhead ran on after it
        if (edit->isRendering())
        {
            if (! m.isNoteOnOrOff()) return;
            const int note = m.getNoteNumber(); const bool letGo = ! (m.isNoteOn() && m.getVelocity() > 0);
            if (note != FP::shift && ! (letGo && (note == FP::faderTouch || note == FP::rewind || note == FP::forward))) return;
        }
        if (m.isPitchWheel())
        {
            auto pos = jlimit (0.0f, 1.0f, (float) m.getPitchWheelValue() / 16383.0f);
            // (2026-12-26, control-25) its own undo step
            if (auto* what = selected(); what != nullptr || faderTarget() != nullptr) ControllerStep::next (edit->getUndoManager(), mode == Mode::master || what == nullptr ? 1 : (int64) what->itemID.getRawID(), "Fader");
            if (auto* ft = vcaTarget())      // (a plain folder: its VCA)
            {
                if (! touched && ! gesture) beginGesture (ft->getVCAPlugin());        // (2026-12-26, app4-7)
                TrackHelpers::setFolderSliderPos (*ft, pos);
                lastFaderSent = (int) std::lround (pos * 16383.0f);
                if (! touched) gestureTimeout = 6;
            }
            else if (auto* vp = faderTarget())
            {
                if (! touched && ! gesture) { beginGesture (vp); gestureTimeout = 6; }
                vp->setSliderPos (pos); TrackHelpers::forgetMuteLevel (*vp);      // (2026-12-26, c4-9)
                lastFaderSent = (int) std::lround (pos * 16383.0f);
                if (! touched) gestureTimeout = 6;
            }
            return;
        }
        if (m.isController() && m.getControllerNumber() == 0x10)
        {
            auto v = m.getControllerValue();
            int steps = (v & 0x40) ? -(v & 0x3f) : (v & 0x3f);
            if (steps != 0) knob (steps);
            return;
        }
        if (! (m.isNoteOn() || m.isNoteOff())) return;
        const bool down = m.isNoteOn() && m.getVelocity() > 0;
        const int n = m.getNoteNumber();

        if (n == FP::shift) { shiftHeld = down; return; }
        if (n == FP::faderTouch)
        {
            touched = down;
            if (down && ! gesture)
            {
                // (2026-12-26, app4-7 / 8: a plain folder's VCA too, and the pass is written into the fader's own undo step)
                auto* what = selected();
                te::Plugin* target = faderTarget();
                if (auto* ft = vcaTarget()) target = ft->getVCAPlugin();
                if (target != nullptr)
                {
                    ControllerStep::next (edit->getUndoManager(), mode == Mode::master || what == nullptr ? 1 : (int64) what->itemID.getRawID(), "Fader");
                    beginGesture (target);
                }
            }
            if (! down && gesture) endGesture();
            if (! down) lastFaderSent = -1;      // send the motor to the real value again
            return;
        }
        if (n == FP::rewind || n == FP::forward)
        {
            held = down ? n : -1;
            heldTicks = 0;
            if (down) { if (shiftHeld && n == FP::rewind) run ("goStart"); else nudgeBars (n == FP::forward ? 1 : -1); }
            return;
        }
        if (! down) return;

        auto& tr = edit->getTransport();
        auto* t = selected();                    // (2026-12-26, commands-6: a folder bus too; it did nothing on one)
        auto* at = dynamic_cast<te::AudioTrack*> (t);
        switch (n)
        {
            case FP::play:    if (! tr.isPlaying()) run ("playStop"); else if (shiftHeld) run ("playStop"); break;
            case FP::stop:    if (tr.isPlaying()) run ("playStop"); else run ("goStart"); break;
            case FP::record:  run ("record"); break;
            case FP::loop:    run ("toggleLoop"); break;
            case FP::click:   run ("toggleClick"); break;
            case FP::prev:    run (shiftHeld ? "undo" : "prevTrack"); break;
            case FP::next:    run (shiftHeld ? "redo" : "nextTrack"); break;
            case FP::mute:    if (t != nullptr) project.toggleMute (*t); break;      // (2026-12-26, session-33)
            case FP::solo:    if (t != nullptr) project.toggleSolo (*t); break;
            case FP::muteClear: edit->getUndoManager().beginNewTransaction ("Unmute All"); for (auto x : te::getAllTracks (*edit)) if (x->isMuted (false)) TrackSwitch::set (*x, te::IDs::mute, false); break;
            case FP::soloClear: edit->getUndoManager().beginNewTransaction ("Unsolo All"); for (auto x : te::getAllTracks (*edit)) if (x->isSolo (false)) TrackSwitch::set (*x, te::IDs::solo, false); break;
            case FP::arm:     if (at != nullptr) toggleArm (*edit, *at); break;
            // (commands-19) as the strip's power button: back on come only the plug-ins it switched off, one undo step
            case FP::bypass:  if (auto* list = fxList()) TrackHelpers::toggleAllFx (*list, *edit); break;
            case FP::read:    { auto& a = edit->getAutomationRecordManager(); a.setReadingAutomation (! a.isReadingAutomation()); break; }
            case FP::write:
            case FP::touchMode: { auto& a = edit->getAutomationRecordManager(); a.setWritingAutomation (! a.isWritingAutomation()); break; }
            case FP::knobPush:
                if (mode == Mode::pan && t != nullptr) { if (auto* vp = volOf (t)) { edit->getUndoManager().beginNewTransaction ("Pan"); vp->setPan (0.0f); } }
                else if (mode == Mode::marker) run ("addMarker");
                else if (mode == Mode::master) { if (auto vp = edit->getMasterVolumePlugin()) { edit->getUndoManager().beginNewTransaction ("Master level"); vp->setVolumeDb (0.0f); TrackHelpers::forgetMuteLevel (*vp); } }
                break;
            case FP::marker:  if (shiftHeld) run ("addMarker"); else setMode (Mode::marker); break;
            case FP::pan:     setMode (Mode::pan); break;
            case FP::link:    setMode (Mode::pan); break;
            case FP::channel: setMode (Mode::channel); break;
            case FP::zoom:    setMode (Mode::zoom); break;
            case FP::scroll:  setMode (Mode::scroll); break;
            case FP::section: setMode (Mode::section); break;
            case FP::master:  setMode (mode == Mode::master ? Mode::pan : Mode::master); lastFaderSent = -1; break;
            default: break;
        }
    }

    void setMode (Mode m) { mode = m; }

private:
    Project& project;
    std::unique_ptr<MidiInput> input;
    std::unique_ptr<MidiOutput> output;
    String inName, outName, inId, status { "Not started" };
    // (2026-12-26, commands-7) unplugged and plugged in again: the port that went away is let go of, so it is opened anew
    std::atomic<bool> midiListChanged { false };
    MidiDeviceListConnection midiListWatch = MidiDeviceListConnection::make ([this] { midiListChanged = true; });
    void checkPorts()
    {
        if (! midiListChanged.exchange (false) || ! enabledSetting()) return;
        bool there = false, any = false;
        const auto saved = Settings::get().getValue ("fp.in");
        for (auto& d : MidiInput::getAvailableDevices())
        {
            there = there || (inId.isNotEmpty() && d.identifier == inId);
            any = any || (saved.isNotEmpty() ? d.name == saved : looksLikeFaderPort (d.name));
        }
        if (input != nullptr && ! there)
        {
            touched = false; held = -1; shiftHeld = false;
            if (gesture) endGesture();
            close();
            status = "FaderPort unplugged";
        }
        if (input == nullptr && any) reconnect();
    }

    te::Track* selected() const { return project.masterSelected ? nullptr : project.selectedTrack.get(); }
    te::PluginList* fxList()
    {
        if (! project.hasEdit()) return nullptr;
        if (project.masterSelected) return TrackHelpers::pluginListFor (project.getEdit(), nullptr);
        return project.selectedTrack != nullptr ? &project.selectedTrack->pluginList : nullptr;
    }
    static te::VolumeAndPanPlugin* volOf (te::Track* t)
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (t)) return at->getVolumePlugin();
        if (auto* ft = dynamic_cast<te::FolderTrack*> (t)) return ft->getVolumePlugin();
        return nullptr;
    }
    // a plain folder has no volume of its own, its fader is a VCA
    te::FolderTrack* vcaTarget()
    {
        if (mode == Mode::master) return nullptr;
        auto* ft = dynamic_cast<te::FolderTrack*> (selected());
        return ft != nullptr && ft->getVolumePlugin() == nullptr && ft->getVCAPlugin() != nullptr ? ft : nullptr;
    }
    Mode mode = Mode::pan;
    bool shiftHeld = false, touched = false, gesture = false;
    int gestureTimeout = 0, held = -1, heldTicks = 0, lastFaderSent = -1;
    std::map<int, bool> sentLeds;

    std::mutex queueLock;
    std::vector<MidiMessage> queue;
    mutable std::mutex logLock;
    StringArray log;

    void run (const char* what) { if (action) action (what); }

    // the parameter the touch began on is the one it ends on (the track may be changed while the fader is held)
    te::EditItemID gestureOn;
    static te::AutomatableParameter* levelOf (te::Plugin* p)
    {
        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (p)) return vp->volParam.get();
        if (auto* vca = dynamic_cast<te::VCAPlugin*> (p)) return vca->volParam.get();
        return nullptr;
    }
    void beginGesture (te::Plugin* p) { if (auto* level = levelOf (p)) { gestureOn = p->itemID; gesture = true; level->parameterChangeGestureBegin(); } }
    void endGesture()
    {
        gesture = false;
        if (! project.hasEdit()) return;
        for (auto* p : te::getAllPlugins (project.getEdit(), true))
            if (p->itemID == gestureOn) if (auto* level = levelOf (p)) { level->parameterChangeGestureEnd(); return; }
    }

    te::VolumeAndPanPlugin* faderTarget()
    {
        if (! project.hasEdit()) return nullptr;
        if (mode == Mode::master || project.masterSelected) return project.getEdit().getMasterVolumePlugin().get();
        return volOf (project.selectedTrack.get());
    }

    void knob (int steps)
    {
        auto& edit = project.getEdit();
        auto* t = selected();
        switch (mode)
        {
            case Mode::pan:
                if (auto* vp = volOf (t)) { ControllerStep::next (edit.getUndoManager(), (int64) vp->itemID.getRawID(), "Pan"); vp->setPan (jlimit (-1.0f, 1.0f, vp->getPan() + 0.02f * (float) steps)); }
                break;
            case Mode::master:
                if (auto vp = edit.getMasterVolumePlugin()) { ControllerStep::next (edit.getUndoManager(), 2, "Master level"); vp->setVolumeDb (jlimit (-60.0f, 6.0f, vp->getVolumeDb() + 0.5f * (float) steps)); TrackHelpers::forgetMuteLevel (*vp); }
                break;
            case Mode::channel:
                for (int i = 0; i < std::abs (steps); ++i) run (steps > 0 ? "nextTrack" : "prevTrack");
                break;
            case Mode::zoom:
                for (int i = 0; i < std::abs (steps); ++i) run (steps > 0 ? "zoomIn" : "zoomOut");
                break;
            case Mode::scroll:  nudgeBeats ((double) steps); break;
            case Mode::section: nudgeBars (steps); break;
            case Mode::marker:
            {
                auto& tr = edit.getTransport();
                for (int i = 0; i < std::abs (steps); ++i)
                {
                    auto* mk = steps > 0 ? edit.getMarkerManager().getNextMarker (tr.getPosition())
                                         : edit.getMarkerManager().getPrevMarker (tr.getPosition());
                    if (mk != nullptr) tr.setPosition (mk->getPosition().getStart());
                }
                if (moved) moved();
                break;
            }
        }
    }

    void nudgeBeats (double beats)
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        auto b = edit.tempoSequence.toBeats (tr.getPosition()).inBeats() + beats;
        tr.setPosition (edit.tempoSequence.toTime (te::BeatPosition::fromBeats (jmax (0.0, b))));
        if (moved) moved();
    }

    void nudgeBars (int bars)
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        // (2026-12-26, commands-20) by the bars the tempo map really has, as the control bar's buttons do
        auto& ts = edit.tempoSequence;
        const auto bb = ts.toBarsAndBeats (tr.getPosition());
        int bar = bb.bars + bars;
        if (bars < 0 && bb.beats.inBeats() > 0.25) bar += 1;           // first back = start of this bar
        tr.setPosition (ts.toTime (ts.toBeats (te::tempo::BarsAndBeats { jmax (0, bar), {} })));
        if (moved) moved();
    }

public:
    static void toggleArm (te::Edit& edit, te::AudioTrack& at)
    {
        if (RecSafe::is (at)) return;          // (2026-12-26, mixer-8) record safe holds from here and the inspector too
        bool armed = false;
        for (auto in : edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, at, 0)) armed = armed || in->isRecordingEnabled (at.itemID);
        if (! armed && ! TrackHelpers::giveInputForArm (at)) return;       // (2026-12-26, midi-1)
        for (auto in : edit.getAllInputDevices())
            if (te::isOnTargetTrack (*in, at, 0)) in->setRecordingEnabled (at.itemID, ! armed);
    }

private:
    // the engine's Mackie driver on the same port would answer the same buttons twice
    void takeOverFromEngine()
    {
        for (auto* ctl : project.engine.getExternalControllerManager().getControllers())
            if (ctl->isEnabled() && (ctl->getMidiInputDevice (0) == inName || looksLikeFaderPort (ctl->getMidiInputDevice (0))))
                ctl->setEnabled (false);
    }

    // MIDI thread
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage& m) override
    {
        if (m.isActiveSense() || m.isMidiClock()) return;
        { const std::scoped_lock sl (queueLock); queue.push_back (m); }
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        std::vector<MidiMessage> todo;
        { const std::scoped_lock sl (queueLock); todo.swap (queue); }
        for (auto& m : todo)
        {
            remember (m);
            handle (m);
        }
    }

    void remember (const MidiMessage& m)
    {
        String s;
        if (m.isNoteOnOrOff()) s = FP::noteName (m.getNoteNumber()) + (m.isNoteOn() && m.getVelocity() > 0 ? "  pressed" : "  released");
        else if (m.isPitchWheel()) s = "Fader  " + String (m.getPitchWheelValue());
        else if (m.isController() && m.getControllerNumber() == 0x10) s = String ("Knob  ") + ((m.getControllerValue() & 0x40) ? "left " : "right ") + String (m.getControllerValue() & 0x3f);
        else s = m.getDescription();
        const std::scoped_lock sl (logLock);
        log.insert (0, s);
        while (log.size() > 8) log.remove (log.size() - 1);
    }

    void led (int note, bool on)
    {
        if (output == nullptr) return;
        auto it = sentLeds.find (note);
        if (it != sentLeds.end() && it->second == on) return;
        sentLeds[note] = on;
        output->sendMessageNow (MidiMessage::noteOn (1, note, (uint8) (on ? 127 : 0)));
    }

    void allLedsOff()
    {
        for (auto& [n, on] : sentLeds) if (on) output->sendMessageNow (MidiMessage::noteOn (1, n, (uint8) 0));
        sentLeds.clear();
    }

    void timerCallback() override
    {
        checkPorts();
        if (! project.hasEdit()) return;
        auto& edit = project.getEdit();
        // fader moves without a touch note (some firmware): close the automation gesture after a pause
        if (gesture && ! touched && --gestureTimeout <= 0)
        {
            endGesture(); lastFaderSent = -1;
        }
        // Rewind / Fast Forward held: keep moving
        if (held >= 0 && ! edit.isRendering() && ++heldTicks > 10 && heldTicks % 3 == 0) nudgeBars (held == FP::forward ? 1 : -1);

        if (output == nullptr) return;
        auto& tr = edit.getTransport();
        auto* t = selected();
        auto* at = dynamic_cast<te::AudioTrack*> (t);
        led (FP::play, tr.isPlaying());
        led (FP::stop, ! tr.isPlaying());
        led (FP::record, tr.isRecording());
        led (FP::loop, tr.looping.get());
        led (FP::click, edit.clickTrackEnabled.get());
        led (FP::shift, shiftHeld);
        led (FP::mute, t != nullptr && t->isMuted (false));
        led (FP::solo, t != nullptr && t->isSolo (false));
        bool armed = false;
        if (at != nullptr) for (auto in : edit.getAllInputDevices()) if (te::isOnTargetTrack (*in, *at, 0) && in->isRecordingEnabled (at->itemID)) armed = true;
        led (FP::arm, armed);
        auto* list = fxList();
        led (FP::bypass, list != nullptr && TrackHelpers::allFxBypassed (*list));
        auto& a = edit.getAutomationRecordManager();
        led (FP::read, a.isReadingAutomation());
        led (FP::write, a.isWritingAutomation());
        led (FP::pan, mode == Mode::pan);
        led (FP::channel, mode == Mode::channel);
        led (FP::zoom, mode == Mode::zoom);
        led (FP::scroll, mode == Mode::scroll);
        led (FP::master, mode == Mode::master);
        led (FP::marker, mode == Mode::marker);
        led (FP::section, mode == Mode::section);
        // motor fader follows the selected track (or the master)
        if (! touched && ! gesture)
        {
            auto* folder = vcaTarget();
            if (auto* vp = folder != nullptr ? nullptr : faderTarget(); folder != nullptr || vp != nullptr)
            {
                auto v = (int) std::lround (jlimit (0.0f, 1.0f, folder != nullptr ? TrackHelpers::folderSliderPos (*folder) : vp->getSliderPos()) * 16383.0f);
                if (std::abs (v - lastFaderSent) > 8) { output->sendMessageNow (MidiMessage::pitchWheel (1, v)); lastFaderSent = v; }
            }
        }
    }
};
