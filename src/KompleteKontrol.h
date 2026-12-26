#pragma once
#include "ControlSurface.h"

//==============================================================================
// Komplete Kontrol S-Series MK2 (and A / M series) keyboards: the "DAW" integration.
//
// The keyboard talks to a DAW through Native Instruments' Host Integration service (it ships with Komplete
// Kontrol) on a MIDI port of its own, "Komplete Kontrol DAW - 1" (A / M series: "... A DAW" / "... M DAW").
// The notes and the touch strips stay on the keyboard's normal MIDI port; this port carries only the DAW part:
//   in  : CC on channel 16, CC number = command, value = state or a signed 7-bit step (64..127 = negative)
//   out : the same CCs for the button lights, and SysEx  F0 00 21 09 00 00 44 43 01 00 <cmd> <value> <slot> <text> F7
//         for the 8 tracks of the bank on the screen (name, volume / pan text, mute, solo, arm, selected, meters)
// The command numbers below are the publicly known protocol (as used by open-source DAW scripts for these keyboards);
// this code is our own.
// The 8 knobs: in the keyboard's Mixer view they send volume / pan steps for the 8 tracks shown; on a track with the
// Komplete Kontrol plugin they control that plugin (NKS parameters, Light Guide, browser) - for that the selected
// track's plugin instance ("NIKBxx", the plugin's first parameter name) is sent to the keyboard.
namespace KK
{
    enum Cmd : int
    {
        hello = 0x01, goodbye = 0x02,
        play = 0x10, restart = 0x11, rec = 0x12, count = 0x13, stop = 0x14, clear = 0x15, loop = 0x16, metro = 0x17, tempo = 0x18,
        undo = 0x20, redo = 0x21, quantize = 0x22, autoWrite = 0x23,
        navTracks = 0x30, navBanks = 0x31, navClips = 0x32, moveTransport = 0x34, moveLoop = 0x35,
        trackAvail = 0x40, setInstance = 0x41, trackSelected = 0x42, trackMuted = 0x43, trackSoloed = 0x44, trackArmed = 0x45,
        trackVolumeText = 0x46, trackPanText = 0x47, trackName = 0x48, trackVu = 0x49, trackMutedBySolo = 0x4A,
        knobVolume0 = 0x50, knobPan0 = 0x58,
        playClip = 0x60, stopClip = 0x61,
        selVolume = 0x64, selPan = 0x65, selMute = 0x66, selSolo = 0x67, selAvail = 0x68, selMutedBySolo = 0x69
    };
    enum TrackType : int { none = 0, unspecified = 1, midi = 2, audio = 3, group = 4, bus = 5, master = 6 };
    constexpr int bankSize = 8;
    constexpr int protocolVersion = 2;      // the S MK2 answers 1..3; 2 lights every button and supports Shift + encoder

    inline bool isDawPort (const String& name)
    {
        auto n = name.toLowerCase();
        return n.contains ("komplete kontrol") && n.contains ("daw");
    }
    inline int signedStep (int v) { return v <= 63 ? v : v - 128; }

    // a level in dB -> the keyboard's meter / volume scale (0..127). Fixed points of the keyboard's own scale:
    // 127 = +6 dB, 106 = 0 dB, 68 = -12, 38 = -24, 16 = -48, 2 = -96, 1 = silence; straight lines in dB between them
    inline int meterValue (float db)
    {
        if (! std::isfinite (db) || db <= -96.0f) return db <= -96.0f && db > -200.0f ? 2 : 1;
        static constexpr float d[] = { -96.0f, -48.0f, -24.0f, -12.0f, 0.0f, 6.0f };
        static constexpr float v[] = { 2.0f, 16.0f, 38.0f, 68.0f, 106.0f, 127.0f };
        if (db >= 6.0f) return 127;
        for (int i = 1; i < 6; ++i)
            if (db <= d[i]) return (int) std::lround (v[i - 1] + (v[i] - v[i - 1]) * (db - d[i - 1]) / (d[i] - d[i - 1]));
        return 127;
    }
    inline int panValue (float pan) { return jlimit (0, 127, (int) std::lround ((jlimit (-1.0f, 1.0f, pan) + 1.0f) * 63.5f)); }
    inline String panText (float pan)
    {
        const int p = (int) std::lround (pan * 100.0f);
        return p == 0 ? String ("Center") : (p < 0 ? String (-p) + "% L" : String (p) + "% R");
    }
    inline String volumeText (float db) { return db <= -99.0f ? String ("-inf dB") : String (db, 1) + " dB"; }
}

class KompleteKontrolDriver : private AsyncUpdater, private Timer, private MidiInputCallback
{
public:
    explicit KompleteKontrolDriver (Project& p) : project (p) { current() = this; startTimerHz (30); }
    ~KompleteKontrolDriver() override
    {
        stopTimer();
        if (connected) sendCc (KK::goodbye, 0);
        close();
        if (current() == this) current() = nullptr;
    }
    static KompleteKontrolDriver*& current() { static KompleteKontrolDriver* d = nullptr; return d; }
    static bool enabledSetting() { return Settings::get().getBoolValue ("kk.on", true); }

    // the app's commands: "playStop", "record", "goStart", "toggleLoop", "toggleClick", "tapTempo", "undo", "redo",
    // "prevMarker", "nextMarker", "quantize", "deleteItems", "selectTrack" (the project selection changed)
    std::function<void (const char*)> action;
    std::function<void()> moved;                 // (2026-12-26, control-8) the playhead was moved from here: the view goes along
    // shows a short message (status line)
    std::function<void (const String&)> notify;
    // tests: every message that would go to the keyboard
    std::function<void (const MidiMessage&)> sendHook;

    // opens the DAW ports when the keyboard is there; called on start, when MIDI devices change, and every 3 s
    void reconnect()
    {
        close();
        if (! enabledSetting()) { status = "Off"; return; }
        MidiDeviceInfo inInfo, outInfo;
        for (auto& d : MidiInput::getAvailableDevices())  if (KK::isDawPort (d.name)) { inInfo = d; break; }
        for (auto& d : MidiOutput::getAvailableDevices()) if (KK::isDawPort (d.name)) { outInfo = d; break; }
        if (inInfo.identifier.isEmpty() || outInfo.identifier.isEmpty())
        {
            status = "No Komplete Kontrol keyboard (its DAW port appears when the keyboard and the Komplete Kontrol software are installed and on)";
            return;
        }
        input = MidiInput::openDevice (inInfo.identifier, this);
        output = MidiOutput::openDevice (outInfo.identifier);
        if (input == nullptr || output == nullptr) { close(); status = "The Komplete Kontrol DAW port could not be opened"; return; }
        inName = inInfo.name; inId = inInfo.identifier;
        Project::surfacePorts().addIfNotAlreadyThere (inName);      // the DAW port never plays notes on a track
        if (project.hasEdit()) project.routeMidiTo (project.selectedAudioTrack());
        input->start();
        status = "Found " + inName + ", connecting" + String (CharPointer_UTF8 ("\xe2\x80\xa6"));
        helloTries = 0; helloWait = 0;
        sayHello();
    }

    void close()
    {
        if (input != nullptr) input->stop();
        input.reset(); output.reset();
        if (inName.isNotEmpty()) Project::surfacePorts().removeString (inName);
        inName.clear(); inId.clear();
        connected = false;
        forget();
    }

    // the project is about to close: let go of its tracks and meters (they are sent again for the next one)
    void releaseEdit() { forget(); lastSelected = nullptr; bank = 0; dirty = true; }

    bool isConnected() const { return connected; }
    bool hasPort() const { return input != nullptr || sendHook != nullptr; }
    String getStatus() const { return status; }
    StringArray recentMessages() const { const std::scoped_lock sl (logLock); return log; }
    int bankStart() const { return bank; }

    // tests: act as if the keyboard had answered (the ports are not opened)
    void simulateConnected() { connected = true; status = "Connected (simulated)"; forget(); afterHello(); }

    // one message from the keyboard, on the message thread (public for the self-test)
    void handle (const MidiMessage& m)
    {
        if (! m.isController() || m.getChannel() != 16) return;
        const int cmd = m.getControllerNumber(), v = m.getControllerValue();
        if (cmd == KK::hello)
        {
            if (v > 0) { connected = true; status = "Connected: " + (inName.isNotEmpty() ? inName : String ("Komplete Kontrol")) + "  (protocol " + String (v) + ")";
                         afterHello(); if (notify) notify ("Komplete Kontrol connected"); }
            return;
        }
        if (cmd == KK::goodbye) { connected = false; status = "The keyboard said goodbye (Komplete Kontrol closed?)"; forget(); return; }
        if (! connected || ! project.hasEdit()) return;
        auto& edit = project.getEdit();
        if (edit.isRendering()) return;
        auto& tr = edit.getTransport();
        const int step = KK::signedStep (v);
        auto slot = [&] (int base) { return cmd - base; };

        switch (cmd)
        {
            case KK::play:     run ("playStop"); break;
            case KK::restart:  run ("goStart"); if (! tr.isPlaying()) run ("playStop"); break;
            case KK::rec:      run ("record"); break;
            case KK::count:
                // record with a count-in (one bar when the project has none set)
                if (edit.getCountInMode() == te::Edit::CountIn::none) { edit.setCountInMode (te::Edit::CountIn::oneBar); restoreCountIn = true; }
                run ("record");
                // (2026-12-26, commands-33) it did not start (nothing armed): the count-in goes back at once
                if (restoreCountIn && ! tr.isRecording()) { edit.setCountInMode (te::Edit::CountIn::none); restoreCountIn = false; }
                break;
            case KK::stop:     if (tr.isPlaying() || tr.isRecording()) run ("playStop"); else run ("goStart"); break;
            case KK::clear:    run ("deleteItems"); break;
            case KK::loop:     run ("toggleLoop"); break;
            case KK::metro:    run ("toggleClick"); break;
            case KK::tempo:    run ("tapTempo"); break;
            case KK::undo:     run ("undo"); break;
            case KK::redo:     run ("redo"); break;
            case KK::quantize: run ("quantize"); break;
            case KK::autoWrite: { auto& a = edit.getAutomationRecordManager(); a.setWritingAutomation (! a.isWritingAutomation()); break; }
            case KK::navTracks: selectBy (step); break;
            case KK::navBanks:  moveBank (step * KK::bankSize); break;
            case KK::navClips:  run (step > 0 ? "nextMarker" : "prevMarker"); break;
            case KK::moveTransport: nudgeBeats (step > 0 ? 1.0 : -1.0); break;
            case KK::moveLoop:  shiftLoop (step > 0 ? 1 : -1); break;
            case KK::trackSelected: if (auto* t = slotTrack (v)) select (t); break;
            case KK::trackMuted:    if (auto* t = slotTrack (v)) project.toggleMute (*t); break;
            case KK::trackSoloed:   if (auto* t = slotTrack (v)) project.toggleSolo (*t); break;
            case KK::playClip:      focusBankOnSelection(); break;
            case KK::selVolume:     if (auto* t = selected()) changeVolume (*t, step); break;
            case KK::selPan:        if (auto* t = selected()) changePan (*t, step); break;
            case KK::selMute:       if (auto* t = selected()) project.toggleMute (*t); break;
            case KK::selSolo:       if (auto* t = selected()) project.toggleSolo (*t); break;
            default:
                if (cmd >= KK::knobVolume0 && cmd < KK::knobVolume0 + KK::bankSize) { if (auto* t = slotTrack (slot (KK::knobVolume0))) changeVolume (*t, step); }
                else if (cmd >= KK::knobPan0 && cmd < KK::knobPan0 + KK::bankSize) { if (auto* t = slotTrack (slot (KK::knobPan0))) changePan (*t, step); }
                break;
        }
        dirty = true;
    }

    // the tracks the keyboard can step through, in the arrange's order (audio / instrument tracks and folders)
    Array<te::Track*> tracks() const
    {
        Array<te::Track*> out;
        if (! project.hasEdit()) return out;
        for (auto t : te::getAllTracks (project.getEdit()))
            if ((t->isAudioTrack() || t->isFolderTrack()) && TrackHelpers::roleOf (*t) != "rackChannel") out.add (t);
        return out;
    }

    // the plugin instance on the track the keyboard's knobs go to ("NIKB01"...), empty when there is none
    static String instanceOf (te::Track& t)
    {
        for (auto p : t.pluginList)
            if (auto* ep = dynamic_cast<te::ExternalPlugin*> (p))
                if (ep->getName().startsWithIgnoreCase ("Komplete Kontrol"))
                    if (auto params = ep->getAutomatableParameters(); ! params.isEmpty())
                        if (auto n = params.getFirst()->getParameterName(); n.startsWith ("NIKB")) return n.substring (0, 6);
        return {};
    }

private:
    Project& project;
    std::unique_ptr<MidiInput> input;
    std::unique_ptr<MidiOutput> output;
    String inName, inId, status { "Not started" };
    bool connected = false, dirty = true, restoreCountIn = false, wasRecording = false;
    int helloTries = 0, helloWait = 0, scanWait = 0, bank = 0, vuTick = 0;
    bool midiListChanged = false;
    MidiDeviceListConnection midiListWatch = MidiDeviceListConnection::make ([this] { midiListChanged = true; });
    std::map<int, int> sentCc;                    // command -> last value sent
    std::map<std::pair<int, int>, String> sentSx; // (command, slot) -> last value + text sent
    String sentInstance { "-" };
    te::Track::Ptr lastSelected;
    struct Meter { te::Plugin::Ptr plugin; te::LevelMeasurer::Client client; };
    std::array<std::unique_ptr<Meter>, KK::bankSize> meters;

    std::mutex queueLock;
    std::vector<MidiMessage> queue;
    mutable std::mutex logLock;
    StringArray log;

    void run (const char* a) { if (action) action (a); }

    void send (const MidiMessage& m)
    {
        if (sendHook) { sendHook (m); return; }
        if (output != nullptr) output->sendMessageNow (m);
    }
    void sendCc (int cmd, int value, bool force = false)
    {
        if (! force) { auto it = sentCc.find (cmd); if (it != sentCc.end() && it->second == value) return; }
        sentCc[cmd] = value;
        send (MidiMessage::controllerEvent (16, cmd, jlimit (0, 127, value)));
    }
    // the screen shows plain ASCII: Uzbek / Turkish letters lose their marks, apostrophe signs become ', the rest '?'
    static std::vector<uint8> ascii (const String& text)
    {
        static const String from = String (CharPointer_UTF8 ("\xc3\xa0\xc3\xa1\xc3\xa4\xc3\xa7\xc3\xa8\xc3\xa9\xc3\xab\xc3\xad\xc3\xb1\xc3\xb3\xc3\xb6\xc3\xba\xc3\xbc\xc4\x9f\xc4\xb1\xc5\x9f\xc3\x87\xc3\x96\xc3\x9c\xc4\x9e\xc4\xb0\xc5\x9e"));
        static const String to = "aaaceeeinoouugisCOUGIS";
        std::vector<uint8> out;
        for (auto c : text.substring (0, 48))
        {
            juce_wchar ch = c;
            if (const int i = from.indexOfChar (ch); i >= 0) ch = to[i];
            else if (ch == 0x2018 || ch == 0x2019 || ch == 0x02BB || ch == 0x02BC || ch == 0x60) ch = '\'';
            out.push_back ((ch >= 0x20 && ch < 0x7f) ? (uint8) ch : (uint8) '?');
        }
        return out;
    }
    void sendSysex (int cmd, int value, int slot, const String& text = {}, bool cache = true) { sendSysexBytes (cmd, value, slot, ascii (text), cache); }
    void sendSysexBytes (int cmd, int value, int slot, const std::vector<uint8>& payload, bool cache = true)
    {
        if (cache)
        {
            auto key = std::make_pair (cmd, slot);
            String sig (value); sig << "|";
            for (auto b : payload) sig << String::toHexString ((int) b) << ".";
            if (auto it = sentSx.find (key); it != sentSx.end() && it->second == sig) return;
            sentSx[key] = sig;
        }
        std::vector<uint8> mb { 0x00, 0x21, 0x09, 0x00, 0x00, 0x44, 0x43, 0x01, 0x00,
                                (uint8) (cmd & 0x7f), (uint8) (value & 0x7f), (uint8) (slot & 0x7f) };
        for (auto b : payload) mb.push_back ((uint8) (b & 0x7f));
        send (MidiMessage::createSysExMessage (mb.data(), (int) mb.size()));
    }

    void sayHello() { ++helloTries; helloWait = 0; sendCc (KK::hello, KK::protocolVersion, true); }

    void afterHello()
    {
        // the buttons this host uses
        for (int c : { (int) KK::undo, (int) KK::redo, (int) KK::clear, (int) KK::quantize }) sendCc (c, 1, true);
        focusBankOnSelection();
        dirty = true;
        update (true);
    }

    void forget()
    {
        sentCc.clear(); sentSx.clear(); sentInstance = "-";
        for (auto& m : meters) detachMeter (m);
    }

    te::Track* slotTrack (int slot) const
    {
        auto list = tracks();
        const int i = bank + slot;
        return isPositiveAndBelow (slot, KK::bankSize) && isPositiveAndBelow (i, list.size()) ? list[i] : nullptr;
    }
    te::Track* selected() const { return project.selectedTrack.get(); }

    void select (te::Track* t)
    {
        if (t == nullptr) return;
        project.selectTrack (t);
        lastSelected = t;          // (a selection made here does not move the bank; one made in the app does)
        if (auto* at = dynamic_cast<te::AudioTrack*> (t)) project.routeMidiTo (at);    // the keys play the selected instrument
        run ("selectTrack");
    }
    void selectBy (int step)
    {
        auto list = tracks();
        if (list.isEmpty()) return;
        int i = list.indexOf (selected());
        i = i < 0 ? 0 : jlimit (0, list.size() - 1, i + (step > 0 ? 1 : -1));
        select (list[i]);
        focusBankOnSelection();
    }
    void moveBank (int delta)
    {
        const int n = tracks().size();
        const int maxStart = jmax (0, ((n - 1) / KK::bankSize) * KK::bankSize);
        bank = jlimit (0, maxStart, bank + delta);
        dirty = true;
    }
    void focusBankOnSelection()
    {
        const int i = tracks().indexOf (selected());
        if (i >= 0) bank = (i / KK::bankSize) * KK::bankSize;
        dirty = true;
    }

    static te::VolumeAndPanPlugin* volOf (te::Track& t)
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (&t)) return at->getVolumePlugin();
        if (auto* ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getVolumePlugin();
        return nullptr;
    }
    static float levelDb (te::Track& t)
    {
        if (auto* ft = dynamic_cast<te::FolderTrack*> (&t)) return TrackHelpers::folderLevelDb (*ft);
        if (auto* v = volOf (t)) return v->getVolumeDb();
        return 0.0f;
    }
    // (2026-12-26, dsp-33) a run of turns on one knob is one undo step with a name; still for half a second = the next step
    void turn (te::Track& t, const char* what)
    {
        const auto key = t.itemID.toString() + what; const auto now = Time::getMillisecondCounter();
        if (key != turnKey || now - turnAt > 500) project.getEdit().getUndoManager().beginNewTransaction (what);
        turnKey = key; turnAt = now;
    }
    String turnKey; uint32 turnAt = 0;
    // one knob step = 1/200 of the fader's travel (about 0.3 dB around 0 dB, coarser lower down)
    void changeVolume (te::Track& t, int step)
    {
        ControllerStep::next (t.edit.getUndoManager(), (int64) t.itemID.getRawID(), "Fader");       // (2026-12-26, control-25)
        if (auto* ft = dynamic_cast<te::FolderTrack*> (&t)) { TrackHelpers::setFolderSliderPos (*ft, jlimit (0.0f, 1.0f, TrackHelpers::folderSliderPos (*ft) + (float) step / 200.0f)); return; }
        if (auto* v = volOf (t)) v->setSliderPos (jlimit (0.0f, 1.0f, v->getSliderPos() + (float) step / 200.0f));
    }
    void changePan (te::Track& t, int step) { ControllerStep::next (t.edit.getUndoManager(), -(int64) t.itemID.getRawID(), "Pan"); if (auto* v = volOf (t)) v->setPan (jlimit (-1.0f, 1.0f, v->getPan() + (float) step / 100.0f)); }

    void nudgeBeats (double beats)
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        auto b = edit.tempoSequence.toBeats (tr.getPosition()).inBeats() + beats;
        tr.setPosition (edit.tempoSequence.toTime (te::BeatPosition::fromBeats (jmax (0.0, b))));
        if (moved) moved();
    }
    void shiftLoop (int dir)
    {
        auto& tr = project.getEdit().getTransport();
        auto r = tr.getLoopRange();
        if (r.getLength().inSeconds() <= 0.0) return;
        const double len = r.getLength().inSeconds(), start = r.getStart().inSeconds() + (dir > 0 ? len : -len);
        if (start < 0.0) return;
        tr.setLoopRange ({ te::TimePosition::fromSeconds (start), te::TimeDuration::fromSeconds (len) });
    }

    static bool isArmed (te::Edit& edit, te::Track& t)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        if (at == nullptr) return false;
        for (auto in : edit.getAllInputDevices()) if (te::isOnTargetTrack (*in, *at, 0) && in->isRecordingEnabled (at->itemID)) return true;
        return false;
    }
    static int typeOf (te::Track& t)
    {
        if (t.isFolderTrack()) return KK::group;
        if (TrackHelpers::roleOf (t) == "bus") return KK::bus;
        if (TrackHelpers::isInstrumentTrack (t)) return KK::midi;
        return KK::audio;
    }

    void detachMeter (std::unique_ptr<Meter>& m)
    {
        if (m == nullptr) return;
        if (auto* lm = dynamic_cast<te::LevelMeterPlugin*> (m->plugin.get())) lm->measurer.removeClient (m->client);
        m.reset();
    }
    void attachMeter (int slot, te::Track* t)
    {
        auto& m = meters[(size_t) slot];
        te::Plugin* want = nullptr;
        if (t != nullptr)
        {
            if (auto* at = dynamic_cast<te::AudioTrack*> (t)) want = at->getLevelMeterPlugin();
            else for (auto p : t->pluginList) if (dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr) { want = p; break; }
        }
        if (m != nullptr && m->plugin.get() == want) return;
        detachMeter (m);
        if (auto* lm = dynamic_cast<te::LevelMeterPlugin*> (want))
        {
            m = std::make_unique<Meter>();
            m->plugin = want;
            lm->measurer.addClient (m->client);
        }
    }

    // everything the keyboard shows; only what changed is sent
    void update (bool all)
    {
        if (! connected || ! project.hasEdit()) return;
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        if (all) { sentCc.clear(); sentSx.clear(); sentInstance = "-"; }

        // transport lights (no pause button: playing = Play lit, stopped = Stop lit)
        sendCc (KK::play, tr.isPlaying() ? 1 : 0);
        sendCc (KK::stop, tr.isPlaying() ? 0 : 1);
        sendCc (KK::rec, tr.isRecording() ? 1 : 0);
        sendCc (KK::loop, tr.looping.get() ? 1 : 0);
        sendCc (KK::metro, edit.clickTrackEnabled.get() ? 1 : 0);
        sendCc (KK::autoWrite, edit.getAutomationRecordManager().isWritingAutomation() ? 1 : 0);
        sendCc (KK::count, edit.getCountInMode() != te::Edit::CountIn::none ? 1 : 0);
        // one-shot count-in from the Count-in button: back to "none" once that recording is over
        if (tr.isRecording()) wasRecording = true;
        else if (wasRecording) { wasRecording = false; if (restoreCountIn) { edit.setCountInMode (te::Edit::CountIn::none); restoreCountIn = false; } }

        if (selected() != lastSelected.get()) { lastSelected = selected(); focusBankOnSelection(); }
        if (! dirty && ! all) return;
        dirty = false;

        auto list = tracks();
        bank = jlimit (0, jmax (0, ((list.size() - 1) / KK::bankSize) * KK::bankSize), bank);
        const int sel = list.indexOf (selected());
        sendCc (KK::navBanks, (bank > 0 ? 1 : 0) | (bank + KK::bankSize < list.size() ? 2 : 0));
        sendCc (KK::navTracks, (sel > 0 ? 1 : 0) | (sel < list.size() - 1 ? 2 : 0));
        sendCc (KK::navClips, 3);
        bool anySolo = false;
        for (auto* t : list) anySolo = anySolo || t->isSolo (false);

        for (int s = 0; s < KK::bankSize; ++s)
        {
            auto* t = slotTrack (s);
            attachMeter (s, t);
            if (t == nullptr) { sendSysex (KK::trackAvail, KK::none, s); continue; }
            sendSysex (KK::trackAvail, typeOf (*t), s);
            sendSysex (KK::trackName, 0, s, t->getName().isNotEmpty() ? t->getName() : "Track " + String (bank + s + 1));
            sendSysex (KK::trackSelected, t == selected() ? 1 : 0, s);
            sendSysex (KK::trackMuted, t->isMuted (false) ? 1 : 0, s);
            sendSysex (KK::trackSoloed, t->isSolo (false) ? 1 : 0, s);
            sendSysex (KK::trackMutedBySolo, anySolo && ! t->isSolo (true) ? 1 : 0, s);
            sendSysex (KK::trackArmed, isArmed (edit, *t) ? 1 : 0, s);
            const float db = levelDb (*t);
            sendSysex (KK::trackVolumeText, 0, s, KK::volumeText (db));
            sendCc (KK::knobVolume0 + s, KK::meterValue (db));
            const float pan = volOf (*t) != nullptr ? volOf (*t)->getPan() : 0.0f;
            sendSysex (KK::trackPanText, 0, s, KK::panText (pan));
            sendCc (KK::knobPan0 + s, KK::panValue (pan));
        }
        // the selected track (the keyboard's own Mute / Solo buttons and the encoder in Mixer view)
        if (auto* t = selected())
        {
            sendCc (KK::selAvail, 1);
            sendCc (KK::selMute, t->isMuted (false) ? 1 : 0);
            sendCc (KK::selSolo, t->isSolo (false) ? 1 : 0);
            sendCc (KK::selMutedBySolo, anySolo && ! t->isSolo (true) ? 1 : 0);
        }
        else sendCc (KK::selAvail, 0);
        // the knobs go to the Komplete Kontrol plugin on the selected track (empty = none: the keyboard shows its own view)
        auto inst = selected() != nullptr ? instanceOf (*selected()) : String();
        if (inst != sentInstance) { sentInstance = inst; sendSysex (KK::setInstance, 0, 0, inst, false); }
    }

    void sendMeters()
    {
        // two values per track (left, right), up to the last track shown
        std::vector<uint8> vu;
        int last = -1;
        for (int s = 0; s < KK::bankSize; ++s) if (slotTrack (s) != nullptr) last = s;
        for (int s = 0; s <= last; ++s)
        {
            auto& m = meters[(size_t) s];
            const auto* t = slotTrack (s);
            const bool silent = t == nullptr || m == nullptr || t->isMuted (true);
            const float l = silent ? -200.0f : m->client.getAndClearAudioLevel (0).dB;
            const float r = silent ? -200.0f : m->client.getAndClearAudioLevel (1).dB;
            vu.push_back ((uint8) KK::meterValue (l)); vu.push_back ((uint8) KK::meterValue (r));
        }
        if (last >= 0) sendSysexBytes (KK::trackVu, 2, 0, vu, false);
    }

    void timerCallback() override
    {
        if (! enabledSetting()) { if (input != nullptr) close(); return; }
        // (2026-12-26, commands-7) unplugged: let go of the port, so that it is opened anew when the keyboard is back
        if (input != nullptr && midiListChanged)
        {
            midiListChanged = false;
            bool there = false;
            for (auto& d : MidiInput::getAvailableDevices()) there = there || d.identifier == inId;
            if (! there) { close(); status = "Komplete Kontrol keyboard unplugged"; midiListChanged = true; return; }
        }
        if (! connected)
        {
            // not answered yet: say hello again (the service may still be starting), else look for the keyboard
            if (input != nullptr && ++helloWait >= 90) { if (helloTries < 6) sayHello(); else { status = "Komplete Kontrol keyboard found but it does not answer: open the Komplete Kontrol app once, or restart NI Host Integration Agent"; helloTries = 0; } }
            // (291) no keyboard: looked for again when the system's MIDI devices change (and every 30 s, in case),
            // not by listing every MIDI input and output 3 times... once every 3 seconds on the main thread
            if (input == nullptr && ! sendHook && (midiListChanged || ++scanWait >= 900)) { scanWait = 0; midiListChanged = false; reconnect(); }
            return;
        }
        update (false);
        if (++vuTick % 2 == 0) sendMeters();
        if (vuTick % 15 == 0) dirty = true;       // names / levels changed elsewhere (undo, the mixer, automation)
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
            {
                const std::scoped_lock sl (logLock);
                log.insert (0, m.isController() ? "CC " + String::toHexString (m.getControllerNumber()) + " = " + String (m.getControllerValue()) : m.getDescription());
                while (log.size() > 8) log.remove (log.size() - 1);
            }
            handle (m);
        }
    }
};
