#pragma once
#include "ClipRate.h"
// Max Voice (324): our vocal chain plug-in (design/324_*: deep black body, deep blue detail panel, approved 2026-11-13).
// DSP: maxdsp::MaxVoice stage 3 (2026-11-16, docs/maxvoice/better.md: better than the reference on measured criteria,
// no latency). "Learn whole song" learns the level, the low cut, the tone match, the resonances, the de-esser and the
// output level from the track's clips. Built: Tone (low cut + tone match), Dynamics, Tame (resonances + de-esser);
// Tune is shown as "next".
// State (one ValueTree): intensity, match (-1 = follows Intensity), inDb, outDb, toneOn, dynOn, voiceSpec, refSpec, refName,
// learnt (MaxVoice::Learnt as text).
#include "Common.h"
#include "MaxHardware.h"
#include "maxdsp/MaxVoice.h"
#include "maxdsp/Finite.h"
#include "MaxVoiceHeard.h"

class MaxVoicePlugin : public te::Plugin, private AsyncUpdater
{
public:
    static const char* getPluginName() { return "Max Voice"; }
    static const char* xmlTypeName;

    // (2026-12-26, plugins-42) what can be automated: the bar's knobs and the cards' switches (not TUNE: its switch changes the latency)
    struct KeyParam : public te::AutomatableParameter
    {
        enum Kind { intensity, input, output, mix, sw };
        KeyParam (MaxVoicePlugin& v, Kind k, const char* key, const char* name, float lo, float hi, float d)
            : AutomatableParameter (key, name, v, k == sw ? NormalisableRange<float> (0.0f, 1.0f, 1.0f) : NormalisableRange<float> (lo, hi)), voice (v), kind (k), def (d) {}
        ~KeyParam() override { notifyListenersOfDeletion(); }
        bool isDiscrete() const override { return kind == sw; }
        int getNumberOfStates() const override { return kind == sw ? 2 : 0; }
        float getValueForState (int i) const override { return (float) i; }
        int getStateForValue (float v) const override { return v > 0.5f ? 1 : 0; }
        float snapToState (float v) const override { return kind == sw ? (v > 0.5f ? 1.0f : 0.0f) : v; }
        std::optional<float> getDefaultValue() const override { return def; }
        String valueToString (float v) override { return kind == sw ? String (v > 0.5f ? "On" : "Off") : kind == input || kind == output ? String (v, 1) + " dB" : String (roundToInt (v)) + " %"; }
        float stringToValue (const String& s) override { return kind == sw ? (s.trim().equalsIgnoreCase ("on") || s.getFloatValue() > 0.5f ? 1.0f : 0.0f) : MaxType::number (s); }
        float stated() const { const auto v = voice.state.getProperty (Identifier (paramID), kind == sw ? var (def > 0.5f) : var (def)); return kind == sw ? ((bool) v ? 1.0f : 0.0f) : (float) (double) v; }
        void write (float v, UndoManager* um)
        {
            { const ScopedValueSetter<bool> ours (voice.applying, true); voice.state.setProperty (Identifier (paramID), kind == sw ? var (v > 0.5f) : var ((double) v), um); }
            voice.applyState();
        }
        void parameterChanged (float v, bool byAutomation) override
        {
            if (byAutomation) { moved = true; return; }            // (the audio thread: a render takes it at once, the timer otherwise)
            if (std::abs (stated() - v) > 1.0e-4f) write (v, voice.getUndoManager());
        }
        MaxVoicePlugin& voice; const Kind kind; const float def; std::atomic<bool> moved { false }; float rendered = std::numeric_limits<float>::quiet_NaN();
    };
    MaxVoicePlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto add = [this] (KeyParam::Kind k, const char* key, const char* name, float lo, float hi, float d) { auto* p = new KeyParam (*this, k, key, name, lo, hi, d); addAutomatableParameter (*p); params.add (p); };
        add (KeyParam::intensity, "intensity", "Intensity", 0, 150, 50); add (KeyParam::input, "inDb", "Input", -24, 24, 0);
        add (KeyParam::output, "outDb", "Output", -24, 24, 0); add (KeyParam::mix, "mix", "Mix", 0, 100, 100);
        add (KeyParam::sw, "toneOn", "Tone On", 0, 1, 1); add (KeyParam::sw, "dynOn", "Dynamics On", 0, 1, 1); add (KeyParam::sw, "colorOn", "Color On", 0, 1, 1);
        add (KeyParam::sw, "tameOn", "Tame On", 0, 1, 1); add (KeyParam::sw, "airOn", "Air On", 0, 1, 1); add (KeyParam::sw, "spaceOn", "Space On", 0, 1, 1);
        applyState();             // the Tame mode (and its latency) from the start
    }
    ~MaxVoicePlugin() override { pump.stopTimer(); notifyListenersOfDeletion(); cancelPendingUpdate(); }
    ReferenceCountedArray<te::AutomatableParameter> params;
    te::AutomatableParameter::Ptr paramFor (const String& key) { return getAutomatableParameterByID (key); }
    // automation that played: into the state (the window shows it) and the sound
    struct Pump : public Timer
    {
        MaxVoicePlugin& o; explicit Pump (MaxVoicePlugin& p) : o (p) { if (MessageManager::getInstanceWithoutCreating() != nullptr) startTimerHz (60); }
        void timerCallback() override
        {
            if (o.renderedAt.load() != 0 && Time::getMillisecondCounter() - o.renderedAt.load() < 250) return;      // (a render does this itself)
            const ScopedValueSetter<bool> svs (o.following, true);
            for (auto* p : o.params) if (auto* k = static_cast<KeyParam*> (p); k->moved.exchange (false)) k->write (k->getCurrentValue(), nullptr);
        }
    } pump { *this };
    std::atomic<uint32> renderedAt { 0 }; bool following = false;
    void takeAutomationNow()         // a render: exact at every block
    {
        renderedAt = jmax ((uint32) 1, Time::getMillisecondCounter());
        for (auto* p : params)
        {
            auto* k = static_cast<KeyParam*> (p); if (! k->isAutomationActive()) continue;
            const float v = k->getCurrentValue(); if (v == k->rendered) continue;
            k->rendered = v; k->moved = true; const bool on = v > 0.5f;
            if (k->kind == KeyParam::intensity) mv.setIntensity (v); else if (k->kind == KeyParam::input) mv.setInputDb (v);
            else if (k->kind == KeyParam::output) mv.setOutputDb (v); else if (k->kind == KeyParam::mix) mixNow = v;
            else if (k->paramID == "toneOn") mv.setToneOn (on); else if (k->paramID == "dynOn") mv.setDynamicsOn (on); else if (k->paramID == "colorOn") mv.setColorOn (on);
            else if (k->paramID == "tameOn") mv.setTameOn (on); else if (k->paramID == "airOn") mv.setAirOn (on); else if (k->paramID == "spaceOn") mv.setSpaceOn (on);
        }
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Voice"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    // AIR's width / doubler and SPACE: stereo out, even from a mono voice (the mono input is copied to both sides first)
    int getNumOutputChannelsGivenInputs (int numInputs) override { monoIn = numInputs < 2; return 2; }
    bool needsConstantBufferSize() override             { return false; }
    double getLatencySeconds() override                 { return (double) latency.load() / jmax (1.0, sr); }

    // ---- the state ----
    double intensity() const   { return (double) state.getProperty ("intensity", 50.0); }
    double matchAmount() const { return (double) state.getProperty ("match", -1.0); }
    double inDb() const        { return (double) state.getProperty ("inDb", 0.0); }
    double outDb() const       { return (double) state.getProperty ("outDb", 0.0); }
    bool toneOn() const        { return (bool) state.getProperty ("toneOn", true); }
    bool dynOn() const         { return (bool) state.getProperty ("dynOn", true); }
    // Tame's resonance mode: 0 static, 1 dynamic (both no latency), 2 spectral (the default: the best measured, 21 ms)
    int tameMode() const       { return jlimit (0, 2, (int) state.getProperty ("tameMode", 2)); }
    // AIR: shine (dB; absent = follows Intensity) and its frequency, width, doubler, spread, mono below
    bool airAuto() const       { return ! state.hasProperty ("airDb"); }
    double airDb() const       { return (double) state.getProperty ("airDb", 0.0); }
    double airHz() const       { return (double) state.getProperty ("airHz", 5000.0); }
    double widthPct() const    { return (double) state.getProperty ("width", 100.0); }
    double doublerPct() const  { return (double) state.getProperty ("doubler", 20.0); }
    double spreadMs() const    { return (double) state.getProperty ("spread", 12.0); }
    double monoHz() const      { return (double) state.getProperty ("monoHz", 160.0); }
    double airShownDb() const  { return mv.airNowDb(); }
    // COLOR (design/324_mod_color.png): mode 0 tube / 1 tape / 2 console; drive absent = follows Intensity; even/odd,
    // focus, warmth absent = the mode's own
    int colorMode() const      { return jlimit (0, 2, (int) state.getProperty ("colorMode", 0)); }
    bool colorOn() const       { return (bool) state.getProperty ("colorOn", true); }
    bool colorDriveAuto() const{ return ! state.hasProperty ("colorDrive"); }
    double colorDriveShown() const { return colorDriveAuto() ? maxdsp::MaxVoice::macroAt (intensity()).drive : (double) state["colorDrive"]; }
    double colorMix() const    { return (double) state.getProperty ("colorMix", 100.0); }
    double colorTone() const   { return (double) state.getProperty ("colorTone", 0.0); }
    double colorOut() const    { return (double) state.getProperty ("colorOut", 0.0); }
    double colorEO() const     { return state.hasProperty ("colorEO") ? (double) state["colorEO"] : colorPreview.modeEvenOdd(); }
    double colorFocus() const  { return state.hasProperty ("colorFocus") ? (double) state["colorFocus"] : colorPreview.modeFocusHz(); }
    double colorWarmth() const { return state.hasProperty ("colorWarmth") ? (double) state["colorWarmth"] : colorPreview.modeWarmthDb(); }
    // SPACE (design/324_mod_space.png): echo note 0 1/4, 1/8 dotted, 2 1/8 (sync off: at 120 BPM), feedback, echo level
    // (absent = follows Intensity), room 0 room 1 plate 2 hall 3 lush, decay, pre-delay, reverb level (absent = auto), duck
    int echoNote() const       { return jlimit (0, 2, (int) state.getProperty ("echoNote", 1)); }
    bool echoSync() const      { return (bool) state.getProperty ("echoSync", true); }
    double echoFb() const      { return (double) state.getProperty ("echoFb", 28.0); }
    bool echoAuto() const      { return ! state.hasProperty ("echoDb"); }
    bool reverbAuto() const    { return ! state.hasProperty ("reverbDb"); }
    double echoShownDb() const { return mv.echoNowDb(); }
    double reverbShownDb() const { return mv.reverbNowDb(); }
    int room() const           { return jlimit (0, 3, (int) state.getProperty ("room", 2)); }
    double decaySec() const    { return (double) state.getProperty ("decay", 1.8); }
    double preDelayMs() const  { return (double) state.getProperty ("preDelay", 24.0); }
    double duckPct() const     { return (double) state.getProperty ("duck", 80.0); }
    double echoLo() const      { return (double) state.getProperty ("echoLo", 250.0); }    // the echo's filter (user 2026-11-17)
    double echoHi() const      { return (double) state.getProperty ("echoHi", 6000.0); }
    double revLo() const       { return (double) state.getProperty ("revLo", 250.0); }     // the reverb's EQ (user 2026-11-17 23:47)
    double revHi() const       { return (double) state.getProperty ("revHi", 9000.0); }
    double echoMs() const      { return mv.spaceStage().echoSeconds() * 1000.0; }
    float echoLevelNow() const { return mv.spaceStage().echoLevelDb(); }
    float reverbLevelNow() const { return mv.spaceStage().reverbLevelDb(); }
    float duckNow() const      { return mv.spaceStage().duckDb(); }
    void resetKey (const char* key, const String& undo) { if (! state.hasProperty (key)) return; MaxUndo::begin (*this, undo); state.removeProperty (key, getUndoManager()); applyState(); }
    void resetKeys (const char* a, const char* b, const String& undo)          // (2026-12-26, c7-17) two that belong together: one undo step
    {
        if (! state.hasProperty (a) && ! state.hasProperty (b)) return;
        MaxUndo::begin (*this, undo); state.removeProperty (a, getUndoManager()); state.removeProperty (b, getUndoManager()); applyState();
    }
    // ---- the module pages (design/324_mod_tone / _dyn / _tame.png) and the cards' on / off ----
    void applyStateNow() { applyState(); }
    // ---- TUNE (design/324_mod_tune.png) ----
    // the key: chosen (tuneKey 0..11, tuneMinor) or AUTO KEY (the learnt "Key" if the song was learnt, else what the plug-in
    // has heard so far); clicking notes makes a scale of its own (tuneMask)
    bool tuneAuto() const { return flag ("tuneAuto", false); }   // (user 2026-11-17 23:47) chromatic unless a key is chosen
    static bool parseKey (const String& k, int& root, bool& minor)
    {
        static const char* names[] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int i = 0; i < 12; ++i) if (k.startsWith (String (names[i]) + " ")) { root = i; minor = k.endsWith ("minor"); return true; }
        return false;
    }
    void tuneKey (int& root, bool& minor, bool& known) const
    {
        known = true;
        if (! tuneAuto())
        {
            if (! state.hasProperty ("tuneKey")) { root = 0; minor = false; known = false; return; }   // no key chosen: chromatic
            root = (int) num ("tuneKey", 9); minor = flag ("tuneMinor", true); return;
        }
        if (parseKey (heard ("Key"), root, minor)) return;
        const auto pc = mv.tuneStage().heardClasses(); std::array<double, 12> d {}; double sum = 0;
        for (int i = 0; i < 12; ++i) { d[(size_t) i] = pc[(size_t) i]; sum += pc[(size_t) i]; }
        if (sum > 3.0 && parseKey (MaxVoiceHeard::keyOf (d), root, minor)) return;
        root = 0; minor = false; known = false;   // not known yet: every note (chromatic)
    }
    unsigned tuneMask() const
    {
        if (! tuneAuto() && state.hasProperty ("tuneMask")) return (unsigned) (int) state["tuneMask"] & 0xfffu;
        int r; bool mi, known; tuneKey (r, mi, known);
        return known ? maxdsp::VoiceTune::keyMask (r, mi) : 0xfffu;
    }
    String tuneKeyName() const
    {
        static const char* names[] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        if (! tuneAuto() && state.hasProperty ("tuneMask")) return "Custom";
        int r; bool mi, known; tuneKey (r, mi, known);
        return known ? String (names[r]) + (mi ? " Minor" : " Major") : String ("Chromatic");
    }
    const maxdsp::VoiceTune& tuneNow() const { return mv.tuneStage(); }
    void refreshTune()   // message thread: the key may follow what was heard
    {
        mv.setTune (flag ("tuneOn", false), tuneMask(), num ("tuneSpeed", 20), num ("tuneHum", 30), num ("tuneAmt", 100), flag ("tuneVib", true), flag ("tuneForm", true));
        if (mv.latency() != latency.load()) { latency = mv.latency(); dryPos[0] = dryPos[1] = 0; needRestart = true; triggerAsyncUpdate(); }
    }
    double toneCurveNow (double hz) const { return mv.toneCurveDb (hz); }
    double opt (const char* k) const { return state.hasProperty (k) ? (double) state[k] : std::numeric_limits<double>::quiet_NaN(); }
    double num (const char* k, double def) const { return (double) state.getProperty (k, def); }
    bool flag (const char* k, bool def = true) const { return (bool) state.getProperty (k, def); }
    maxdsp::MaxVoice::Shown shownNow() const { return mv.shown(); }
    double mixPct() const { return num ("mix", 100.0); }
    // the whole chain at another Mix (dry delayed by the latency so they line up)
    // the song's tempo (message thread): the echo follows it
    void syncTempo()
    {
        if (edit.isRendering() || edit.getTransport().isPlaying()) return;       // (the audio thread takes it at the place it plays)
        const double b = edit.tempoSequence.getBpmAt (edit.getTransport().getPosition()); if (std::abs (b - bpm.load()) > 1e-6) { bpm = b; mv.setTempo (b); }
    }
    // what the stage does now, for the display: a copy with the same settings (not the one the audio thread runs)
    const std::array<double, 10>& colorHarmonics() const { return colorHarm; }
    double colorTransfer (double x) const { return colorPreview.transfer (x); }
    void resetColor (const char* key) { if (! state.hasProperty (key)) return; MaxUndo::begin (*this, "Max Voice Color"); state.removeProperty (key, getUndoManager()); applyState(); }
    void setAirAuto() { if (airAuto()) return; MaxUndo::begin (*this, "Max Voice Air"); state.removeProperty ("airDb", getUndoManager()); applyState(); }
    double airCurveDb (double hz) const { return mv.airCurveDb (hz); }
    void set (const Identifier& id, const var& v, const String& undoName)
    {
        if (state.getProperty (id) == v) return;
        if (undoName.isNotEmpty()) MaxUndo::begin (*this, undoName);
        { const ScopedValueSetter<bool> ours (applying, true); state.setProperty (id, v, getUndoManager()); }
        applyState();
    }
    // the Match EQ's effective amount (it follows Intensity until it is set by hand)
    double matchShown() const { return matchAmount() < 0 ? maxdsp::MaxVoice::macroAt (intensity()).match : matchAmount(); }

    // ---- learning ----
    bool isListening() const { return listening; }
    void startListening()
    {
        if (listening || analysing.load()) return;
        mv.learnStart(); listening = true; learnFailed = false;
    }
    void stopListening()   // the audio thread stops feeding first; the result is made one block later (handleAsyncUpdate)
    {
        if (! listening) return;
        mv.stopFeeding(); listening = false; finishAfterBlock = blocks.load() + 2; finishBy = Time::getMillisecondCounter() + 200; tick.startTimer (50);
    }
    // a reference vocal from a file (an isolated / acapella vocal of a finished song): its spectrum becomes the target
    bool loadReference (const File& f, String& message)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) { message = "This file can't be read."; return false; }
        if (listening) { message = "Stop listening first."; return false; }
        ensurePrepared();
        const int maxLen = (int) std::min<int64> (r->lengthInSamples, (int64) (r->sampleRate * 120.0));
        AudioBuffer<float> b ((int) jmin (2u, r->numChannels), maxLen); r->read (&b, 0, maxLen, 0, true, true);
        // the learner runs at the plug-in's rate; the file is taken as it is (the spectrum shape is what counts)
        auto& m = mv.matchEq(); m.learnStart (maxdsp::VoiceMatchEq::Learn::reference, r->sampleRate);
        std::vector<float> mono ((size_t) maxLen);
        for (int i = 0; i < maxLen; ++i) mono[(size_t) i] = b.getNumChannels() > 1 ? 0.5f * (b.getSample (0, i) + b.getSample (1, i)) : b.getSample (0, i);
        m.learnFeed (mono.data(), maxLen);
        if (! m.learnStop()) { message = "Too little voice in this file (needs singing above -50 dBFS)."; return false; }
        MaxUndo::begin (*this, "Max Voice Reference");
        state.setProperty ("refSpec", toText (m.referenceDb()), getUndoManager());
        state.setProperty ("refName", f.getFileNameWithoutExtension(), getUndoManager());
        mv.updateTone();
        message = {}; return true;
    }
    void clearReference()
    {
        mv.matchEq().clearReference(); mv.updateTone();
        MaxUndo::begin (*this, "Max Voice Reference");
        state.removeProperty ("refSpec", getUndoManager()); state.removeProperty ("refName", getUndoManager());
    }
    String referenceName() const { return state.getProperty ("refName", "").toString(); }

    // ---- A / B (design/324_max_voice.png): two settings to compare; the other one is kept in the state ----
    static const StringArray& abKeys() { static const StringArray k { "intensity", "match", "inDb", "outDb", "toneOn", "dynOn", "tameMode", "airDb", "airHz", "width", "doubler", "spread", "monoHz",
                                                    "colorMode", "colorOn", "colorDrive", "colorMix", "colorEO", "colorTone", "colorFocus", "colorWarmth", "colorOut",
                                                    "echoNote", "echoSync", "echoFb", "echoDb", "room", "decay", "preDelay", "reverbDb", "duck", "echoLo", "echoHi", "revLo", "revHi",
                                                    "tameOn", "airOn", "spaceOn", "tSmooth", "tDeess", "tSens", "tRange", "tSpeed", "tHarsh", "tFocus", "tWide",
                                                    "dStyle", "dAmount", "dMix", "dThr", "dRatio", "dAtk", "dRel", "dMakeup",
                                                    "uLowCut", "uMud", "uBody", "uPres", "uSmooth", "mix",
                                                    "tuneOn", "tuneAuto", "tuneKey", "tuneMinor", "tuneMask", "tuneSpeed", "tuneHum", "tuneAmt", "tuneVib", "tuneForm" }; return k; }
    int abSlot() const { return (int) state.getProperty ("abSlot", 0); }
    void switchAB (int slot)
    {
        if (slot == abSlot()) return;
        MaxUndo::begin (*this, slot == 0 ? "Max Voice A" : "Max Voice B");
        auto other = state.getChildWithName ("AB_OTHER");
        ValueTree now ("AB_OTHER");
        for (auto& k : abKeys()) if (state.hasProperty (k)) now.setProperty (k, state[k], nullptr);
        for (auto& k : abKeys())
        {
            if (other.isValid() && other.hasProperty (k)) state.setProperty (k, other[k], getUndoManager());
            else if (! other.isValid()) {}                     // first switch: B starts as a copy of A
            else state.removeProperty (k, getUndoManager());
        }
        if (other.isValid()) state.removeChild (other, getUndoManager());
        state.appendChild (now, getUndoManager());
        state.setProperty ("abSlot", slot, getUndoManager());
        applyState();
    }

    // ---- Learn whole song: the track's clips are read (not played), the Match EQ learns the voice from all of them,
    // and "what it heard" is measured (MaxVoiceHeard.h). Runs in the background; `done` on the message thread ----
    std::atomic<bool> analysing { false };
    // (2026-11-14, found by the mvsong self-test) a Max Voice not in a playing graph yet was never prepared: learning
    // from a file wrote into empty buffers (crash). Prepared here at the project's rate in that case.
    bool preparedOnce = false;
    void ensurePrepared()
    {
        if (preparedOnce) return;
        sr = jmax (8000.0, edit.engine.getDeviceManager().getSampleRate());
        mv.prepare (sr, 1024); restoreSpectra(); applyState();
        preparedOnce = true;
    }
    std::shared_ptr<std::atomic<float>> analyseP = std::make_shared<std::atomic<float>> (0.0f);      // (shared: the worker outlives the plug-in when the project is closed)
    float analyseProgress() const { return analyseP->load(); }
    String heard (const String& k) const { return state.getProperty ("heard" + k, "").toString(); }
    bool learnWholeSong (std::function<void (const String&)> done)
    {
        if (analysing.load() || listening) return false;
        auto* at = dynamic_cast<te::AudioTrack*> (getOwnerTrack());
        if (at == nullptr) { done ("Max Voice is not on a track."); return false; }
        struct Seg { File f; double start, len; float gain; double speed; };      // seconds of the file
        std::vector<Seg> segs;
        for (auto* c : at->getClips())
            if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && ! w->isMuted())
                {
                    // (2026-12-24) what the clip plays: its speed / tempo, its gain (they were left out: another part of the file, another level)
                    const double k = Tools::fileRate (*w);
                    segs.push_back ({ w->getOriginalFile(), w->getPosition().getOffset().inSeconds() * k, w->getPosition().getLength().inSeconds() * k, Decibels::decibelsToGain (w->getGainDB()), k });
                }
        if (segs.empty()) { done ("There are no audio clips on this track."); return false; }
        ensurePrepared();
        analysing = true; *analyseP = 0.0f;
        // (2026-12-24) the worker holds no plug-in: one kept alive past its project crashed when it finished
        auto weak = std::make_shared<te::SafeSelectable<te::Plugin>> (te::makeSafeRef (static_cast<te::Plugin&> (*this)));
        const double intensityNow = intensity();
        const auto refNow = fromText (state.getProperty ("refSpec", "").toString());
        std::thread ([weak, segs, done, intensityNow, refNow, prog = analyseP]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            std::vector<float> mono; double rate = 0;
            const double maxSeconds = 6.0 * 60.0;
            for (auto& s : segs)
            {
                std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (s.f));
                if (r == nullptr) continue;
                if (rate <= 0) rate = r->sampleRate;
                const auto start = (int64) (jmax (0.0, s.start) * r->sampleRate);
                const auto len = (int) jmin ((int64) (s.len * r->sampleRate), r->lengthInSamples - start, (int64) ((maxSeconds - mono.size() / rate) * r->sampleRate));
                if (len <= 0) continue;
                AudioBuffer<float> b ((int) jmin (2u, r->numChannels), len);
                r->read (&b, 0, len, start, true, true);
                auto at = [&] (int i) { i = jlimit (0, len - 1, i); return s.gain * (b.getNumChannels() > 1 ? 0.5f * (b.getSample (0, i) + b.getSample (1, i)) : b.getSample (0, i)); };
                if (std::abs (r->sampleRate - rate) < 0.5) for (int i = 0; i < len; ++i) mono.push_back (at (i));
                else       // a file of another rate: to the first one's
                    for (double q = 0; q < len; q += r->sampleRate / rate) { const int i = (int) q; const float t = (float) (q - i); mono.push_back (at (i) + (at (i + 1) - at (i)) * t); }
                if (mono.size() / rate >= maxSeconds) break;
            }
            *prog = 0.3f;
            String message; bool ok = false;
            std::vector<float> voice;
            MaxVoiceHeard::Result res;
            String learntText;
            if (! mono.empty())
            {
                // the sung pitch first (the low cut follows it), then everything else from the whole take - on copies,
                // the playing instance is not touched (stage 3, MaxVoice::learnTake)
                double p10 = 0;
                res = MaxVoiceHeard::analyse (mono, rate, {}, {}, &p10);
                *prog = 0.5f;
                const auto l = maxdsp::MaxVoice::learnTake (mono.data(), (int) mono.size(), rate, p10, intensityNow, refNow, voice);
                ok = l.valid;
                if (ok)
                {
                    learntText = String (l.toText());
                    maxdsp::VoiceMatchEq tm; tm.prepare (48000.0);
                    const auto target = refNow.size() == (size_t) maxdsp::VoiceMatchEq::kGridN ? refNow : tm.targetDb();
                    MaxVoiceHeard::addSpectrumRows (res, voice, target);
                }
            }
            if (! ok) message = mono.empty() ? "The clips' audio could not be read." : "Too little voice in the clips (needs singing above -50 dBFS).";
            MessageManager::callAsync ([weak, ok, voice, res, message, done, learntText]
            {
                auto* self = dynamic_cast<MaxVoicePlugin*> (weak->get());
                if (self == nullptr) return;
                self->learnt (ok, voice, res, learntText);
                if (done) done (message);
            });
        }).detach();
        return true;
    }
    void learnt (bool ok, const std::vector<float>& voice, const MaxVoiceHeard::Result& res, const String& learntText)
    {
        analysing = false; *analyseP = 1.0f;
        if (! ok) return;
        MaxUndo::begin (*this, "Max Voice Learn whole song");
        state.setProperty ("voiceSpec", toText (voice), getUndoManager());
        state.setProperty ("learnt", learntText, getUndoManager());
        restoreSpectra(); applyState();
        for (auto k : { "Voice", "Level", "Sibilance", "Mud", "Breaths", "Key" }) state.removeProperty (String ("heard") + k, getUndoManager());
        for (auto& k : res.order) state.setProperty ("heard" + k, res.rows[k], getUndoManager());
        learnFailed = false;
    }
    const maxdsp::VoiceMatchEq& matchEq() { return mv.matchEq(); }
    // what the tone stage does now (low cut + tone match + air), for the display; the 3 strongest tone bands
    double toneCurveDb (double hz) const { return mv.toneCurveDb (hz); }
    std::vector<double> toneMarkers() const
    {
        const auto& t = mv.toneMatch(); std::vector<std::pair<double, double>> b;
        if (! t.isLearnt()) return {};
        for (int i = 0; i < maxdsp::VoiceToneMatch::kBands; ++i) b.push_back ({ std::abs (t.bandDb (i)), t.bandHz (i) });
        std::sort (b.begin(), b.end(), [] (auto& x, auto& y) { return x.first > y.first; });
        std::vector<double> hz; for (int i = 0; i < 3 && i < (int) b.size(); ++i) hz.push_back (b[(size_t) i].second);
        std::sort (hz.begin(), hz.end()); return hz;
    }
    const maxdsp::MaxVoice::Learnt& learnt() const { return mv.learnt(); }
    float deessNow() const { return mv.deessDb(); }
    double tameCutNow (double hz) const { return isEnabled() ? mv.tameCutDb (hz) : 0.0; }

    // ---- audio ----
    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        mv.prepare (sr, jmax (512, info.blockSizeSamples));
        preparedOnce = true;
        restoreSpectra(); applyState();
        if (mv.latency() != latency.load()) { latency = mv.latency(); needRestart = true; triggerAsyncUpdate(); }
        for (auto* p : params) static_cast<KeyParam*> (p)->rendered = std::numeric_limits<float>::quiet_NaN();
        mixS = -1.0f;
        dry[0].assign ((size_t) jmax (8192, (int) (sr * 0.18)), 0.0f); dry[1] = dry[0]; dryPos[0] = dryPos[1] = 0;   // the bypass delay: the longest latency (dsp-35: at 192 kHz too)
    }
    void deinitialise() override {}
    void reset() override { pendingReset = true; }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || rc.bufferNumSamples <= 0) return;
        ScopedNoDenormals nd;
        auto& b = *rc.destBuffer; const int nch = jmin (2, b.getNumChannels()), n = rc.bufferNumSamples, s0 = rc.bufferStartSample;
        if (nch <= 0) return;
        if (pendingReset.exchange (false)) mv.reset();
        if (rc.isRendering) takeAutomationNow();
        mv.setDeltaAllowed (! rc.isRendering);          // (2026-12-26, plugins-9)
        if (rc.isPlaying || rc.isRendering)       // (2026-12-24: the tempo where it plays, window open or not)
            if (const double t = edit.tempoSequence.getInternalSequence().getBpmAt (rc.editTime.getStart()); std::abs (t - bpm.load()) > 1e-6) { bpm = t; mv.setTempo (t); }
        // a mono voice arrives in the left channel only (the right one is empty): it goes to both sides, so the chain
        // works on the centred voice (before, AIR's mid / side kept it on the left)
        if (nch == 2 && (monoIn.load() || (! stereoSource.load() && b.getMagnitude (1, s0, n) == 0.0f && b.getMagnitude (0, s0, n) > 0.0f)))
            b.copyFrom (1, s0, b, 0, s0, n);
        float in = 0; for (int c = 0; c < nch; ++c) in = jmax (in, b.getMagnitude (c, s0, n)); inPeak = jmax (inPeak.load(), in);
        float* p[2] = { b.getWritePointer (0, s0), nch > 1 ? b.getWritePointer (1, s0) : nullptr };
        // (2026-12-26, app6-3) a card's switch crossfades. A project from before with a drawn curve on a switch keeps what it had
        const bool inPhase = sound4.load(); bool soft = inPhase;
        if (! soft) { soft = true; for (auto* q : params) if (static_cast<KeyParam*> (q)->kind == KeyParam::sw && q->isAutomationActive()) soft = false; }
        mv.setSoftSwitches (soft);
        for (int i = 0; i < n; i += 1024)   // the DSP's own block limit
        {
            const int m = jmin (1024, n - i); float* q[2] = { p[0] + i, p[1] != nullptr ? p[1] + i : nullptr };
            if (isEnabled())
            {
                const float mxTo = (float) jlimit (0.0, 1.0, mixNow.load() / 100.0), mxFrom = mixS < 0.0f ? mxTo : mixS, mx = jmin (mxTo, mxFrom); mixS = mxTo;
                // (2026-12-26, app6-2) the dry part runs all the time, in time and in phase with the chain (in projects from before only in time: maxVersion under 4)
                maxdsp::silenceBadSamples (q, nch, m);          // (app6-1: the dry part has filters too)
                if (inPhase || mx < 0.999f) for (int c = 0; c < nch; ++c) std::copy (q[c], q[c] + m, mixDry[c].begin());
                if (inPhase)
                {
                    float* d[2] = { mixDry[0].data(), mixDry[1].data() };
                    for (int c = 0; c < nch; ++c) delayDry (c, d[c], m);
                    mv.alignDry (d, nch, m);
                }
                mv.process (q, nch, m);
                if (mx < 0.999f)
                    for (int c = 0; c < nch; ++c)
                    { float* d = mixDry[c].data(); if (! inPhase) delayDry (c, d, m); for (int k = 0; k < m; ++k) q[c][k] = d[k] + (q[c][k] - d[k]) * (mxFrom + (mxTo - mxFrom) * (float) (k + 1) / (float) m); }
            }
            else for (int c = 0; c < nch; ++c) delayDry (c, q[c], m);   // bypassed: the same latency
        }
        float out = 0; for (int c = 0; c < nch; ++c) out = jmax (out, b.getMagnitude (c, s0, n)); outPeak = jmax (outPeak.load(), out);
        gr = jmax (gr.load(), isEnabled() ? mv.grDb.load() : 0.0f);
        // the display's analyser: the output, mono
        const int free = scope.getFreeSpace();
        if (free >= n)
        {
            int a1, n1, a2, n2; scope.prepareToWrite (n, a1, n1, a2, n2);
            for (int i = 0; i < n1; ++i) scopeBuf[(size_t) (a1 + i)] = nch > 1 ? 0.5f * (p[0][i] + p[1][i]) : p[0][i];
            for (int i = 0; i < n2; ++i) scopeBuf[(size_t) (a2 + i)] = nch > 1 ? 0.5f * (p[0][n1 + i] + p[1][n1 + i]) : p[0][n1 + i];
            scope.finishedWrite (n1 + n2);
        }
        // the stereo field: L / R pairs, every 4th sample
        if (nch > 1 && scopeLR.getFreeSpace() >= n / 4 + 1)
        {
            const int m = n / 4; int a1, n1, a2, n2; scopeLR.prepareToWrite (m, a1, n1, a2, n2);
            for (int i = 0; i < n1; ++i) { lrBuf[(size_t) (a1 + i) * 2] = p[0][i * 4]; lrBuf[(size_t) (a1 + i) * 2 + 1] = p[1][i * 4]; }
            for (int i = 0; i < n2; ++i) { lrBuf[(size_t) (a2 + i) * 2] = p[0][(n1 + i) * 4]; lrBuf[(size_t) (a2 + i) * 2 + 1] = p[1][(n1 + i) * 4]; }
            scopeLR.finishedWrite (n1 + n2);
        }
        blocks.fetch_add (1);
    }
    int readLR (float* dst, int maxPairs)
    {
        int a1, n1, a2, n2; scopeLR.prepareToRead (jmin (maxPairs, scopeLR.getNumReady()), a1, n1, a2, n2);
        for (int i = 0; i < n1 * 2; ++i) dst[i] = lrBuf[(size_t) a1 * 2 + (size_t) i];
        for (int i = 0; i < n2 * 2; ++i) dst[n1 * 2 + i] = lrBuf[(size_t) a2 * 2 + (size_t) i];
        scopeLR.finishedRead (n1 + n2); return n1 + n2;
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        state.copyPropertiesAndChildrenFrom (v, nullptr);
        restoreSpectra(); applyState();
    }
    std::unique_ptr<EditorComponent> createEditor() override;

    // the window's readings (the highest since it last read them)
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, gr { 0.0f };
    int readScope (float* dst, int max)
    {
        int a1, n1, a2, n2; scope.prepareToRead (jmin (max, scope.getNumReady()), a1, n1, a2, n2);
        for (int i = 0; i < n1; ++i) dst[i] = scopeBuf[(size_t) (a1 + i)];
        for (int i = 0; i < n2; ++i) dst[n1 + i] = scopeBuf[(size_t) (a2 + i)];
        scope.finishedRead (n1 + n2); return n1 + n2;
    }
    double sampleRate() const { return sr; }

private:
    maxdsp::MaxVoice mv;
    maxdsp::VoiceColor colorPreview; std::array<double, 10> colorHarm {}; std::atomic<double> bpm { 0.0 };
    double sr = 48000.0;
    std::atomic<int> latency { 0 };
    std::atomic<bool> pendingReset { false };
    std::atomic<int64> blocks { 0 }; int64 finishAfterBlock = -1;
    bool listening = false;
    AbstractFifo scope { 1 << 15 }; std::vector<float> scopeBuf = std::vector<float> (1 << 15);
    AbstractFifo scopeLR { 1 << 13 }; std::vector<float> lrBuf = std::vector<float> (2 << 13);
    std::vector<float> dry[2]; int dryPos[2] {};
    std::atomic<bool> monoIn { false }, stereoSource { false };       // (a stereo file with sound on the left only stays there)
    std::array<std::vector<float>, 2> mixDry { std::vector<float> (1024), std::vector<float> (1024) };

    float mixS = -1.0f;
    void delayDry (int c, float* x, int n)
    {
        if (x == nullptr) return;
        auto& d = dry[c]; const int L = latency.load(); if (L <= 1 || L > (int) d.size()) return;
        int& p = dryPos[c]; for (int k = 0; k < n; ++k) { const float o = d[(size_t) p]; d[(size_t) p] = x[k]; x[k] = o; p = (p + 1) % L; }
    }
    static String toText (const std::vector<float>& v) { String s; for (auto f : v) s << String (f, 2) << " "; return s.trim(); }
    static std::vector<float> fromText (const String& s)
    { std::vector<float> v; for (auto& t : StringArray::fromTokens (s, " ", "")) if (t.isNotEmpty()) v.push_back (t.getFloatValue()); return v; }
    void restoreSpectra()
    {
        auto& m = mv.matchEq();
        const auto ref = fromText (state.getProperty ("refSpec", "").toString());
        if ((int) ref.size() == maxdsp::VoiceMatchEq::kGridN) m.setReferenceSpectrum (ref); else m.clearReference();
        const auto voice = fromText (state.getProperty ("voiceSpec", "").toString());
        if ((int) voice.size() == maxdsp::VoiceMatchEq::kGridN) m.setVoiceSpectrum (voice); else m.clearVoice();   // (Undo of a Listen)
        mv.setLearnt (maxdsp::MaxVoice::Learnt::fromText (state.getProperty ("learnt", "").toString().toStdString()));
        mv.updateTone();
    }
    std::atomic<bool> sound4 { true };
    std::atomic<float> mixNow { 100.0f };        // (the audio thread does not read the project's state)
    void applyState()
    {
        sound4 = MaxState::version (state) >= 4;
        mixNow = (float) mixPct(); mv.setCardsAlone (MaxState::fixed (state));
        mv.setInputDb (inDb()); mv.setOutputDb (outDb()); mv.setToneOn (toneOn()); mv.setDynamicsOn (dynOn());
        mv.setTameOn (flag ("tameOn")); mv.setAirOn (flag ("airOn")); mv.setSpaceOn (flag ("spaceOn"));
        mv.setTune (flag ("tuneOn", false), tuneMask(), num ("tuneSpeed", 20), num ("tuneHum", 30), num ("tuneAmt", 100), flag ("tuneVib", true), flag ("tuneForm", true));
        mv.setTameUser (opt ("tSmooth"), opt ("tDeess"), num ("tSens", 75), num ("tRange", 12), (int) num ("tSpeed", 1), num ("tHarsh", 0),
                        num ("tFocus", 4500), flag ("tWide", false), flag ("tDelta", false));
        mv.setDynUser ((int) num ("dStyle", 1), opt ("dAmount"), opt ("dMix"), opt ("dThr"), opt ("dRatio"), opt ("dAtk"), opt ("dRel"), num ("dMakeup", 0));
        mv.setToneUser (opt ("uLowCut"), opt ("uMud"), num ("uBody", 0), num ("uPres", 0), num ("uSmooth", 100));
        if ((int) mv.getTameMode() != tameMode()) mv.setTameMode ((maxdsp::MaxVoice::TameMode) tameMode());
        mv.setAir (airAuto() ? std::numeric_limits<double>::quiet_NaN() : airDb(), airHz());
        mv.setWidth (widthPct(), doublerPct(), spreadMs(), monoHz());
        {
            const double nan = std::numeric_limits<double>::quiet_NaN();
            const auto mode = (maxdsp::VoiceColor::Mode) colorMode();
            auto opt = [&] (const char* k) { return state.hasProperty (k) ? (double) state[k] : nan; };
            mv.setColor (mode, opt ("colorDrive"), colorMix(), opt ("colorEO"), colorTone(), opt ("colorFocus"), opt ("colorWarmth"), colorOut());
            mv.setColorOn (colorOn());
            colorPreview.prepare (48000.0); colorPreview.setMode (mode);
            colorPreview.setDrive (colorDriveShown()); colorPreview.setMix (colorOn() ? colorMix() : 0.0);
            colorPreview.setEvenOdd (opt ("colorEO")); colorPreview.setTone (colorTone()); colorPreview.setFocus (opt ("colorFocus")); colorPreview.setWarmth (opt ("colorWarmth"));
            colorHarm = colorPreview.harmonics (-12.0);
            auto optS = [&] (const char* k) { return state.hasProperty (k) ? (double) state[k] : nan; };
            mv.setSpace ((maxdsp::VoiceSpace::Note) echoNote(), echoSync(), echoFb(), optS ("echoDb"), (maxdsp::VoiceSpace::Room) room(),
                         decaySec(), preDelayMs(), optS ("reverbDb"), duckPct());
            mv.setEchoFilter (echoLo(), echoHi()); mv.setReverbFilter (revLo(), revHi());
            syncTempo();
        }
        if (mv.latency() != latency.load()) { latency = mv.latency(); dryPos[0] = dryPos[1] = 0; needRestart = true; triggerAsyncUpdate(); }
        if (matchAmount() < 0) mv.setMatchAuto();           // (2026-12-26, plugins-7: back to automatic kept the last amount)
        mv.setIntensity (intensity());
        if (matchAmount() >= 0) mv.setMatchAmount (matchAmount());
        if (! following)
            for (auto* p : params) { auto* k = static_cast<KeyParam*> (p); if (const float v = k->stated(); std::abs (v - k->getCurrentExplicitValue()) > 1.0e-4f) k->setParameter (v, dontSendNotification); }
    }
    // (2026-12-24) Undo / Redo changes the state only: the sound follows it here (the setters above apply it at once themselves)
    void valueTreePropertyChanged (ValueTree& v, const Identifier& p) override
    {
        te::Plugin::valueTreePropertyChanged (v, p);
        if (applying || v != state || p == te::IDs::enabled || p.toString().startsWith ("window") || p.toString().startsWith ("heard")) return;
        if (p == Identifier ("voiceSpec") || p == Identifier ("refSpec") || p == Identifier ("learnt")) spectraDirty = true;
        stateDirty = true; triggerAsyncUpdate();
    }
    juce::uint32 finishBy = 0;
    // (2026-12-24) in the plug-in, not in its window: the echo and AUTO KEY followed the song only while the window was open
    struct Tick : public Timer
    {
        int round = 0;
        MaxVoicePlugin& o; explicit Tick (MaxVoicePlugin& p) : o (p) { if (MessageManager::getInstanceWithoutCreating() != nullptr) startTimer (250); }
        ~Tick() override { stopTimer(); }
        void timerCallback() override
        {
            if (o.finishAfterBlock >= 0) { o.handleAsyncUpdate(); if (o.finishAfterBlock < 0) startTimer (250); return; }
            if (getTimerInterval() != 250) startTimer (250);
            if (! o.preparedOnce) return;
            o.syncTempo();
            if (++round % 4 == 1)
            {
                bool st = false;
                if (auto* t = dynamic_cast<te::ClipTrack*> (o.getOwnerTrack()))
                    for (auto* c : t->getClips()) if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) if (w->getWaveInfo().numChannels > 1) { st = true; break; }
                o.stereoSource = st;
            }
            if (o.flag ("tuneOn", false) && o.tuneAuto()) o.refreshTune();
        }
    } tick { *this };
    bool applying = false, stateDirty = false, spectraDirty = false, needRestart = false;
    void handleAsyncUpdate() override
    {
        if (std::exchange (stateDirty, false))
        {
            if (std::exchange (spectraDirty, false)) restoreSpectra();
            applyState();
        }
        if (finishAfterBlock >= 0)
        {
            if (blocks.load() < finishAfterBlock && isEnabled() && Time::getMillisecondCounter() < finishBy) return;   // wait for the audio thread (the timer asks again; a resting plug-in gets no blocks)
            finishAfterBlock = -1;
            if (mv.finishLearning())
            {
                MaxUndo::begin (*this, "Max Voice Listen");
                state.setProperty ("voiceSpec", toText (mv.matchEq().voiceDb()), getUndoManager());
                learnFailed = false;
            }
            else learnFailed = true;
            return;
        }
        if (std::exchange (needRestart, false)) edit.restartPlayback();   // a new latency
    }
public:
    bool learnFailed = false;   // the last listen heard too little voice (the window says so)
private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxVoicePlugin)
};

inline const char* MaxVoicePlugin::xmlTypeName = "MaxVoice";

//==============================================================================
// The window (design/324_mod_*.png): the chain row (IN meter, seven module cards with live mini pictures, OUT meter),
// the chosen module's deep-blue detail panel, and the status bar (Listen, Reference, Intensity, Input / Output / Mix).
// Everything moves through eased values on a 60 Hz timer, so the pictures glide instead of jumping.
class MaxVoiceEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxVoiceEditor (MaxVoicePlugin& p) : plugin (p)
    {
        setSize (1180, 760);
        fftIn.assign ((size_t) fftN, 0.0f); spec.assign ((size_t) bins, -90.0f); peak = spec;
        for (auto& v : grHist) v = 0;
        if (plugin.state.hasProperty ("shotSel")) selected = jlimit (0, (int) numMods - 1, (int) plugin.state["shotSel"]);   // screenshot hook (mvtame)
        demo = (bool) plugin.state.getProperty ("shotDemo", false);
        startTimerHz (60);
    }
    ~MaxVoiceEditor() override { stopTimer(); }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    // ---- colours (the approved mockup) ----
    const Colour body0 { 0xff0b0c11 }, body1 { 0xff050608 }, card0 { 0xff151824 }, card1 { 0xff0c0e14 }, edge { 0xff1e2130 },
                 blue { 0xff2a5bff }, blueHi { 0xff4d78ff }, pink { 0xffff4daa }, dimTxt { 0xff7a85a8 }, lightTxt { 0xffdfe4f2 };

    enum Mod { tune, tone, dyn, color, tame, air, space, numMods };
    static const char* modName (int m) { static const char* n[] { "TUNE", "TONE", "DYNAMICS", "COLOR", "TAME", "AIR", "SPACE" }; return n[m]; }
    static bool built (int) { return true; }

    // ---- geometry ----
    Rectangle<float> cardR (int m) const { const float x0 = 74, w = (getWidth() - 148 - 6 * 16) / 7.0f; return { x0 + m * (w + 16), 58, w, 132 }; }
    Rectangle<float> inMeterR() const  { return { 26, 58, 30, 132 }; }
    Rectangle<float> outMeterR() const { return { (float) getWidth() - 56, 58, 30, 132 }; }
    Rectangle<float> detailR() const   { return { 26, 206, (float) getWidth() - 52, 482 }; }
    Rectangle<float> vizR() const      { auto d = detailR(); return { d.getX() + 24, d.getY() + 54, 640, 300 }; }
    Rectangle<float> bigR() const      { auto d = detailR(); return { d.getX() + 680, d.getY() + 54, d.getWidth() - 704, 300 }; }
    Rectangle<float> rowR (int k, int n) const
    { auto d = detailR(); const float w = (d.getWidth() - 48 - (n - 1) * 12) / n; return { d.getX() + 24 + k * (w + 12), d.getBottom() - 112, w, 92 }; }
    // the bottom bar (design/324_mod_*.png): settings, Analysis, Listen again, Intensity, Input / Output / Mix
    Rectangle<float> gearR() const     { return { 26, (float) getHeight() - 52, 36, 36 }; }
    Rectangle<float> analysisR() const { return { 70, (float) getHeight() - 52, 118, 36 }; }
    Rectangle<float> againR() const    { return { 196, (float) getHeight() - 52, 124, 36 }; }
    Rectangle<float> intensityR() const{ return { 330, (float) getHeight() - 52, 250, 36 }; }
    Rectangle<float> inputR() const    { return { 594, (float) getHeight() - 52, 132, 36 }; }
    Rectangle<float> outputR() const   { return { 732, (float) getHeight() - 52, 132, 36 }; }
    Rectangle<float> mixR() const      { return { 870, (float) getHeight() - 52, 112, 36 }; }
    // the cards' on / off switch (top right)
    Rectangle<float> toggleR (int m) const { const auto r = cardR (m); return { r.getRight() - 32, r.getY() + 10, 22, 12 }; }
    static const char* onKey (int m)
    { switch (m) { case 0: return "tuneOn"; case 1: return "toneOn"; case 2: return "dynOn"; case 3: return "colorOn"; case 4: return "tameOn"; case 5: return "airOn"; case 6: return "spaceOn"; default: return nullptr; } }
    Rectangle<float> bypassR() const   { return { (float) getWidth() - 116, 14, 90, 28 }; }
    // (design/324_max_voice.png, in the 324_mod look) A | B and Learn whole song, left of ON / BYPASS
    Rectangle<float> songR() const     { return { (float) getWidth() - 116 - 12 - 170, 14, 170, 28 }; }
    Rectangle<float> aR() const        { return { songR().getX() - 12 - 86, 14, 42, 28 }; }
    Rectangle<float> bR() const        { return { songR().getX() - 12 - 42, 14, 42, 28 }; }

    void paint (Graphics& g) override
    {
        { ColourGradient bg (body0, 0, 0, body1, 0, (float) getHeight(), false); g.setGradientFill (bg); g.fillAll(); }
        // top bar
        g.setColour (Colour (0xff9aa3bd)); g.setFont (MaxHW::font (12.0f, false, 0.42f)); g.drawText ("MAX", Rectangle<float> (26, 14, 60, 28), Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (MaxHW::font (12.0f, true, 0.42f)); g.drawText ("VOICE", Rectangle<float> (78, 14, 120, 28), Justification::centredLeft);
        pill (g, bypassR(), plugin.isEnabled() ? "ON" : "BYPASS", plugin.isEnabled());
        pill (g, aR(), "A", plugin.abSlot() == 0);
        pill (g, bR(), "B", plugin.abSlot() == 1);
        pill (g, songR(), plugin.analysing.load() ? String ("Learning the song") + String (CharPointer_UTF8 ("\xe2\x80\xa6")) : String ("Learn whole song"), plugin.analysing.load());
        // meters and cards
        meter (g, inMeterR(), "IN", inShow);
        meter (g, outMeterR(), "OUT", outShow);
        for (int m = 0; m < numMods; ++m)
        {
            if (m > 0) { const auto a = cardR (m - 1), b = cardR (m); wire (g, a.getRight(), b.getX(), a.getCentreY(), m); }
            card (g, m);
        }
        wire (g, inMeterR().getRight(), cardR (0).getX(), cardR (0).getCentreY(), 0);
        wire (g, cardR (numMods - 1).getRight(), outMeterR().getX(), cardR (0).getCentreY(), 7);
        detail (g);
        statusBar (g);
        if (showAnalysis) analysisOverlay (g);
    }

    // ---- TONE / DYNAMICS / TAME pages (design/324_mod_tone / _dyn / _tame.png): one knob description per knob ----
    struct KSpec
    {
        const char* label; const char* key; double lo, hi, def, step; bool log;
        std::function<double()> autoV;               // null: no automatic value (absent = def)
        std::function<String (double)> text;
    };
    static String sgnDb (double x, int dec = 1) { return (x > 0.04 ? "+" : x < -0.04 ? String::fromUTF8 ("\xe2\x88\x92") : String()) + String (std::abs (x), dec) + " dB"; }
    static String hzText (double x) { return x >= 1000 ? String (x / 1000.0, 1) + " kHz" : String (roundToInt (x)) + " Hz"; }
    double specValue (const KSpec& k) const { return plugin.state.hasProperty (k.key) ? (double) plugin.state[k.key] : k.autoV ? k.autoV() : k.def; }
    bool specAuto (const KSpec& k) const { return k.autoV && ! plugin.state.hasProperty (k.key); }
    float spec01 (const KSpec& k) const
    {
        const double v = jlimit (k.lo, k.hi, specValue (k));
        return (float) (k.log ? std::log (v / k.lo) / std::log (k.hi / k.lo) : (v - k.lo) / (k.hi - k.lo));
    }
    std::vector<KSpec> rowSpecs() const
    {
        const auto sh = plugin.shownNow();
        auto pct = [] (double v) { return String (roundToInt (v)) + " %"; };
        if (selected == tune)
            return { { "SPEED", "tuneSpeed", 0, 200, 20, 1, false, nullptr, [] (double v) { return String (roundToInt (v)) + " ms"; } },
                     { "HUMANIZE", "tuneHum", 0, 100, 30, 1, false, nullptr, pct },
                     { "AMOUNT", "tuneAmt", 0, 100, 100, 1, false, nullptr, pct } };
        if (selected == tone)
            return { { "LOW CUT", "uLowCut", 20, 400, 100, 1, true, [sh] { return sh.lowCut; }, hzText },
                     { "MUD", "uMud", -12, 0, -8, 0.1, false, [sh] { return sh.mud; }, [] (double v) { return sgnDb (v); } },
                     { "BODY", "uBody", -6, 6, 0, 0.1, false, nullptr, [] (double v) { return sgnDb (v); } },
                     { "PRESENCE", "uPres", -6, 6, 0, 0.1, false, nullptr, [] (double v) { return sgnDb (v); } },
                     { "AIR", "airDb", -6, 12, 0, 0.1, false, [this] { return plugin.airShownDb(); }, [] (double v) { return sgnDb (v); } } };
        if (selected == dyn)
            return { { "THRESHOLD", "dThr", -50, 0, -18, 0.5, false, [sh] { return sh.thr; }, [] (double v) { return sgnDb (v); } },
                     { "RATIO", "dRatio", 1, 20, 3, 0.1, true, [sh] { return sh.ratio; }, [] (double v) { return (v < 10 ? String (v, 1) : String (roundToInt (v))) + " : 1"; } },
                     { "ATTACK", "dAtk", 0.1, 100, 2, 0.1, true, [sh] { return sh.attack; }, [] (double v) { return (v < 10 ? String (v, 1) : String (roundToInt (v))) + " ms"; } },
                     { "RELEASE", "dRel", 10, 1000, 50, 1, true, [sh] { return sh.release; }, [] (double v) { return String (roundToInt (v)) + " ms"; } },
                     { "MAKEUP", "dMakeup", -12, 12, 0, 0.1, false, nullptr, [] (double v) { return sgnDb (v); } } };
        // TAME
        return { { "SENSITIVITY", "tSens", 0, 100, 75, 1, false, nullptr, pct },
                 { "FOCUS", "tFocus", 2000, 12000, 4500, 10, true, nullptr, hzText },
                 { "RANGE", "tRange", 0, 24, 12, 0.5, false, nullptr, [] (double v) { return sgnDb (-v); } },
                 { "SPEED", "tSpeed", 0, 2, 1, 1, false, nullptr, [] (double v) { const int i = roundToInt (v); return String (i == 0 ? "fast" : i == 2 ? "slow" : "medium"); } },
                 { "HARSH", "tHarsh", 0, 6, 0, 0.1, false, nullptr, [] (double v) { return sgnDb (-v); } } };
    }
    std::vector<KSpec> bigSpecs() const
    {
        const auto sh = plugin.shownNow();
        auto pct = [] (double v) { return String (roundToInt (v)) + " %"; };
        if (selected == dyn) return { { "AMOUNT", "dAmount", 0, 100, 50, 1, false, [sh] { return sh.compress; }, pct },
                                      { "MIX", "dMix", 0, 100, 100, 1, false, [sh] { return sh.mix; }, pct } };
        if (selected == tame) return { { "SMOOTH", "tSmooth", 0, 150, 100, 1, false, [sh] { return sh.smooth; }, pct },
                                       { "DE-ESS", "tDeess", 0, 150, 100, 1, false, [sh] { return sh.deess; }, pct } };
        return {};
    }
    std::vector<KSpec> dragSpecs;   // what is being dragged (kept from the press)
    Rectangle<float> smoothR() const { const auto b = bigR(); return { b.getX() + 30, b.getBottom() - 56, b.getWidth() - 60, 30 }; }
    Rectangle<float> orbR() const { return bigR().withTrimmedBottom (70); }
    // the numbered nodes on the TONE curve: 1 low cut (left / right), 2 body, 3 mud (deepest cut), 4 presence, 5 air (up / down)
    Point<float> nodePos (int i) const
    {
        const auto plot = vizR().reduced (0, 14).withTrimmedBottom (14);
        const auto sh = plugin.shownNow();
        const double hz[5] = { sh.lowCut, 220.0, plugin.learnt().mudHz > 0 ? plugin.learnt().mudHz : 350.0, 3500.0, plugin.airHz() * 1.6 };
        const float x = fx ((float) jlimit (30.0, 18000.0, hz[i]), plot);
        const float db = i == 2 ? (float) sh.mud * 0.5f : (float) plugin.toneCurveNow (hz[i]);
        return { x, jlimit (plot.getY() + 10, plot.getBottom() - 10, plot.getY() + plot.getHeight() * (36.0f / 86.0f) - db * 5.0f) };
    }
    void chips (Graphics& g)
    {
        if (selected == tone)
        {
            const String ref = plugin.referenceName().isNotEmpty() ? "REF " + String::fromUTF8 ("\xc2\xb7 ") + plugin.referenceName() : String ("REF ") + String::fromUTF8 ("\xc2\xb7 target");
            pill (g, colorModeR (0), plugin.analysing.load() ? "LEARNING" : "LEARN", plugin.analysing.load());
            pill (g, colorModeR (1), ref, plugin.referenceName().isNotEmpty());
            pill (g, colorModeR (2), plugin.isListening() ? "LIVE " + String::fromUTF8 ("\xe2\x97\x8f") : String ("LIVE"), plugin.isListening());
        }
        if (selected == dyn) { static const char* n[] { "FET", "OPTO", "PARALLEL" }; for (int i = 0; i < 3; ++i) pill (g, colorModeR (i), n[i], (int) plugin.num ("dStyle", 1) == i); }
        if (selected == tame)
        {
            const bool w = plugin.flag ("tWide", false);
            pill (g, colorModeR (0), "WIDE", w); pill (g, colorModeR (1), "SPLIT", ! w);
            pill (g, colorModeR (2), String::fromUTF8 ("\xce\x94 LISTEN"), plugin.flag ("tDelta", false));
        }
    }
    void pageControls (Graphics& g)
    {
        chips (g);
        const auto big = bigSpecs();
        if (big.empty())   // TONE: the match orb and the smoothness slider
        {
            const auto b = bigR();
            g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (b, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (b, 18, 1);
            const auto o = orbR();
            orb (g, o.withTrimmedBottom (40), matchEase / 100.0f);
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (10.0f, true, 0.22f));
            g.drawText (plugin.matchAmount() < 0 ? "MATCH (AUTO)" : "MATCH", Rectangle<float> (o.getX(), o.getBottom() - 44, o.getWidth() / 2 + 20, 30), Justification::centredRight);
            g.setColour (Colours::white); g.setFont (FontOptions (26.0f));
            g.drawText (String (roundToInt (matchEase)) + " %", Rectangle<float> (o.getCentreX() + 30, o.getBottom() - 48, o.getWidth() / 2 - 30, 36), Justification::centredLeft);
            const auto sr = smoothR(); const double sv = plugin.num ("uSmooth", 100) / 100.0;
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (9.5f, true, 0.22f)); g.drawText ("SMOOTH", sr.withHeight (14).translated (0, -10), Justification::centredLeft);
            g.setColour (Colours::white); g.setFont (FontOptions (12.0f)); g.drawText (String (roundToInt (sv * 100)) + " %", sr.withHeight (14).translated (0, -10), Justification::centredRight);
            const auto t = Rectangle<float> (sr.getX(), sr.getCentreY() + 2, sr.getWidth(), 5);
            g.setColour (Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (t, 2.5f);
            ColourGradient ig (blueHi, t.getX(), 0, Colours::white, t.getRight(), 0, false); g.setGradientFill (ig); g.fillRoundedRectangle (t.withWidth (t.getWidth() * (float) sv), 2.5f);
            g.setColour (Colours::white); g.fillRoundedRectangle (Rectangle<float> (26, 18).withCentre ({ t.getX() + t.getWidth() * (float) sv, t.getCentreY() }), 7);
            g.setColour (Colour (0xff9fb2f0)); g.setFont (FontOptions (11.0f));
            g.drawText ("gentle", t.withY (t.getBottom() + 4).withHeight (14), Justification::centredLeft);
            g.drawText ("exact", t.withY (t.getBottom() + 4).withHeight (14), Justification::centredRight);
        }
        for (size_t i = 0; i < big.size(); ++i)
        {
            const auto& k = big[i];
            const auto r = bigCardR ((int) i);
            g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (r, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 18, 1);
            const float D = jmin (r.getWidth() - 70, 150.0f);
            const auto d = Rectangle<float> (D, D).withCentre ({ r.getCentreX(), r.getY() + 34 + D / 2 });
            dial (g, d, spec01 (k));
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (10.0f, true, 0.22f));
            g.drawText (String (k.label) + (specAuto (k) ? " (AUTO)" : ""), Rectangle<float> (r.getX(), d.getBottom() + 22, r.getWidth(), 18), Justification::centred);
            g.setColour (Colours::white); g.setFont (FontOptions (28.0f));
            g.drawText (k.text (specValue (k)), Rectangle<float> (r.getX(), d.getBottom() + 44, r.getWidth(), 34), Justification::centred);
        }
        const auto row = rowSpecs();
        for (size_t i = 0; i < row.size(); ++i)
            knobCard (g, (int) i, String (row[i].label) + (specAuto (row[i]) ? " (AUTO)" : ""), row[i].text (specValue (row[i])), spec01 (row[i]));
    }
    void pageMouseDown (Point<float> p)
    {
        if (colorModeR (0).contains (p) || colorModeR (1).contains (p) || colorModeR (2).contains (p))
        {
            const int i = colorModeR (0).contains (p) ? 0 : colorModeR (1).contains (p) ? 1 : 2;
            if (selected == tone)
            {
                if (i == 0) learnSong();
                if (i == 1) referenceMenu();
                if (i == 2) { if (plugin.isListening()) plugin.stopListening(); else plugin.startListening(); }
            }
            if (selected == dyn) plugin.set ("dStyle", i, "Max Voice Dynamics style");
            if (selected == tame) { if (i < 2) plugin.set ("tWide", i == 0, "Max Voice De-ess"); else plugin.set ("tDelta", ! plugin.flag ("tDelta", false), "Max Voice Delta"); }
            repaint(); return;
        }
        if (selected == tone)
        {
            for (int i = 0; i < 5; ++i) if (nodePos (i).getDistanceFrom (p) < 14.0f)
            { dragKind = 340 + i; dragPos0 = p; dragSpecs = rowSpecs(); dragStart = specValue (dragSpecs[(size_t) (i == 0 ? 0 : i == 1 ? 2 : i == 2 ? 1 : i)]); MaxUndo::begin (plugin, "Max Voice Tone"); return; }
            if (smoothR().expanded (0, 10).contains (p)) { dragKind = 330; MaxUndo::begin (plugin, "Max Voice Smooth"); pageDrag (p); return; }      // (2026-12-26, plugins-37: the step first)
        }
    }
    void setSpec (const KSpec& k, double v)
    {
        v = jlimit (k.lo, k.hi, v); v = std::round (v / k.step) * k.step;
        plugin.set (k.key, v, {});
    }
    void pageDrag (Point<float> p) { const auto t = smoothR(); plugin.set ("uSmooth", jlimit (0.0, 100.0, std::round ((p.x - t.getX()) / t.getWidth() * 100.0)), {}); }
    void pageDrag (const MouseEvent& e, double d)
    {
        if (dragKind == 330) { pageDrag (e.position); return; }
        if (dragKind >= 340 && dragKind < 345)
        {
            const int i = dragKind - 340; const auto plot = vizR().reduced (0, 14).withTrimmedBottom (14);
            if (i == 0) { const double hz = 30.0 * std::pow (20000.0 / 30.0, (e.position.x - plot.getX()) / plot.getWidth()); setSpec (dragSpecs[0], hz); return; }
            const double dy = -(e.position.y - dragPos0.y) / 5.0;   // the curve's scale: 5 px per dB
            const size_t si = i == 1 ? 2 : i == 2 ? 1 : (size_t) i;
            setSpec (dragSpecs[si], dragStart + (i == 2 ? dy * 2.0 : dy));
            return;
        }
        const size_t i = (size_t) (dragKind >= 320 ? dragKind - 320 : dragKind - 300);
        if (i >= dragSpecs.size()) return;
        const auto& k = dragSpecs[i];
        if (k.log) setSpec (k, dragStart * std::pow (k.hi / k.lo, d / 300.0));
        else setSpec (k, dragStart + d / 150.0 * (k.hi - k.lo));
    }
    void pageDoubleClick (Point<float> p)
    {
        auto reset = [this] (const KSpec& k) { if (k.autoV) plugin.resetKey (k.key, "Max Voice"); else plugin.set (k.key, k.def, "Max Voice"); };
        if (selected == tone)
        {
            if (orbR().contains (p)) { plugin.set ("match", -1.0, "Max Voice Match"); return; }   // follows Intensity again
            if (smoothR().expanded (0, 10).contains (p)) { plugin.set ("uSmooth", 100.0, "Max Voice Smooth"); return; }
        }
        const auto big = bigSpecs(); for (size_t i = 0; i < big.size(); ++i) if (bigKnobR ((int) i).contains (p)) { reset (big[i]); return; }
        const auto row = rowSpecs(); for (size_t i = 0; i < row.size(); ++i) if (rowKnob ((int) i).contains (p)) { reset (row[i]); return; }
    }
    void learnSong()
    {
        Component::SafePointer<MaxVoiceEditor> safe (this);
        plugin.learnWholeSong ([safe] (const String& msg)
        {
            if (msg.isNotEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Max Voice", msg);
            if (safe != nullptr) safe->repaint();
        });
        repaint();
    }
    void gearMenu()
    {
        PopupMenu m, tm;
        static const char* names[] { "Static (learnt bands, 0 ms)", "Dynamic (learnt bands while they ring, 0 ms)", "Spectral (every frequency, 21 ms)" };
        for (int i = 0; i < 3; ++i) tm.addItem (names[i], true, plugin.tameMode() == i, [this, i] { plugin.set ("tameMode", i, "Max Voice Tame mode"); repaint(); });
        m.addSubMenu ("Tame mode", tm);
        MaxPresets::addTo (m, plugin, *this);          // (2026-12-26, plugins-40)
        m.addSeparator();
        m.addItem ("Every knob back to automatic", [this]
        {
            MaxUndo::begin (plugin, "Max Voice automatic");
            for (auto* k : { "tSmooth", "tDeess", "tSens", "tRange", "tSpeed", "tHarsh", "tFocus", "tWide", "tDelta", "dStyle", "dAmount", "dMix", "dThr", "dRatio",
                             "dAtk", "dRel", "dMakeup", "uLowCut", "uMud", "uBody", "uPres", "uSmooth", "match", "airDb",
                             "colorDrive", "colorEO", "colorFocus", "colorWarmth", "echoDb", "reverbDb" })       // (2026-12-26, plugins-37)
                plugin.state.removeProperty (k, plugin.getUndoManager());
            plugin.applyStateNow(); repaint();
        });
        m.addSeparator();
        m.addItem ("Latency " + String (roundToInt (plugin.getLatencySeconds() * 1000.0)) + " ms", false, false, [] {});
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (gearR().toNearestInt())));
    }
    // Analysis: what Max Voice heard and learnt (over the page; a click closes it)
    bool showAnalysis = false;
    void analysisOverlay (Graphics& g)
    {
        const auto d = detailR().reduced (60, 40);
        g.setColour (Colour (0xf0061247)); g.fillRoundedRectangle (d, 20); g.setColour (Colours::white.withAlpha (0.15f)); g.drawRoundedRectangle (d, 20, 1);
        auto r = d.reduced (36, 26);
        g.setColour (Colours::white); g.setFont (MaxHW::font (11.0f, true, 0.28f)); g.drawText ("ANALYSIS", r.removeFromTop (22), Justification::centredLeft);
        r.removeFromTop (10);
        StringPairArray rows;
        for (auto k : { "Voice", "Level", "Sibilance", "Mud", "Breaths", "Key" }) if (plugin.heard (k).isNotEmpty()) rows.set (k, plugin.heard (k));
        const auto& l = plugin.learnt(); const auto sh = plugin.shownNow();
        if (l.valid)
        {
            rows.set ("Level set", sgnDb (l.trimDb) + " in, " + sgnDb (l.outGainDb) + " out (to -18 LUFS)");
            rows.set ("Low cut", hzText (sh.lowCut));
            if (l.mudHz > 0) rows.set ("Mud band", hzText (l.mudHz));
            String res; for (int i = 0; i < l.numCuts; ++i) res << (i ? ", " : "") << hzText (l.cuts[(size_t) i].hz) << " " << sgnDb (l.cuts[(size_t) i].db);
            if (res.isNotEmpty()) rows.set ("Resonances", res);
            rows.set ("Peak ceiling", sgnDb (l.peakDb));
        }
        else rows.set ("Not learnt yet", "press Learn whole song (or Listen again)");
        rows.set ("Latency", String (roundToInt (plugin.getLatencySeconds() * 1000.0)) + " ms");
        const float rh = jmin (34.0f, r.getHeight() / (float) jmax (1, rows.size()));
        for (int i = 0; i < rows.size(); ++i)
        {
            auto row = r.removeFromTop (rh);
            g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (row.withHeight (1.0f));
            g.setColour (dimTxt); g.setFont (FontOptions (12.5f)); g.drawText (rows.getAllKeys()[i], row.withWidth (180), Justification::centredLeft);
            g.setColour (lightTxt); g.setFont (FontOptions (13.5f)); g.drawText (rows.getAllValues()[i], row.withTrimmedLeft (190), Justification::centredLeft, true);
        }
    }
    Point<float> dragPos0;
    // ---- TUNE page (design/324_mod_tune.png) ----
    static const char* pcName (int pc) { static const char* n[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return n[(pc % 12 + 12) % 12]; }
    float wheelAngle (int pc) const { return MathConstants<float>::twoPi * (pc / 12.0f); }   // C at the top, clockwise
    int wheelNoteAt (Point<float> p) const
    {
        const auto w = tuneWheelR(); const auto c = w.getCentre().translated (0, -14); const float R = jmin (w.getWidth(), w.getHeight() - 40) * 0.5f - 6;
        const float d = p.getDistanceFrom (c); if (d < R * 0.36f || d > R) return -1;
        float a = std::atan2 (p.x - c.x, c.y - p.y); if (a < 0) a += MathConstants<float>::twoPi;
        return ((int) std::floor (a / MathConstants<float>::twoPi * 12.0f + 0.5f)) % 12;
    }
    void tunePage (Graphics& g)
    {
        const unsigned mask = plugin.tuneMask(); const auto& tn = plugin.tuneNow();
        const float sung = tn.sungNow(), cor = tn.correctedNow();
        int root = 0; bool minor = false, known = false; plugin.tuneKey (root, minor, known);
        const bool custom = ! plugin.tuneAuto() && plugin.state.hasProperty ("tuneMask");
        // chips
        pill (g, tuneChipR (0), plugin.tuneKeyName().toUpperCase() + " " + String::fromUTF8 ("\xe2\x96\xbe"), true);
        pill (g, tuneChipR (1), "AUTO KEY", plugin.tuneAuto());
        pill (g, tuneChipR (2), "VIBRATO", plugin.flag ("tuneVib", true));
        pill (g, tuneChipR (3), "FORMANT", plugin.flag ("tuneForm", true));
        // the wheel: 12 notes, the scale's on (the root brightest), the note sung now marked on the ring
        const auto w = tuneWheelR(); const auto c = w.getCentre().translated (0, -14); const float R = jmin (w.getWidth(), w.getHeight() - 40) * 0.5f - 6, r0 = R * 0.36f;
        for (int pc = 0; pc < 12; ++pc)
        {
            const float a0 = wheelAngle (pc) - MathConstants<float>::pi / 12 + 0.02f, a1 = wheelAngle (pc) + MathConstants<float>::pi / 12 - 0.02f;
            Path seg; seg.addPieSegment (Rectangle<float> (R * 2, R * 2).withCentre (c), a0, a1, r0 / R);
            const bool on = (mask >> pc) & 1u, isRoot = known && ! custom && pc == root;
            if (isRoot) g.setColour (Colours::white);
            else if (on) { ColourGradient sg (Colour (0xff6f8dff), c.x, c.y, Colour (0xff2a5bff), c.x + std::sin (wheelAngle (pc)) * R, c.y - std::cos (wheelAngle (pc)) * R, false); g.setGradientFill (sg); }
            else g.setColour (Colour (0xff12204f));
            g.fillPath (seg);
            const auto lp = c.translated (std::sin (wheelAngle (pc)) * R * 0.72f, -std::cos (wheelAngle (pc)) * R * 0.72f);
            g.setColour (isRoot ? Colour (0xff0b1f7a) : on ? Colours::white : Colour (0xff5d6ea8)); g.setFont (FontOptions (18.0f, Font::bold));
            g.drawText (pcName (pc), Rectangle<float> (40, 26).withCentre (lp), Justification::centred);
        }
        g.setColour (Colours::white.withAlpha (0.5f)); g.drawEllipse (Rectangle<float> (R * 2 + 18, R * 2 + 18).withCentre (c), 1.5f);
        if (sung > 0)
        {
            const float a = MathConstants<float>::twoPi * (std::fmod (sung, 12.0f) / 12.0f);
            g.setColour (pink); g.fillEllipse (Rectangle<float> (14, 14).withCentre (c.translated (std::sin (a) * (R + 9), -std::cos (a) * (R + 9))));
            if (cor > 0) { const float b = MathConstants<float>::twoPi * (std::fmod (cor, 12.0f) / 12.0f);
                           g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (10, 10).withCentre (c.translated (std::sin (b) * (R + 9), -std::cos (b) * (R + 9)))); }
        }
        { ColourGradient cg (Colour (0xff4d78ff), c.x, c.y - r0, Colour (0xff1636c9), c.x, c.y + r0, false); g.setGradientFill (cg); g.fillEllipse (Rectangle<float> (r0 * 2 - 10, r0 * 2 - 10).withCentre (c)); }
        g.setColour (Colours::white); g.setFont (FontOptions (16.0f)); g.drawText (plugin.tuneKeyName(), Rectangle<float> (r0 * 2, 22).withCentre (c.translated (0, -14)), Justification::centred);
        g.setFont (FontOptions (26.0f)); g.drawText (String (roundToInt (plugin.num ("tuneAmt", 100))) + " %", Rectangle<float> (r0 * 2, 32).withCentre (c.translated (0, 14)), Justification::centred);
        g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (9.5f, true, 0.24f));
        g.drawText (plugin.flag ("tuneOn", false) ? "CLICK A NOTE TO TURN IT ON / OFF" : "TUNE IS OFF - TURN IT ON ON ITS CARD", Rectangle<float> (w.getX(), w.getBottom() - 22, w.getWidth(), 18), Justification::centred);
        // the keyboard: two octaves around the voice (C3 - B4 until it sings)
        const auto kr = tuneKeysR();
        g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (kr, 14);
        const int base = sung > 0 ? 12 * ((int) std::floor (sung / 12.0f) - (std::fmod (sung, 12.0f) < 6 ? 1 : 0)) : 48;
        const int corNow = cor > 0 ? (int) std::lround (cor) : -1;
        static const int whites[7] { 0, 2, 4, 5, 7, 9, 11 }, blacks[5] { 1, 3, 6, 8, 10 }; static const float bx[5] { 1, 2, 4, 5, 6 };
        const auto kk = kr.reduced (8); const float ww = kk.getWidth() / 14.0f;
        for (int o = 0; o < 2; ++o) for (int i = 0; i < 7; ++i)
        {
            const int pc = whites[i], note = base + 12 * o + pc; const bool on = (mask >> pc) & 1u;
            const auto kb = Rectangle<float> (kk.getX() + (o * 7 + i) * ww + 1.5f, kk.getY(), ww - 3, kk.getHeight());
            g.setColour (note == corNow ? blueHi : on ? Colours::white : Colour (0xff3a4266)); g.fillRoundedRectangle (kb, 5);
            if (on) { g.setColour (note == corNow ? Colours::white : blue); g.fillEllipse (Rectangle<float> (6, 6).withCentre ({ kb.getCentreX(), kb.getBottom() - 30 })); }
            g.setColour (note == corNow ? Colours::white : on ? Colour (0xff0b1f7a) : Colour (0xff7f8fc4)); g.setFont (FontOptions (12.0f, Font::bold));
            g.drawText (pcName (pc), kb.withTrimmedTop (kb.getHeight() - 22), Justification::centred);
        }
        for (int o = 0; o < 2; ++o) for (int i = 0; i < 5; ++i)
        {
            const int pc = blacks[i], note = base + 12 * o + pc; const bool on = (mask >> pc) & 1u;
            const auto kb = Rectangle<float> (kk.getX() + (o * 7 + bx[i]) * ww - ww * 0.32f, kk.getY(), ww * 0.64f, kk.getHeight() * 0.6f);
            g.setColour (note == corNow ? blueHi : on ? Colour (0xff2a5bff) : Colour (0xff0d1020)); g.fillRoundedRectangle (kb, 4);
            g.setColour (Colours::white.withAlpha (on ? 0.95f : 0.4f)); g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText (pcName (pc), kb.withTrimmedTop (kb.getHeight() - 20), Justification::centred);
        }
        // the trace: what was sung (pink) and what comes out (white), the last ~2 s
        const auto tr = tuneTraceR();
        g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (tr, 14);
        const int hp = tn.histPos(), N = maxdsp::VoiceTune::kHist;
        float lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < N; ++i) { const float v = tn.histSung (hp + i); if (v > 0) { lo = jmin (lo, v); hi = jmax (hi, v); } }
        if (hi < lo) { lo = 55; hi = 67; }
        const float mid = std::round ((lo + hi) / 2), span = jmax (7.0f, (hi - lo) / 2 + 2);
        const auto pr = tr.reduced (14, 20);
        auto yOf = [&] (float m) { return pr.getCentreY() - (m - mid) / span * pr.getHeight() / 2; };
        g.setFont (FontOptions (10.0f));
        for (int k = (int) (mid - span); k <= (int) (mid + span); ++k)
            if ((mask >> ((k % 12 + 12) % 12)) & 1u)
            { const float y = yOf ((float) k); if (y < pr.getY() || y > pr.getBottom()) continue;
              g.setColour (Colours::white.withAlpha (0.07f)); g.fillRect (pr.getX(), y, pr.getWidth() - 30, 1.0f);
              if (pr.getHeight() / (2 * span) >= 13.0f || (k % 12 + 12) % 12 == 0 || (k % 3) == 0)   // names only where they fit
              { g.setColour (Colour (0x99a0b4f0)); g.drawText (String (pcName (k)) + String (k / 12 - 5 + Prefs::middleC()), Rectangle<float> (pr.getRight() - 28, y - 7, 28, 14), Justification::centredRight); } }
        for (int pass = 0; pass < 2; ++pass)
        {
            Path p; bool pen = false;
            for (int i = 0; i < N; ++i)
            {
                const float v = pass == 0 ? tn.histSung (hp + i) : tn.histCorr (hp + i);
                if (v <= 0) { pen = false; continue; }
                const float x = pr.getX() + (pr.getWidth() - 30) * i / (N - 1), y = jlimit (pr.getY(), pr.getBottom(), yOf (v));
                if (! pen) { p.startNewSubPath (x, y); pen = true; } else p.lineTo (x, y);
            }
            g.setColour (pass == 0 ? pink : Colours::white); g.strokePath (p, PathStrokeType (pass == 0 ? 1.4f : 2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setFont (MaxHW::font (9.0f, true, 0.12f)); g.setColour (pink); g.drawText ("SUNG", Rectangle<float> (tr.getX() + 14, tr.getY() + 6, 50, 14), Justification::centredLeft);
        g.setColour (Colours::white); g.drawText ("CORRECTED", Rectangle<float> (tr.getX() + 62, tr.getY() + 6, 90, 14), Justification::centredLeft);
        // the knobs
        const auto row = rowSpecs();
        for (size_t i = 0; i < row.size(); ++i) knobCard (g, (int) i, row[i].label, row[i].text (specValue (row[i])), spec01 (row[i]));
    }
    void tuneMouseDown (Point<float> p)
    {
        if (tuneChipR (0).contains (p)) { tuneKeyMenu(); return; }
        if (tuneChipR (1).contains (p))
        {
            MaxUndo::begin (plugin, "Max Voice Auto key");
            const bool a = ! plugin.tuneAuto();
            if (a) plugin.state.removeProperty ("tuneMask", plugin.getUndoManager());
            plugin.set ("tuneAuto", a, {}); repaint(); return;
        }
        if (tuneChipR (2).contains (p)) { plugin.set ("tuneVib", ! plugin.flag ("tuneVib", true), "Max Voice Vibrato"); repaint(); return; }
        if (tuneChipR (3).contains (p)) { plugin.set ("tuneForm", ! plugin.flag ("tuneForm", true), "Max Voice Formant"); repaint(); return; }
        if (const int pc = wheelNoteAt (p); pc >= 0)
        {
            MaxUndo::begin (plugin, "Max Voice Scale");
            const unsigned m = plugin.tuneMask() ^ (1u << pc);
            plugin.state.setProperty ("tuneAuto", false, plugin.getUndoManager());
            plugin.set ("tuneMask", (int) (m == 0 ? (1u << pc) : m), {}); repaint(); return;
        }
    }
    void tuneKeyMenu()
    {
        static const char* names[] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        PopupMenu m, ma, mi;
        auto pick = [this] (int r, bool minor)
        {
            MaxUndo::begin (plugin, "Max Voice Key");
            plugin.state.removeProperty ("tuneMask", plugin.getUndoManager());
            plugin.state.setProperty ("tuneAuto", false, plugin.getUndoManager());
            plugin.state.setProperty ("tuneMinor", minor, plugin.getUndoManager());
            plugin.set ("tuneKey", r, {}); repaint();
        };
        for (int r = 0; r < 12; ++r) { ma.addItem (String (names[r]) + " Major", [pick, r] { pick (r, false); }); mi.addItem (String (names[r]) + " Minor", [pick, r] { pick (r, true); }); }
        m.addSubMenu ("Major", ma); m.addSubMenu ("Minor", mi);
        m.addItem ("Chromatic (every note)", [this]
        {
            MaxUndo::begin (plugin, "Max Voice Key");
            plugin.state.setProperty ("tuneAuto", false, plugin.getUndoManager());
            plugin.state.removeProperty ("tuneMask", plugin.getUndoManager());
            plugin.state.removeProperty ("tuneKey", plugin.getUndoManager()); plugin.applyStateNow(); repaint();
        });
        m.addItem ("Auto key (from what is sung)", true, plugin.tuneAuto(), [this]
        {
            MaxUndo::begin (plugin, "Max Voice Auto key");        // (2026-12-26, dsp-15: the own scale was not in the undo step)
            plugin.state.removeProperty ("tuneMask", plugin.getUndoManager());
            plugin.state.setProperty ("tuneAuto", true, plugin.getUndoManager()); plugin.applyStateNow(); repaint();
        });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (tuneChipR (0).toNearestInt())));
    }
    void mouseMove (const MouseEvent& e) override { mousePos = e.position; }
    void mouseDown (const MouseEvent& e) override
    {
        const auto p = e.position; dragKind = 0; idleTicks = 0;
        if (showAnalysis) { showAnalysis = false; repaint(); return; }
        for (int m = 0; m < numMods; ++m) if (onKey (m) != nullptr && toggleR (m).expanded (6).contains (p))
        { plugin.set (onKey (m), ! plugin.flag (onKey (m)), "Max Voice on / off"); repaint(); return; }
        for (int m = 0; m < numMods; ++m) if (cardR (m).contains (p)) { selected = m; repaint(); return; }
        if (bypassR().contains (p)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (aR().contains (p)) { plugin.switchAB (0); repaint(); return; }
        if (bR().contains (p)) { plugin.switchAB (1); repaint(); return; }
        if (songR().contains (p))
        {
            Component::SafePointer<MaxVoiceEditor> safe (this);
            plugin.learnWholeSong ([safe] (const String& msg)
            {
                if (msg.isNotEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Max Voice", msg);
                if (safe != nullptr) safe->repaint();
            });
            repaint(); return;
        }
        if (gearR().contains (p)) { gearMenu(); return; }
        if (analysisR().contains (p)) { showAnalysis = true; repaint(); return; }
        // (2026-12-26, plugins-37) Listen again listens to the voice as it plays (press again to take it); it started Learn whole song
        if (againR().contains (p)) { if (plugin.isListening()) plugin.stopListening(); else plugin.startListening(); repaint(); return; }
        if (pressKnob (p))
        {
            if (e.mods.isCommandDown()) { typeKnob (p); dragKind = 0; return; }           // (plugins-41)
            MaxUndo::begin (plugin, knobStep);
            if (dragKind < 24) if (held = plugin.paramFor (dragRule (dragKind).key); held != nullptr) held->parameterChangeGestureBegin();
            return;
        }
        if (selected == color)
        {
            for (int i = 0; i < 3; ++i) if (colorModeR (i).contains (p)) { plugin.set ("colorMode", i, "Max Voice Color mode"); repaint(); return; }
            return;
        }
        if (selected == space)
        {
            for (int i = 0; i < 3; ++i) if (noteR (i).contains (p)) { plugin.set ("echoNote", i, "Max Voice Echo"); repaint(); return; }
            if (syncR().contains (p)) { plugin.set ("echoSync", ! plugin.echoSync(), "Max Voice Echo"); repaint(); return; }
            if (echoFilterR().expanded (6, 8).contains (p))
            {
                dragKind = std::abs (p.x - filterX (plugin.echoLo())) < std::abs (p.x - filterX (plugin.echoHi())) ? 24 : 25;
                MaxUndo::begin (plugin, "Max Voice Echo filter"); return;
            }
            if (filterR (1).expanded (6, 8).contains (p))
            {
                dragKind = std::abs (p.x - filterX (plugin.revLo(), 1)) < std::abs (p.x - filterX (plugin.revHi(), 1)) ? 26 : 27;
                MaxUndo::begin (plugin, "Max Voice Reverb EQ"); return;
            }
            return;
        }
        if (selected == tame) for (int i = 0; i < 3; ++i) if (tameModeR (i).contains (p)) { plugin.set ("tameMode", i, "Max Voice Tame mode"); repaint(); return; }
        if (selected == tune) { tuneMouseDown (p); return; }
        if (selected == tone || selected == dyn || selected == tame) pageMouseDown (p);
    }
    // ---- the knobs, one description for drag, wheel and typed value (2026-12-26, plugins-37 / 41) ----
    struct Rule { const char* key; double lo, hi, step, per; bool log; };      // per: value per unit of drag, or units per octave (log)
    static Rule dragRule (int kind)
    {
        static const Rule r[] { { "", 0, 0, 1, 1, false }, { "intensity", 0, 150, 1, 1, false }, { "match", 0, 100, 1, 1, false }, { "inDb", -24, 24, 0.1, 0.1, false }, { "outDb", -24, 24, 0.1, 0.1, false },
            { "airDb", -6, 12, 0.1, 0.1, false }, { "width", 0, 200, 1, 1, false }, { "doubler", 0, 100, 1, 0.5, false }, { "airHz", 2000, 16000, 100, 100, true }, { "colorDrive", 0, 100, 1, 0.5, false },
            { "colorMix", 0, 100, 1, 0.5, false }, { "colorWarmth", -6, 6, 0.1, 0.05, false }, { "colorEO", -100, 100, 1, 1, false }, { "colorTone", -100, 100, 1, 1, false }, { "colorFocus", 100, 10000, 10, 60, true },
            { "colorOut", -12, 12, 0.1, 0.1, false }, { "echoDb", -40, 0, 0.5, 0.2, false }, { "reverbDb", -40, 0, 0.5, 0.2, false }, { "echoFb", 0, 95, 1, 0.5, false }, { "decay", 0.3, 8, 0.1, 80, true },
            { "preDelay", 0, 200, 1, 1, false }, { "room", 0, 3, 1, 1.0 / 40.0, false }, { "duck", 0, 100, 1, 0.5, false }, { "mix", 0, 100, 1, 0.5, false } };
        return r[jlimit (0, 23, kind)];
    }
    // the knob under p: dragKind, dragStart (its value now) and knobStep (the undo step's name); nothing is changed yet
    String knobStep; te::AutomatableParameter::Ptr held;
    bool pressKnob (Point<float> p)
    {
        auto hit = [this] (int kind, double v, const char* step) { dragKind = kind; dragStart = v; knobStep = step; return true; };
        if (inputR().contains (p))     return hit (3, plugin.inDb(), "Max Voice Input");
        if (outputR().contains (p))    return hit (4, plugin.outDb(), "Max Voice Output");
        if (mixR().contains (p))       return hit (23, plugin.mixPct(), "Max Voice Mix");
        if (intensityR().contains (p)) return hit (1, plugin.intensity(), "Max Voice Intensity");
        if (selected == air) for (int k = 0; k < 4; ++k) if (rowKnob (k).contains (p))
            return hit (5 + k, k == 0 ? plugin.airShownDb() : k == 1 ? plugin.widthPct() : k == 2 ? plugin.doublerPct() : plugin.airHz(), "Max Voice Air");
        if (selected == color)
        {
            for (int i = 0; i < 2; ++i) if (bigKnobR (i).contains (p)) return hit (9 + i, i == 0 ? plugin.colorDriveShown() : plugin.colorMix(), "Max Voice Color");
            for (int k = 0; k < 5; ++k) if (rowKnob (k).contains (p))
                return hit (11 + k, k == 0 ? plugin.colorWarmth() : k == 1 ? plugin.colorEO() : k == 2 ? plugin.colorTone() : k == 3 ? plugin.colorFocus() : plugin.colorOut(), "Max Voice Color");
        }
        if (selected == space && ! echoFilterR().expanded (6, 8).contains (p) && ! filterR (1).expanded (6, 8).contains (p))
        {
            for (int i = 0; i < 2; ++i) if (bigKnobR (i).contains (p)) return hit (16 + i, i == 0 ? plugin.echoShownDb() : plugin.reverbShownDb(), "Max Voice Space");
            for (int k = 0; k < 5; ++k) if (rowKnob (k).contains (p))
                return hit (18 + k, k == 0 ? plugin.echoFb() : k == 1 ? plugin.decaySec() : k == 2 ? plugin.preDelayMs() : k == 3 ? (double) plugin.room() : plugin.duckPct(), "Max Voice Space");
        }
        if (selected == tone && orbR().contains (p)) return hit (2, plugin.matchShown(), "Max Voice Match");
        if (selected == tone || selected == dyn || selected == tame || selected == tune)
        {
            const auto big = bigSpecs(), row = rowSpecs();
            for (size_t i = 0; i < big.size(); ++i) if (bigKnobR ((int) i).contains (p)) { dragSpecs = big; return hit (320 + (int) i, specValue (big[i]), "Max Voice"); }
            for (size_t i = 0; i < row.size(); ++i) if (rowKnob ((int) i).contains (p)) { dragSpecs = row; return hit (300 + (int) i, specValue (row[i]), selected == tune ? "Max Voice Tune" : "Max Voice"); }
        }
        return false;
    }
    void setKnobTo (int kind, double v)
    {
        if (kind >= 300) { const size_t i = (size_t) (kind >= 320 ? kind - 320 : kind - 300); if (i < dragSpecs.size()) setSpec (dragSpecs[i], v); return; }
        const auto r = dragRule (kind); v = jlimit (r.lo, r.hi, std::round (v / r.step) * r.step);
        if (kind == 21) plugin.set (r.key, (int) v, {}); else plugin.set (r.key, v, {});
    }
    double movedBy (int kind, double d) const
    {
        if (kind >= 300) { const size_t i = (size_t) (kind >= 320 ? kind - 320 : kind - 300); if (i >= dragSpecs.size()) return dragStart; const auto& k = dragSpecs[i];
                           return k.log ? dragStart * std::pow (k.hi / k.lo, d / 300.0) : dragStart + d / 150.0 * (k.hi - k.lo); }
        const auto r = dragRule (kind); return r.log ? dragStart * std::pow (2.0, d / r.per) : dragStart + d * r.per;
    }
    void typeKnob (Point<float> p)
    {
        const int kind = dragKind; const bool words = kind == 21 || (kind >= 300 && dragSpecs[(size_t) (kind >= 320 ? kind - 320 : kind - 300)].key == std::string_view ("tSpeed"));
        if (words) return;
        const String key = kind >= 300 ? String (dragSpecs[(size_t) (kind >= 320 ? kind - 320 : kind - 300)].key) : String (dragRule (kind).key);
        const bool hz = key == "airHz" || key == "colorFocus" || key == "uLowCut" || key == "tFocus", down = key == "tRange" || key == "tHarsh";
        MaxType::open (*this, p, hz ? hzText (dragStart) : String (dragStart, std::abs (dragStart - std::round (dragStart)) < 1.0e-6 ? 0 : 1), [this, kind, hz, down, specs = dragSpecs, step = knobStep] (const String& t)
        {
            dragSpecs = specs; MaxUndo::begin (plugin, step);
            const double v = hz ? MaxType::hertz (t) : MaxType::number (t); setKnobTo (kind, down ? std::abs (v) : v); repaint();
        });
    }
    double wheelLeft = 0; int wheelKind = 0;
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const double dy = Wheel::turn (w);
        if (dy == 0 || w.isInertial || dragKind != 0 || showAnalysis || ! pressKnob (e.position)) return;
        const int kind = std::exchange (dragKind, 0);
        if (kind != wheelKind) { wheelKind = kind; wheelLeft = 0; }
        wheelLeft += dy * (e.mods.isShiftDown() ? 12.0 : 60.0);         // (what is less than a step waits for the next turn)
        const double v = movedBy (kind, wheelLeft), step = kind >= 300 ? dragSpecs[(size_t) (kind >= 320 ? kind - 320 : kind - 300)].step : dragRule (kind).step;
        if (std::abs (v - dragStart) < step * 0.5) return;
        MaxWheel::step (plugin, (const void*) (pointer_sized_int) (kind + 1), knobStep); wheelLeft = 0; setKnobTo (kind, v); repaint();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragKind == 0) return;
        idleTicks = 0;                                          // (c7-2: the window moves with the hand)
        const bool knob = dragKind < 24 || (dragKind >= 300 && dragKind < 330);
        const double d = FineDrag::up (e) * 0.5;                // (2026-12-26, control-15: Shift = a fifth of the way, no jump when it changes)
        if (knob) { setKnobTo (dragKind, movedBy (dragKind, d)); return; }
        if (dragKind == 24) plugin.set ("echoLo", jlimit (20.0, plugin.echoHi() / 1.5, std::round (filterHz (e.position.x))), {});
        if (dragKind == 25) plugin.set ("echoHi", jlimit (jmax (1000.0, plugin.echoLo() * 1.5), 20000.0, std::round (filterHz (e.position.x) / 10.0) * 10.0), {});
        if (dragKind == 26) plugin.set ("revLo", jlimit (20.0, plugin.revHi() / 1.5, std::round (filterHz (e.position.x, 1))), {});
        if (dragKind == 27) plugin.set ("revHi", jlimit (jmax (1000.0, plugin.revLo() * 1.5), 20000.0, std::round (filterHz (e.position.x, 1) / 10.0) * 10.0), {});
        if (dragKind >= 300) pageDrag (e, d);
    }
    void mouseUp (const MouseEvent&) override { dragKind = 0; if (held != nullptr) { held->parameterChangeGestureEnd(); held = nullptr; } }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const auto p = e.position;
        if (intensityR().contains (p)) plugin.set ("intensity", 50.0, "Max Voice Intensity");
        if (inputR().contains (p))  { plugin.set ("inDb", 0.0, "Max Voice Input"); return; }
        if (outputR().contains (p)) { plugin.set ("outDb", 0.0, "Max Voice Output"); return; }
        if (mixR().contains (p))    { plugin.set ("mix", 100.0, "Max Voice Mix"); return; }
        if (selected == tone || selected == dyn || selected == tame || selected == tune) { pageDoubleClick (p); return; }
        if (selected == space)
        {
            if (echoFilterR().expanded (6, 8).contains (p)) { plugin.resetKeys ("echoLo", "echoHi", "Max Voice Echo filter"); return; }
            if (filterR (1).expanded (6, 8).contains (p)) { plugin.resetKeys ("revLo", "revHi", "Max Voice Reverb EQ"); return; }
            if (bigKnobR (0).contains (p)) plugin.resetKey ("echoDb", "Max Voice Space");      // follows Intensity again
            if (bigKnobR (1).contains (p)) plugin.resetKey ("reverbDb", "Max Voice Space");
            if (rowKnob (0).contains (p)) plugin.set ("echoFb", 28.0, "Max Voice Space");
            if (rowKnob (1).contains (p)) plugin.set ("decay", 1.8, "Max Voice Space");
            if (rowKnob (2).contains (p)) plugin.set ("preDelay", 24.0, "Max Voice Space");
            if (rowKnob (3).contains (p)) plugin.set ("room", 2, "Max Voice Space");
            if (rowKnob (4).contains (p)) plugin.set ("duck", 80.0, "Max Voice Space");
            return;
        }
        if (selected == color)
        {
            if (bigKnobR (0).contains (p)) plugin.resetColor ("colorDrive");        // follows Intensity again
            if (bigKnobR (1).contains (p)) plugin.set ("colorMix", 100.0, "Max Voice Color");
            static const char* keys[] { "colorWarmth", "colorEO", "colorTone", "colorFocus", "colorOut" };
            for (int k = 0; k < 5; ++k) if (rowKnob (k).contains (p)) plugin.resetColor (keys[k]);   // back to the mode's own
            return;
        }
        if (selected == air)
        {
            if (rowKnob (0).contains (p)) plugin.setAirAuto();                     // follows Intensity again
            if (rowKnob (1).contains (p)) plugin.set ("width", 100.0, "Max Voice Width");
            if (rowKnob (2).contains (p)) plugin.set ("doubler", 20.0, "Max Voice Doubler");
            if (rowKnob (3).contains (p)) plugin.set ("airHz", 5000.0, "Max Voice Air");
            return;
        }
    }

private:
    MaxVoicePlugin& plugin;
    int selected = tone, dragKind = 0; double dragStart = 0; Point<float> mousePos;
    // eased readings
    float inShow = 0, outShow = 0, grShow = 0, matchEase = 0, intensityEase = 50; double phase = 0;
    // analyser
    static constexpr int fftOrder = 12, fftN = 1 << fftOrder, bins = 160;
    dsp::FFT fft { fftOrder }; std::vector<float> fftIn, spec, peak; int fftFill = 0;
    std::vector<float> fftWork = std::vector<float> ((size_t) fftN * 2);
    float grHist[240]; int grPos = 0;
    float inHist[240] {}, outHist[240] {};   // the levels (0..1 of -60..0 dBFS), for the dynamics waveform
    std::unique_ptr<FileChooser> chooser;

    static float binHz (int i) { return 30.0f * std::pow (20000.0f / 30.0f, (float) i / (bins - 1)); }
    float fx (float hz, Rectangle<float> r) const { return r.getX() + r.getWidth() * std::log (hz / 30.0f) / std::log (20000.0f / 30.0f); }

    void timerCallback() override
    {
        const float dt = 1.0f / 60.0f; phase += dt;
        auto ease = [dt] (float& v, float target, float rate) { v += (target - v) * (1.0f - std::exp (-rate * dt)); };
        float in = plugin.inPeak.exchange (0.0f), out = plugin.outPeak.exchange (0.0f), g = plugin.gr.exchange (0.0f);
        if (demo)   // screenshot hook (mvdemo): a sung phrase's levels and spectrum, nothing played
        {
            demoT += dt;
            const float env = 0.55f + 0.35f * std::sin (demoT * 2.3f) * std::sin (demoT * 0.7f + 1.0f) + 0.1f * std::sin (demoT * 11.0f);
            in = Decibels::decibelsToGain (-36.0f + 30.0f * jlimit (0.0f, 1.0f, env)); g = jmax (0.0f, (env - 0.45f) * 9.0f);
            out = in * Decibels::decibelsToGain (6.0f - g);
            for (int i = 0; i < bins; ++i)
            {
                const float f = binHz (i), lf = std::log2 (f / 1000.0f);
                float db = -38.0f - 6.0f * lf * lf * (f < 1000 ? 0.6f : 1.0f) - (f < 120 ? 30.0f * (1.0f - f / 120.0f) : 0.0f);
                for (float h : { 220.0f, 440.0f, 660.0f, 880.0f, 1320.0f, 2900.0f }) db += 9.0f * std::exp (-std::pow (std::log2 (f / h) * 9.0f, 2.0f));
                db += 3.0f * std::sin (demoT * 3.0f + lf * 5.0f);
                auto& v = spec[(size_t) i]; v += (db - v) * 0.3f;
            }
        }
        auto toLevel = [] (float pk) { return jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (pk, -60.0f) + 60.0f) / 60.0f); };
        ease (inShow, toLevel (in), toLevel (in) > inShow ? 30.0f : 6.0f);
        ease (outShow, toLevel (out), toLevel (out) > outShow ? 30.0f : 6.0f);
        ease (grShow, g, g > grShow ? 25.0f : 5.0f);
        inHist[grPos] = toLevel (in); outHist[grPos] = toLevel (in * Decibels::decibelsToGain (-g));   // white = what is left after the reduction (without the makeup)
        grHist[grPos] = grShow; grPos = (grPos + 1) % 240;
        ease (matchEase, (float) plugin.matchShown(), 10.0f); ease (intensityEase, (float) plugin.intensity(), 10.0f);
        readDots();
        if (demo) for (int k = 0; k < 6; ++k) { auto& d = dots[(size_t) dotPos]; dotPos = (dotPos + 1) % kDots; demoRng = demoRng * 1664525u + 1013904223u; const float r1 = (demoRng >> 8) / 16777216.0f - 0.5f; demoRng = demoRng * 1664525u + 1013904223u; const float r2 = (demoRng >> 8) / 16777216.0f; d.x = 0.35f * r1 * r2; d.y = 0.25f + 0.6f * r2; d.a = 0.9f; }
        // analyser frames from the plug-in's output
        float tmp[4096]; int got; bool scope = false;
        while ((got = plugin.readScope (tmp, 4096)) > 0)
        {
            scope = true;
            for (int i = 0; i < got; ++i)
            {
                fftIn[(size_t) fftFill++] = tmp[i];
                if (fftFill == fftN) { analyse(); std::copy (fftIn.begin() + fftN / 2, fftIn.end(), fftIn.begin()); fftFill = fftN / 2; }
            }
        }
        for (int i = 0; i < bins; ++i) peak[(size_t) i] = jmax (spec[(size_t) i], peak[(size_t) i] - 9.0f * dt);
        // (2026-11-14, review DS4) at rest (no signal for 3 s, the meters down, the knobs' easing done) nothing is drawn
        // again: the editor was repainted 60 times a second while idle
        const bool moving = scope || plugin.analysing.load() || in > 0.0f || out > 0.0f || g > 0.0f || inShow > 0.002f || outShow > 0.002f || grShow > 0.002f
                            || std::abs (matchEase - (float) plugin.matchShown()) > 0.001f || std::abs (intensityEase - (float) plugin.intensity()) > 0.001f;
        if (wasAnalysing && ! plugin.analysing.load()) idleTicks = 0;
        wasAnalysing = plugin.analysing.load();
        idleTicks = moving ? 0 : idleTicks + 1;
        // (2026-12-26, c7-2) at rest too a knob, Undo, automation or a preset is seen (10 times a second)
        if (++hashTick % 6 == 0)
            if (const auto h = (int64) ((uint64) UI::treeHash (plugin.state) * 2) + (plugin.isEnabled() ? 1 : 0); h != seenHash) { seenHash = h; idleTicks = 0; }
        if (idleTicks < 180) repaint();
    }
    int64 seenHash = 0; int hashTick = 0;
    int idleTicks = 0; bool wasAnalysing = false; bool demo = false; float demoT = 0; uint32 demoRng = 1;
    void analyse()
    {
        std::fill (fftWork.begin(), fftWork.end(), 0.0f);
        for (int i = 0; i < fftN; ++i) fftWork[(size_t) i] = fftIn[(size_t) i] * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / fftN));
        fft.performFrequencyOnlyForwardTransform (fftWork.data());
        const float binW = (float) plugin.sampleRate() / fftN;
        for (int i = 0; i < bins; ++i)
        {
            const float f = binHz (i); const int a = jlimit (1, fftN / 2 - 1, (int) (f * 0.94f / binW)), b = jlimit (a, fftN / 2 - 1, (int) (f * 1.06f / binW));
            float s = 0; for (int k = a; k <= b; ++k) s += fftWork[(size_t) k] * fftWork[(size_t) k];
            const float db = Decibels::gainToDecibels (std::sqrt (s / (b - a + 1)) * 4.0f / fftN, -100.0f) + 4.5f * std::log2 (f / 1000.0f);   // a gentle +4.5 dB/oct tilt (voice reads flatter)
            auto& v = spec[(size_t) i]; v += (db - v) * (db > v ? 0.6f : 0.15f);
        }
    }

    // ---- painting pieces ----
    void pill (Graphics& g, Rectangle<float> r, const String& t, bool on)
    {
        g.setColour (on ? blue : Colour (0xff12141b)); g.fillRoundedRectangle (r, r.getHeight() / 2);
        g.setColour (on ? blue : Colour (0xff1f2230)); g.drawRoundedRectangle (r, r.getHeight() / 2, 1.0f);
        g.setColour (on ? Colours::white : Colour (0xff9aa3bd)); g.setFont (MaxHW::font (10.0f, true, 0.14f)); g.drawText (t, r, Justification::centred);
    }
    void meter (Graphics& g, Rectangle<float> r, const String& label, float v)
    {
        g.setColour (Colour (0xff0d0f15)); g.fillRoundedRectangle (r, 10); g.setColour (edge); g.drawRoundedRectangle (r, 10, 1);
        g.setColour (Colour (0xff5b6584)); g.setFont (MaxHW::font (8.0f, true, 0.16f)); g.drawText (label, r.withHeight (20), Justification::centred);
        const int segs = 22; const float top = r.getY() + 22, h = r.getHeight() - 30, sh = h / segs;
        for (int s = 0; s < segs; ++s)
        {
            const bool lit = (float) s / segs < v;
            g.setColour (! lit ? Colour (0xff1a1d28) : s > 19 ? pink : s > 15 ? Colours::white : blue);
            g.fillRect (Rectangle<float> (r.getX() + 9, top + h - (s + 1) * sh + 1, r.getWidth() - 18, sh - 1.6f));
        }
    }
    void wire (Graphics& g, float x0, float x1, float y, int k)
    {
        g.setColour (Colour (0xff232738)); g.fillRect (Rectangle<float> (x0, y - 1, x1 - x0, 2));
        for (int j = 0; j < 2; ++j)
        {
            const float t = (float) std::fmod (phase * 1.2 + j * 0.5 + k * 0.13, 1.0);
            g.setColour (Colour (0xff7896ff).withAlpha (0.3f + 0.7f * outShow)); g.fillEllipse (x0 + t * (x1 - x0) - 2.2f, y - 2.2f, 4.4f, 4.4f);
        }
    }
    void card (Graphics& g, int m)
    {
        const auto r = cardR (m); const bool on = m == selected, live = built (m);
        if (on)
        {
            { Path sh; sh.addRoundedRectangle (r, 16); DropShadow (Colour (0x801636c9), 26, { 0, 10 }).drawForPath (g, sh); }
            ColourGradient cg (Colour (0xff1c42e0), r.getX(), r.getY(), Colour (0xff0a1a6e), r.getRight(), r.getBottom(), false); cg.addColour (0.6, Colour (0xff0f2596));
            g.setGradientFill (cg); g.fillRoundedRectangle (r, 16); g.setColour (blueHi); g.drawRoundedRectangle (r, 16, 1.0f);
        }
        else { ColourGradient cg (card0, 0, r.getY(), card1, 0, r.getBottom(), false); g.setGradientFill (cg); g.fillRoundedRectangle (r, 16); g.setColour (edge); g.drawRoundedRectangle (r, 16, 1.0f); }
        g.setColour (on ? Colour (0xffb9c8ff) : Colour (0xff5b6584)); g.setFont (MaxHW::font (9.0f, false, 0.18f));
        g.drawText (String::formatted ("%02d", m + 1), r.reduced (12, 10).withHeight (14), Justification::centredLeft);
        g.setColour (live ? (on ? Colours::white : lightTxt) : Colour (0xff59607a)); g.setFont (MaxHW::font (10.5f, true, 0.1f));
        g.drawText (modName (m), r.reduced (12, 10).withHeight (14).withTrimmedLeft (22), Justification::centredLeft);
        if (onKey (m) != nullptr)   // the on / off switch
        {
            const auto t = toggleR (m); const bool o = plugin.flag (onKey (m));
            g.setColour (o ? (on ? Colours::white : blue) : Colour (0xff24305e)); g.fillRoundedRectangle (t, t.getHeight() / 2);
            g.setColour (o ? (on ? blue : Colours::white) : Colour (0xff7f8fc4));
            g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ o ? t.getRight() - 6.0f : t.getX() + 6.0f, t.getCentreY() }));
        }
        auto viz = Rectangle<float> (r.getX() + 10, r.getY() + 32, r.getWidth() - 20, 50);
        if (! live)
        {
            g.setColour (Colour (0xff59607a)); g.setFont (MaxHW::font (8.5f, true, 0.16f)); g.drawText ("NEXT", viz, Justification::centred);
            return;
        }
        const Colour a = on ? Colours::white : blueHi;
        if (m == tone)
        {
            Path p; bool first = true;
            for (int i = 0; i < bins; i += 3)
            {
                const float x = viz.getX() + viz.getWidth() * i / (bins - 1), y = jlimit (viz.getY(), viz.getBottom(), viz.getBottom() - (spec[(size_t) i] + 80.0f) / 70.0f * viz.getHeight());
                if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y);
            }
            g.setColour (a.withAlpha (0.25f)); g.strokePath (p, PathStrokeType (1.0f));
            Path c; for (int i = 0; i <= 40; ++i) { const float hz = 30.0f * std::pow (20000.0f / 30.0f, i / 40.0f); const float x = fx (hz, viz), y = jlimit (viz.getY(), viz.getBottom(), viz.getCentreY() - (float) plugin.toneCurveDb (hz) * 2.5f); if (i == 0) c.startNewSubPath (x, y); else c.lineTo (x, y); }
            g.setColour (a); g.strokePath (c, PathStrokeType (1.8f));
            footer (g, r, String (roundToInt (matchEase)) + " %", "MATCH", on);
        }
        if (m == dyn)
        {
            Path p; for (int i = 0; i < 120; ++i) { const float v = grHist[(grPos + 120 + i * 1) % 240]; const float x = viz.getX() + viz.getWidth() * i / 119.0f, y = viz.getY() + 4 + v * 5.0f; if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
            g.setColour (a); g.strokePath (p, PathStrokeType (1.6f));
            g.setColour (Colours::white.withAlpha (0.25f)); for (float x = viz.getX(); x < viz.getRight(); x += 6) g.fillRect (x, viz.getY() + 20, 3.0f, 1.0f);
            footer (g, r, (grShow > 0.05f ? String::fromUTF8 ("\xe2\x88\x92") + String (grShow, 1) : String ("0.0")) + " dB", "GR", on);
        }
        if (m == air)
        {
            const auto c = viz.getCentre(); const float R = jmin (viz.getWidth(), viz.getHeight()) * 0.5f;
            g.setColour (a.withAlpha (0.2f)); g.fillRect (c.x, viz.getY(), 1.0f, viz.getHeight());
            for (int i = 0; i < kDots; i += 3)
            {
                const auto& d = dots[(size_t) i]; if (d.a <= 0.02f) continue;
                g.setColour (a.withAlpha (d.a)); g.fillEllipse (c.x + d.x * R - 1.2f, c.y - d.y * R - 1.2f, 2.4f, 2.4f);
            }
            footer (g, r, String (roundToInt (plugin.widthPct())) + " %", "WIDTH", on);
        }
        if (m == color)
        {
            // the harmonics as small bars (H1 .. H8), heights from -80 dB
            const auto& h = plugin.colorHarmonics(); const float bw = viz.getWidth() / 8.0f;
            for (int k = 0; k < 8; ++k)
            {
                const float v01 = jlimit (0.0f, 1.0f, ((float) h[(size_t) k] + 80.0f) / 80.0f), hh = jmax (2.0f, v01 * viz.getHeight());
                g.setColour (a.withAlpha (k == 0 ? 0.9f : 0.75f)); g.fillRoundedRectangle (Rectangle<float> (viz.getX() + k * bw + bw * 0.22f, viz.getBottom() - hh, bw * 0.5f, hh), 2.0f);
            }
            static const char* mn[] { "TUBE", "TAPE", "CONSOLE" };
            footer (g, r, String (roundToInt (plugin.colorDriveShown())) + " %", mn[plugin.colorMode()], on);
        }
        if (m == tune)
        {
            // one octave; the scale's notes light, the note sung now in the accent
            const unsigned mask = plugin.tuneMask(); const float sung = plugin.tuneNow().sungNow();
            const int now = sung > 0 ? ((int) std::lround (sung) % 12 + 12) % 12 : -1;
            static const int whites[7] { 0, 2, 4, 5, 7, 9, 11 }, blacks[5] { 1, 3, 6, 8, 10 }; static const float bx[5] { 1, 2, 4, 5, 6 };
            const float ww = viz.getWidth() / 7.0f;
            for (int i = 0; i < 7; ++i)
            {
                const int pc = whites[i]; const bool in = (mask >> pc) & 1u;
                g.setColour (pc == now ? blueHi : in ? a.withAlpha (0.9f) : a.withAlpha (0.25f));
                g.fillRoundedRectangle (Rectangle<float> (viz.getX() + i * ww + 1, viz.getY(), ww - 2, viz.getHeight()), 3);
            }
            for (int i = 0; i < 5; ++i)
            {
                const int pc = blacks[i]; const bool in = (mask >> pc) & 1u;
                g.setColour (pc == now ? blueHi : in ? Colour (0xff3a4fae) : Colour (0xff10131c));
                g.fillRoundedRectangle (Rectangle<float> (viz.getX() + bx[i] * ww - ww * 0.32f, viz.getY(), ww * 0.64f, viz.getHeight() * 0.6f), 2);
            }
            String v = "-";
            if (sung > 0)
            {
                static const char* nn[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                const int k = (int) std::lround (sung); const int c = (int) std::lround ((sung - k) * 100);
                v = String (nn[(k % 12 + 12) % 12]) + String (k / 12 - 5 + Prefs::middleC()) + " " + (c >= 0 ? "+" : String::fromUTF8 ("\xe2\x88\x92")) + String (std::abs (c)) + String::fromUTF8 ("\xc2\xa2");
            }
            footer (g, r, v, plugin.tuneKeyName().toUpperCase(), on);
        }
        if (m == space)
        {
            // an impulse response sketch: the echo taps and the reverb's decay, to the decay set
            const float dec = (float) plugin.decaySec(), T = (float) plugin.echoMs() / 1000.0f, fbk = (float) plugin.echoFb() / 100.0f;
            const int nb = 48; const float span = 2.0f;
            for (int k = 0; k < nb; ++k)
            {
                const float t = span * (k + 0.5f) / nb;
                float v = std::pow (10.0f, -3.0f * t / dec) * (0.55f + 0.45f * std::abs (std::sin (k * 2.9f)));
                for (int e = 1; e < 6; ++e) if (std::abs (t - e * T) < span / nb * 0.6f) v = jmax (v, std::pow (fbk, (float) (e - 1)));
                const float hh = jmax (1.5f, v * viz.getHeight());
                g.setColour (a.withAlpha (0.8f)); g.fillRect (viz.getX() + viz.getWidth() * k / nb, viz.getBottom() - hh, jmax (1.5f, viz.getWidth() / nb - 1.5f), hh);
            }
            footer (g, r, String (plugin.decaySec(), 1) + " s", String (maxdsp::VoiceSpace::roomName ((maxdsp::VoiceSpace::Room) plugin.room())).toUpperCase(), on);
        }
        if (m == tame)
        {
            // the learnt resonance cuts as dips on a log axis, depth to scale
            const auto& l = plugin.learnt();
            g.setColour (a.withAlpha (0.25f)); g.drawHorizontalLine ((int) viz.getCentreY(), viz.getX(), viz.getRight());
            Path p; bool first = true;
            for (int i = 0; i <= 60; ++i)
            {
                const float hz = 30.0f * std::pow (20000.0f / 30.0f, i / 60.0f); double d = 0;
                for (int k = 0; l.valid && k < l.numCuts; ++k) { const double o = std::log2 (hz / l.cuts[(size_t) k].hz) * l.cuts[(size_t) k].q; d += l.cuts[(size_t) k].db / (1.0 + o * o); }
                const float x = fx (hz, viz), y = viz.getCentreY() - (float) d * 2.5f;
                if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y);
            }
            g.setColour (a); g.strokePath (p, PathStrokeType (1.6f));
            footer (g, r, l.valid ? String (l.numCuts) + (l.numCuts == 1 ? " cut" : " cuts") : String ("learn"), "RESONANCES", on);
        }
    }
    // AIR (design/324_mod_air.png): the stereo field (the output's L / R as points, mid up, side across) and the shine
    // curve over the live spectrum
    static constexpr int kDots = 600;
    struct Dot { float x = 0, y = 0, a = 0; };
    std::array<Dot, kDots> dots {}; int dotPos = 0;
    void readDots()
    {
        float lr[2 * 1024]; const int got = plugin.readLR (lr, 1024);
        for (auto& d : dots) d.a *= 0.94f;
        for (int i = 0; i < got; i += 2)
        {
            const float l = lr[i * 2], r = lr[i * 2 + 1], m = 0.5f * (l + r), s = 0.5f * (l - r);
            const float mag = std::sqrt (m * m + s * s); if (mag < 1e-4f) continue;
            const float k = jmin (1.0f, (Decibels::gainToDecibels (mag, -60.0f) + 60.0f) / 60.0f) / mag;
            auto& d = dots[(size_t) dotPos]; dotPos = (dotPos + 1) % kDots;
            d.x = s * k; d.y = std::abs (m) * k * (m < 0 ? -1.0f : 1.0f); d.a = 0.9f;
        }
    }
    // COLOR (design/324_mod_color.png): the harmonics the stage adds, measured on a 100 Hz sine at -12 dBFS through a copy
    // of it (F, H2 .. H10, dB under the fundamental), and its transfer curve (input -1 .. 1 = 0 dBFS, the straight line dotted)
    void colorDetail (Graphics& g, Rectangle<float> v)
    {
        const auto left = v.withWidth (v.getWidth() * 0.64f), right = v.withTrimmedLeft (v.getWidth() * 0.64f);
        g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText (String ("HARMONICS ") + String::fromUTF8 ("\xc2\xb7") + " measured on a 100 Hz sine", left.reduced (20, 12).removeFromTop (16), Justification::centredLeft);
        g.drawText ("TRANSFER", right.reduced (6, 12).removeFromTop (16), Justification::centredLeft);
        const auto& h = plugin.colorHarmonics();
        const auto bars = left.reduced (20, 0).withTrimmedTop (56).withTrimmedBottom (30);
        const float bw = bars.getWidth() / 10.0f;
        for (int k = 0; k < 10; ++k)
        {
            const float db = (float) h[(size_t) k], v01 = jlimit (0.0f, 1.0f, (db + 100.0f) / 100.0f), hh = jmax (6.0f, v01 * bars.getHeight());
            const auto br = Rectangle<float> (bars.getX() + k * bw + bw * 0.14f, bars.getBottom() - hh, bw * 0.72f, hh);
            if (k == 0) { ColourGradient fg (Colours::white, 0, br.getY(), Colour (0xff6f7fb8), 0, br.getBottom(), false); g.setGradientFill (fg); }
            else { ColourGradient hg (Colour (0xff8fa6ff), 0, br.getY(), Colour (0xff2d4fe0), 0, br.getBottom(), false); g.setGradientFill (hg); }
            g.fillRoundedRectangle (br, 6.0f);
            g.setColour (Colour (0xffc9d5ff)); g.setFont (FontOptions (11.0f));
            if (k > 0) g.drawText (db < -99.0f ? String ("-") : String (roundToInt (db)), Rectangle<float> (br.getX() - 6, br.getY() - 18, br.getWidth() + 12, 14), Justification::centred);
            g.drawText (k == 0 ? String ("F") : "H" + String (k + 1), Rectangle<float> (br.getX() - 6, bars.getBottom() + 8, br.getWidth() + 12, 14), Justification::centred);
        }
        // the transfer curve
        const float side = jmin (right.getWidth() - 30, right.getHeight() - 70);
        const auto sq = Rectangle<float> (side, side).withCentre (right.getCentre().translated (-6, 10));
        g.setColour (Colours::white.withAlpha (0.14f)); g.drawRect (sq, 1.0f); g.fillRect (sq.getCentreX(), sq.getY(), 1.0f, sq.getHeight()); g.fillRect (sq.getX(), sq.getCentreY(), sq.getWidth(), 1.0f);
        { Path id; id.startNewSubPath (sq.getX(), sq.getBottom()); id.lineTo (sq.getRight(), sq.getY()); Path dd; const float dl[] { 2.0f, 4.0f };
          PathStrokeType (1.2f).createDashedStroke (dd, id, dl, 2); g.setColour (Colours::white.withAlpha (0.4f)); g.fillPath (dd); }
        Path cv; Point<float> end;
        for (int i = 0; i <= 100; ++i)
        {
            const double x = -1.0 + 2.0 * i / 100.0; const double y = jlimit (-1.0, 1.0, plugin.colorTransfer (x));
            end = { sq.getX() + (float) (x + 1) * 0.5f * sq.getWidth(), sq.getBottom() - (float) (y + 1) * 0.5f * sq.getHeight() };
            if (i == 0) cv.startNewSubPath (end); else cv.lineTo (end);
        }
        g.setColour (Colours::white); g.strokePath (cv, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (blue); g.fillEllipse (Rectangle<float> (14, 14).withCentre (end)); g.setColour (Colours::white); g.drawEllipse (Rectangle<float> (14, 14).withCentre (end), 2.0f);
    }
    // SPACE (design/324_mod_space.png): the voice with its echoes (the level history, each echo a later, quieter copy)
    // and the reverb as rings that swell with its level now
    void spaceDetail (Graphics& g, Rectangle<float> v)
    {
        static const char* nn[] { "1/4", "1/8 D", "1/8" };
        const auto left = v.withWidth (v.getWidth() * 0.62f), right = v.withTrimmedLeft (v.getWidth() * 0.62f);
        g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText (String ("ECHO ") + String::fromUTF8 ("\xc2\xb7 ") + nn[plugin.echoNote()] + (plugin.echoSync() ? "" : " (120 BPM)") + "  " + String (roundToInt (plugin.echoMs())) + " ms",
                    left.reduced (20, 12).removeFromTop (16), Justification::centredLeft);
        g.drawText (String ("REVERB ") + String::fromUTF8 ("\xc2\xb7 ") + String (maxdsp::VoiceSpace::roomName ((maxdsp::VoiceSpace::Room) plugin.room())).toUpperCase()
                    + " " + String (plugin.decaySec(), 1) + " s", right.reduced (14, 12).removeFromTop (16), Justification::centredLeft);
        g.setColour (Colours::white.withAlpha (0.35f)); g.fillRect (right.getX(), v.getY() + 14, 1.5f, v.getHeight() - 28);
        // the waveform: the voice (white) and its echoes behind it (blue, later and quieter), 4 s across
        const auto w = left.reduced (16, 0).withTrimmedTop (40).withTrimmedBottom (58);
        const float mid = w.getCentreY(), half = w.getHeight() * 0.48f;
        const float perPt = 4.0f / 240.0f, T = (float) plugin.echoMs() / 1000.0f, fbk = (float) plugin.echoFb() / 100.0f * 0.95f;
        const float eg = Decibels::decibelsToGain ((float) plugin.echoShownDb());
        auto lvl = [&] (int back) { return back < 0 || back >= 240 ? 0.0f : inHist[(grPos + 239 - back) % 240]; };
        // thin mirrored bars, the level on a steeper scale so the phrases show; the echoes first (behind), offset in time
        const float bw = w.getWidth() / 240.0f;
        for (int e = 4; e >= 0; --e)
        {
            const int shift = e == 0 ? 0 : (int) std::round (e * T / perPt);
            const float gain = e == 0 ? 1.0f : jlimit (0.0f, 1.0f, std::pow (eg * std::pow (fbk, (float) (e - 1)), 0.25f));   // shown on a compressed scale
            g.setColour (e == 0 ? Colours::white : Colour (0xff8fa6ff).withAlpha (0.75f - 0.12f * e));
            for (int i = 0; i < 240; ++i)
            {
                const float l = lvl (239 - i + shift); if (l <= 0.01f) continue;
                const float h = std::pow (l, 2.4f) * half * gain;
                g.fillRect (w.getX() + i * bw, mid - h, jmax (1.0f, bw * 0.6f), 2 * h);
            }
        }
        // the echo's filter and the reverb's EQ: the band each lets through (drag either end)
        for (int k = 0; k < 2; ++k)
        {
            const double lo = k == 0 ? plugin.echoLo() : plugin.revLo(), hi = k == 0 ? plugin.echoHi() : plugin.revHi();
            const auto fr = filterR (k); const float x0 = filterX (lo, k), x1 = filterX (hi, k);
            g.setColour (Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (fr.withHeight (6).withY (fr.getCentreY() - 3), 3);
            ColourGradient bg2 (Colour (0xff3df5ff), x0, 0, Colour (0xff9a6bff), x1, 0, false); g.setGradientFill (bg2);
            g.fillRoundedRectangle (Rectangle<float> (x0, fr.getCentreY() - 3, jmax (2.0f, x1 - x0), 6), 3);
            for (float x : { x0, x1 }) { g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (16, 16).withCentre ({ x, fr.getCentreY() })); }
            g.setColour (Colour (0xffc9d5ff)); g.setFont (FontOptions (11.0f));
            auto hz = [] (double f) { return f >= 1000 ? String (f / 1000.0, 1) + "k" : String (roundToInt (f)); };
            g.drawText (String (k == 0 ? "FILTER " : "EQ ") + hz (lo) + " - " + hz (hi) + " Hz", Rectangle<float> (fr.getX(), fr.getY() - 16, 200, 14), Justification::centredLeft);
        }
        // the reverb: rings, brighter and wider with its level now
        const auto c = right.getCentre().translated (0, -14); const float R = jmin (right.getWidth(), right.getHeight() - 100) * 0.48f;
        const float rl = jlimit (0.0f, 1.0f, (plugin.reverbLevelNow() + 60.0f) / 50.0f);
        ringPhase += 0.004f + 0.01f * rl; if (ringPhase > 1.0f) ringPhase -= 1.0f;
        for (int k = 0; k < 7; ++k)
        {
            const float f = std::fmod (k / 7.0f + ringPhase, 1.0f), rr = R * (0.12f + 0.88f * f);
            g.setColour (Colour (0xffa9bcff).withAlpha ((0.15f + 0.6f * rl) * (1.0f - f) + 0.08f));
            g.drawEllipse (Rectangle<float> (rr * 2, rr * 2).withCentre (c), 1.3f);
        }
        g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (12, 12).withCentre (c));
        if (plugin.duckNow() < -0.5f)
        { g.setColour (Colour (0xffc9d5ff)); g.setFont (FontOptions (11.0f));
          g.drawText ("DUCK " + String::fromUTF8 ("\xe2\x88\x92") + String (-plugin.duckNow(), 1) + " dB", right.reduced (14, 12).withTrimmedTop (18).removeFromTop (16), Justification::centredLeft); }
    }
    float ringPhase = 0;
    void spaceControls (Graphics& g)
    {
        static const char* nn[] { "1/4", "1/8 D", "1/8" };
        for (int i = 0; i < 3; ++i) pill (g, noteR (i), nn[i], plugin.echoNote() == i);
        pill (g, syncR(), "SYNC", plugin.echoSync());
        auto sgn = [] (double x, int dec) { return (x > 0 ? "+" : x < 0 ? String::fromUTF8 ("\xe2\x88\x92") : String()) + String (std::abs (x), dec); };
        for (int i = 0; i < 2; ++i)
        {
            const auto r = bigCardR (i);
            g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (r, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 18, 1);
            const float D = jmin (r.getWidth() - 70, 150.0f);
            const auto d = Rectangle<float> (D, D).withCentre ({ r.getCentreX(), r.getY() + 34 + D / 2 });
            const double val = i == 0 ? plugin.echoShownDb() : plugin.reverbShownDb();
            dial (g, d, (float) (val + 40.0) / 40.0f);
            const bool aut = i == 0 ? plugin.echoAuto() : plugin.reverbAuto();
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (10.0f, true, 0.22f));
            g.drawText (String (i == 0 ? "ECHO" : "REVERB") + (aut ? " (AUTO)" : ""), Rectangle<float> (r.getX(), d.getBottom() + 22, r.getWidth(), 18), Justification::centred);
            g.setColour (Colours::white); g.setFont (FontOptions (28.0f));
            g.drawText (sgn (val, 1) + " dB", Rectangle<float> (r.getX(), d.getBottom() + 44, r.getWidth(), 34), Justification::centred);
        }
        knobCard (g, 0, "FEEDBACK", String (roundToInt (plugin.echoFb())) + " %", (float) plugin.echoFb() / 95.0f);
        knobCard (g, 1, "DECAY", String (plugin.decaySec(), 1) + " s", (float) (std::log2 (plugin.decaySec() / 0.3) / std::log2 (8.0 / 0.3)));
        knobCard (g, 2, "PRE-DELAY", String (roundToInt (plugin.preDelayMs())) + " ms", (float) plugin.preDelayMs() / 200.0f);
        knobCard (g, 3, "SIZE", maxdsp::VoiceSpace::roomName ((maxdsp::VoiceSpace::Room) plugin.room()), plugin.room() / 3.0f);
        knobCard (g, 4, "DUCK", plugin.duckPct() < 0.5 ? String ("off") : String (roundToInt (plugin.duckPct())) + " %", (float) plugin.duckPct() / 100.0f);
    }
    void colorControls (Graphics& g)
    {
        static const char* mn[] { "TUBE", "TAPE", "CONSOLE" };
        for (int i = 0; i < 3; ++i) pill (g, colorModeR (i), mn[i], plugin.colorMode() == i);
        for (int i = 0; i < 2; ++i)
        {
            const auto r = bigCardR (i);
            g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (r, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 18, 1);
            const float D = jmin (r.getWidth() - 70, 150.0f);
            const auto d = Rectangle<float> (D, D).withCentre ({ r.getCentreX(), r.getY() + 34 + D / 2 });
            const double val = i == 0 ? plugin.colorDriveShown() : plugin.colorMix();
            dial (g, d, (float) val / 100.0f);
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (10.0f, true, 0.22f));
            g.drawText (i == 0 ? (plugin.colorDriveAuto() ? "DRIVE (AUTO)" : "DRIVE") : "MIX", Rectangle<float> (r.getX(), d.getBottom() + 22, r.getWidth(), 18), Justification::centred);
            g.setColour (Colours::white); g.setFont (FontOptions (28.0f));
            g.drawText (String (roundToInt (val)) + " %", Rectangle<float> (r.getX(), d.getBottom() + 44, r.getWidth(), 34), Justification::centred);
        }
        const double eo = plugin.colorEO(), ev = (eo + 100.0) / 2.0;
        auto sgn = [] (double x, int dec) { return (x > 0 ? "+" : x < 0 ? String::fromUTF8 ("\xe2\x88\x92") : String()) + String (std::abs (x), dec); };
        knobCard (g, 0, "WARMTH", sgn (plugin.colorWarmth(), 1) + " dB", (float) (plugin.colorWarmth() + 6.0) / 12.0f);
        knobCard (g, 1, "EVEN / ODD", String (roundToInt (ev)) + " / " + String (100 - roundToInt (ev)), (float) ev / 100.0f);
        knobCard (g, 2, "TONE", sgn (plugin.colorTone() * 0.06, 1) + " dB", (float) (plugin.colorTone() + 100.0) / 200.0f);
        knobCard (g, 3, "FOCUS", plugin.colorFocus() >= 1000 ? String (plugin.colorFocus() / 1000.0, 1) + " kHz" : String (roundToInt (plugin.colorFocus())) + " Hz",
                  (float) (std::log2 (plugin.colorFocus() / 100.0) / std::log2 (100.0)));
        knobCard (g, 4, "OUTPUT", sgn (plugin.colorOut(), 1) + " dB", (float) (plugin.colorOut() + 12.0) / 24.0f);
    }
    void airDetail (Graphics& g, Rectangle<float> v)
    {
        auto left = v.withWidth (v.getWidth() * 0.42f), right = v.withTrimmedLeft (v.getWidth() * 0.42f);
        g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText ("STEREO FIELD", left.reduced (20, 12).removeFromTop (16), Justification::centredLeft);
        g.drawText ("SHINE " + String::fromUTF8 ("\xc2\xb7 ") + String (plugin.airHz() / 1000.0, 1) + " kHz", right.reduced (14, 12).removeFromTop (16), Justification::centredLeft);
        // the field: circles, axes, the points
        const auto c = left.getCentre().translated (0, 10); const float R = jmin (left.getWidth(), left.getHeight()) * 0.38f;
        g.setColour (Colours::white.withAlpha (0.1f)); g.drawEllipse (Rectangle<float> (R * 2, R * 2).withCentre (c), 1.0f); g.drawEllipse (Rectangle<float> (R, R).withCentre (c), 1.0f);
        g.fillRect (c.x - R, c.y, R * 2, 1.0f); g.fillRect (c.x, c.y - R, 1.0f, R * 2);
        g.setColour (Colours::white.withAlpha (0.55f)); g.setFont (FontOptions (11.0f));
        g.drawText ("M", Rectangle<float> (c.x - 8, c.y - R - 18, 16, 14), Justification::centred);
        g.drawText ("L", Rectangle<float> (c.x - R - 20, c.y - 7, 14, 14), Justification::centred);
        g.drawText ("R", Rectangle<float> (c.x + R + 6, c.y - 7, 14, 14), Justification::centred);
        for (auto& d : dots) if (d.a > 0.02f) { g.setColour (Colours::white.withAlpha (d.a * 0.8f)); g.fillEllipse (c.x + d.x * R - 1.3f, c.y - d.y * R - 1.3f, 2.6f, 2.6f); }
        // the shine curve over the spectrum
        const auto plot = right.reduced (14, 30).withTrimmedBottom (10);
        Path fill; for (int i = 0; i < bins; ++i) { const float x = plot.getX() + plot.getWidth() * i / (bins - 1), y = jlimit (plot.getY(), plot.getBottom(), plot.getBottom() - (spec[(size_t) i] + 80.0f) / 75.0f * plot.getHeight()); if (i == 0) { fill.startNewSubPath (x, plot.getBottom()); fill.lineTo (x, y); } else fill.lineTo (x, y); }
        fill.lineTo (plot.getRight(), plot.getBottom()); fill.closeSubPath();
        { ColourGradient ag (Colour (0x668caaff), 0, plot.getY(), Colour (0x003c64ff), 0, plot.getBottom(), false); g.setGradientFill (ag); g.fillPath (fill); }
        const float mid = plot.getY() + plot.getHeight() * 0.3f;
        Path cv; for (int i = 0; i <= 80; ++i) { const float hz = 30.0f * std::pow (20000.0f / 30.0f, i / 80.0f); const float x = fx (hz, plot), y = jlimit (plot.getY(), plot.getBottom(), mid - (float) plugin.airCurveDb (hz) * 5.0f); if (i == 0) cv.startNewSubPath (x, y); else cv.lineTo (x, y); }
        g.setColour (Colours::white); g.strokePath (cv, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        const float hx = fx ((float) plugin.airHz(), plot), hy = jlimit (plot.getY(), plot.getBottom(), mid - (float) plugin.airCurveDb (plugin.airHz()) * 5.0f);
        g.setColour (blue); g.fillEllipse (Rectangle<float> (14, 14).withCentre ({ hx, hy })); g.setColour (Colours::white); g.drawEllipse (Rectangle<float> (14, 14).withCentre ({ hx, hy }), 2.0f);
        g.setColour (Colours::white.withAlpha (0.5f)); g.setFont (FontOptions (10.5f));
        for (float f : { 100.0f, 1000.0f, 10000.0f }) g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), Rectangle<float> (fx (f, plot) - 16, plot.getBottom() + 4, 32, 12), Justification::centred);
    }
    Rectangle<float> tameModeR (int i) const { const auto v = vizR(); return { v.getX() + 22 + i * 132.0f, v.getBottom() - 46, 124, 32 }; }
    static constexpr int kCutPts = 120;
    std::array<float, kCutPts> cutEase {};
    // TAME (design/324_mod_tame.png): the live spectrum, "CUT NOW" - what Tame takes away at each frequency this moment -
    // the learnt resonances marked, the de-ess zone with what it does now; the mode chips under the plot
    void tameDetail (Graphics& g, Rectangle<float> v)
    {
        const auto area = v.withTrimmedBottom (56.0f);
        freqGrid (g, area);
        const auto plot = area.reduced (0, 14).withTrimmedBottom (14);
        auto yOf = [&] (float db) { return jlimit (plot.getY(), plot.getBottom(), plot.getY() + (6.0f - db) / 86.0f * plot.getHeight()); };
        const auto& l = plugin.learnt();
        // the de-ess zone (4.5 - 10 kHz), brighter while it acts
        const float de = plugin.deessNow();
        {
            const float x0 = fx (4500.0f, plot), x1 = fx (10000.0f, plot);
            g.setColour (pink.withAlpha (0.10f + jlimit (0.0f, 0.25f, de * 0.04f))); g.fillRect (Rectangle<float> (x0, plot.getY() + 22, x1 - x0, plot.getHeight() - 22));
            g.setColour (pink); g.setFont (FontOptions (11.5f, Font::bold));
            g.drawText (de > 0.05f ? "DE-ESS " + String::fromUTF8 ("\xe2\x88\x92") + String (de, 1) : String ("DE-ESS"), Rectangle<float> (x0, plot.getY() + 46, x1 - x0, 16), Justification::centred);
        }
        // the learnt resonances: a stripe and its frequency
        for (int k = 0; l.valid && k < l.numCuts; ++k)
        {
            const float x = fx ((float) l.cuts[(size_t) k].hz, plot), w = jmax (6.0f, plot.getWidth() * 0.022f);
            g.setColour (pink.withAlpha (0.16f)); g.fillRect (Rectangle<float> (x - w / 2, plot.getY() + 22, w, plot.getHeight() - 22));
            const double hz = l.cuts[(size_t) k].hz;
            g.setColour (pink); g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (hz >= 1000 ? String (hz / 1000.0, 1) + "k" : String (roundToInt (hz)), Rectangle<float> (x - 24, plot.getBottom() - 34, 48, 14), Justification::centred);
        }
        // the live spectrum (eased), filled
        Path fill, line;
        for (int i = 0; i < bins; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * i / (bins - 1), y = yOf (spec[(size_t) i] + 10.0f);
            if (i == 0) { fill.startNewSubPath (x, plot.getBottom()); fill.lineTo (x, y); line.startNewSubPath (x, y); }
            else { fill.lineTo (x, y); line.lineTo (x, y); }
        }
        fill.lineTo (plot.getRight(), plot.getBottom()); fill.closeSubPath();
        { ColourGradient ag (Colour (0x8c8caaff), 0, plot.getY(), Colour (0x003c64ff), 0, plot.getBottom(), false); g.setGradientFill (ag); g.fillPath (fill); }
        g.setColour (Colour (0xb3bed2ff)); g.strokePath (line, PathStrokeType (1.0f));
        // CUT NOW: a line at the top that dips where Tame takes level away this moment (eased per point)
        const float base = plot.getY() + 22.0f;
        Path cut;
        for (int i = 0; i < kCutPts; ++i)
        {
            const float hz = 30.0f * std::pow (20000.0f / 30.0f, i / (float) (kCutPts - 1));
            const float want = (float) plugin.tameCutNow (hz);
            auto& e = cutEase[(size_t) i]; e += (want - e) * (want < e ? 0.6f : 0.12f);
            const float x = fx (hz, plot), y = jmin (plot.getBottom(), base - e * 4.0f);
            if (i == 0) cut.startNewSubPath (x, y); else cut.lineTo (x, y);
        }
        g.setColour (Colours::white); g.strokePath (cut, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
        g.drawText ("CUT NOW", Rectangle<float> (plot.getX() + 14, plot.getY() + 2, 120, 16), Justification::centredLeft);
        if (! l.valid)
        {
            g.setColour (Colours::white.withAlpha (0.75f)); g.setFont (FontOptions (13.0f));
            g.drawText ("Press Learn whole song: Tame finds this voice's resonances.", plot.withTrimmedTop (40).removeFromTop (20), Justification::centred);
        }
        // the mode chips
        static const char* names[] { "STATIC", "DYNAMIC", "SPECTRAL" };
        for (int i = 0; i < 3; ++i)
        {
            const auto r2 = tameModeR (i); const bool on = plugin.tameMode() == i;
            g.setColour (on ? Colours::white : Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (r2, 16);
            g.setColour (on ? Colour (0xff061247) : Colour (0xffc9d5ff)); g.setFont (MaxHW::font (9.5f, true, 0.16f));
            g.drawText (names[i], r2, Justification::centred);
        }
        g.setColour (Colours::white.withAlpha (0.6f)); g.setFont (FontOptions (12.0f));
        g.drawText (plugin.tameMode() == 2 ? "Every frequency, every moment. 21 ms" : plugin.tameMode() == 1 ? "Learnt bands, while they ring. 0 ms" : "Learnt bands, all the time. 0 ms",
                    Rectangle<float> (v.getX() + 22 + 3 * 132.0f, v.getBottom() - 46, v.getWidth() - 44 - 3 * 132.0f, 32), Justification::centredLeft);
    }
    void footer (Graphics& g, Rectangle<float> r, const String& value, const String& label, bool on)
    {
        g.setColour (on ? Colour (0xffc3d0ff) : dimTxt); g.setFont (MaxHW::font (8.0f, true, 0.16f)); g.drawText (label, Rectangle<float> (r.getX() + 12, r.getBottom() - 40, r.getWidth() - 24, 12), Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (FontOptions (16.0f)); g.drawText (value, Rectangle<float> (r.getX() + 12, r.getBottom() - 28, r.getWidth() - 24, 20), Justification::centredLeft);
    }
    Rectangle<float> rowKnob (int k) const
    {
        if (selected == tune) { const auto r = tuneRightR(); const float w = (r.getWidth() - 24) / 3; return { r.getX() + k * (w + 12), detailR().getBottom() - 112, w, 92 }; }
        return rowR (k, selected == air ? 4 : 5);
    }
    // TUNE's own layout: the scale wheel on the left; the keyboard, the pitch trace and three knobs on the right
    Rectangle<float> tuneWheelR() const { const auto d = detailR(); return { d.getX() + 24, d.getY() + 54, 400, d.getHeight() - 74 }; }
    Rectangle<float> tuneRightR() const { const auto d = detailR(); return { d.getX() + 444, d.getY() + 54, d.getWidth() - 468, d.getHeight() - 74 }; }
    Rectangle<float> tuneKeysR() const  { const auto r = tuneRightR(); return r.withHeight (150); }
    Rectangle<float> tuneTraceR() const { const auto r = tuneRightR(); return { r.getX(), r.getY() + 162, r.getWidth(), detailR().getBottom() - 124 - (r.getY() + 162) }; }
    Rectangle<float> tuneChipR (int i) const { const auto d = detailR(); const float w[4] { 128, 112, 100, 104 }; float x = d.getRight() - 24; for (int k = 3; k >= i; --k) x -= w[k] + 8; return { x + 8, d.getY() + 12, w[i], 30 }; }
    Rectangle<float> colorModeR (int i) const { auto d = detailR(); return { d.getRight() - 24 - (3 - i) * 116.0f + 8, d.getY() + 12, 108, 30 }; }
    Rectangle<float> filterR (int k) const   // 0: the echo's filter (left panel), 1: the reverb's EQ (right panel)
    {
        const auto v = vizR(); const auto l = k == 0 ? v.withWidth (v.getWidth() * 0.62f) : v.withTrimmedLeft (v.getWidth() * 0.62f);
        return { l.getX() + (k == 0 ? 24.0f : 18.0f), l.getBottom() - 44, l.getWidth() - (k == 0 ? 48.0f : 36.0f), 26 };
    }
    Rectangle<float> echoFilterR() const { return filterR (0); }
    float filterX (double hz, int k = 0) const { const auto r = filterR (k); return r.getX() + r.getWidth() * (float) (std::log (hz / 20.0) / std::log (1000.0)); }
    double filterHz (float x, int k = 0) const { const auto r = filterR (k); return 20.0 * std::pow (1000.0, jlimit (0.0, 1.0, (double) ((x - r.getX()) / r.getWidth()))); }
    // (2026-12-26, design-34) the cards of the two big knobs: equally wide (so the knobs stand level), the second one on the page's right edge
    Rectangle<float> bigCardR (int i) const { return i == 0 ? bigKnobR (0).withTrimmedRight (9) : bigKnobR (1).withTrimmedLeft (9); }
    Rectangle<float> syncR() const { auto d = detailR(); return { d.getRight() - 24 - 100.0f, d.getY() + 12, 100, 30 }; }
    Rectangle<float> noteR (int i) const { auto d = detailR(); return { d.getRight() - 24 - 100.0f - (3 - i) * 100.0f, d.getY() + 12, 92, 30 }; }
    Rectangle<float> bigKnobR (int i) const { const auto b = bigR(); const float w = b.getWidth() / 2; return Rectangle<float> (w, b.getHeight()).withPosition (b.getX() + i * w, b.getY()); }
    void knobCard (Graphics& g, int k, const String& label, const String& value, float v01, bool isSwitch = false, bool switchOn = true)
    {
        const auto r = rowKnob (k);
        g.setColour (Colour (0x47000000)); g.fillRoundedRectangle (r, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 18, 1);
        const auto d = Rectangle<float> (r.getX() + 18, r.getCentreY() - 26, 52, 52);
        if (isSwitch)
        {
            const auto t = Rectangle<float> (d.getX(), d.getCentreY() - 13, 48, 26);
            g.setColour (switchOn ? Colours::white : Colour (0xff24305e)); g.fillRoundedRectangle (t, 13);
            g.setColour (switchOn ? Colour (0xff1636c9) : Colour (0xff7f8fc4)); g.fillEllipse (Rectangle<float> (20, 20).withCentre ({ switchOn ? t.getRight() - 13 : t.getX() + 13, t.getCentreY() }));
        }
        else dial (g, d, v01);
        String lab = label;
        if (lab.endsWith (" (AUTO)"))   // automatic: a small tag in the corner, the name stays whole
        {
            lab = lab.dropLastCharacters (7);
            g.setColour (Colour (0xff4d78ff).withAlpha (0.35f)); const auto tg = Rectangle<float> (r.getRight() - 46, r.getY() + 8, 38, 14);
            g.fillRoundedRectangle (tg, 7); g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (7.5f, true, 0.12f)); g.drawText ("AUTO", tg, Justification::centred);
        }
        g.setColour (Colour (0xff9fb2f0)); g.setFont (MaxHW::font (9.0f, true, 0.2f)); g.drawText (lab, Rectangle<float> (d.getRight() + 14, r.getCentreY() - 22, r.getWidth() - 100, 14), Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (FontOptions (21.0f)); g.drawText (value, Rectangle<float> (d.getRight() + 14, r.getCentreY() - 6, r.getWidth() - 100, 26), Justification::centredLeft);
    }
    void dial (Graphics& g, Rectangle<float> d, float v)
    {
        const float a0 = -2.356f, a1 = 2.356f, a = a0 + (a1 - a0) * jlimit (0.0f, 1.0f, v); const float R = d.getWidth() / 2 + 7;
        Path track; track.addCentredArc (d.getCentreX(), d.getCentreY(), R, R, 0, a0, a1, true);
        g.setColour (Colours::white.withAlpha (0.12f)); g.strokePath (track, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        Path arc; arc.addCentredArc (d.getCentreX(), d.getCentreY(), R, R, 0, a0, a, true);
        g.setColour (Colours::white); g.strokePath (arc, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        { Path sh; sh.addEllipse (d); DropShadow (Colour (0x8c00001e), 14, { 0, 6 }).drawForPath (g, sh); }
        ColourGradient kg (Colours::white, d.getX() + d.getWidth() * 0.35f, d.getY() + d.getHeight() * 0.3f, Colour (0xff9fb3ff), d.getRight(), d.getBottom(), true);
        kg.addColour (0.45, Colour (0xffe2e8ff)); g.setGradientFill (kg); g.fillEllipse (d);
        Path ptr; ptr.addRoundedRectangle (-2.0f, -d.getHeight() / 2 + 5, 4.0f, d.getHeight() * 0.26f, 2.0f);
        g.setColour (Colour (0xff0b1f7a)); g.fillPath (ptr, AffineTransform::rotation (a).translated (d.getCentreX(), d.getCentreY()));
    }

    void detail (Graphics& g)
    {
        const auto d = detailR();
        { ColourGradient bg (Colour (0xff0f2aa8), d.getX(), d.getY(), Colour (0xff061247), d.getRight(), d.getBottom(), false); bg.addColour (0.45, Colour (0xff0a1d78)); g.setGradientFill (bg); g.fillRoundedRectangle (d, 22); }
        { ColourGradient glow (Colour (0x4c4068ff), d.getX() + d.getWidth() * 0.25f, d.getY() + d.getHeight() * 0.6f, Colour (0x004068ff), d.getX() + d.getWidth() * 0.25f + 520, d.getY() + d.getHeight() * 0.6f, true); g.setGradientFill (glow); g.fillRoundedRectangle (d, 22); }
        g.setColour (Colours::white.withAlpha (0.1f)); g.drawRoundedRectangle (d, 22, 1.0f);
        g.setColour (Colours::white); g.setFont (MaxHW::font (11.0f, true, 0.28f)); g.drawText (modName (selected), Rectangle<float> (d.getX() + 24, d.getY() + 16, 200, 22), Justification::centredLeft);
        if (selected == tune) { tunePage (g); return; }
        if (! built (selected))
        {
            g.setColour (Colour (0xffc9d5ff)); g.setFont (FontOptions (15.0f));
            g.drawText ("This module is next: it is being measured on the reference chain, then built and null-tested.", d.withTrimmedTop (40), Justification::centred);
            return;
        }
        const auto v = vizR();
        { ColourGradient vg (Colour (0x9e020828), 0, v.getY(), Colour (0x6b020828), 0, v.getBottom(), false); g.setGradientFill (vg); g.fillRoundedRectangle (v, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (v, 18, 1); }
        if (selected == tone) toneDetail (g, v); else if (selected == tame) tameDetail (g, v); else if (selected == air) airDetail (g, v); else if (selected == color) colorDetail (g, v); else if (selected == space) spaceDetail (g, v); else dynDetail (g, v);
        if (selected == color) { colorControls (g); return; }
        if (selected == space) { spaceControls (g); return; }
        if (selected == tone || selected == dyn || selected == tame) { pageControls (g); return; }
        // the big card: Intensity / Match
        const auto b = bigR();
        g.setColour (Colour (0x40000000)); g.fillRoundedRectangle (b, 18); g.setColour (Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (b, 18, 1);
        // (design/324_max_voice.png) WHAT IT HEARD beside the orb, once the song was learnt
        StringArray keys; for (auto k : { "Voice", "Level", "Sibilance", "Mud", "Breaths", "Key" }) if (plugin.heard (k).isNotEmpty()) keys.add (k);
        const auto ob = keys.isEmpty() ? b : b.withWidth (176.0f);
        orb (g, ob.withTrimmedBottom (70), selected == tone ? matchEase / 100.0f : intensityEase / 150.0f);
        g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (10.0f, true, 0.22f));
        g.drawText (selected == tone ? "MATCH" : "INTENSITY", Rectangle<float> (ob.getX(), ob.getBottom() - 70, ob.getWidth(), 18), Justification::centred);
        g.setColour (Colours::white); g.setFont (FontOptions (26.0f));
        g.drawText (String (roundToInt (selected == tone ? matchEase : intensityEase)) + " %", Rectangle<float> (ob.getX(), ob.getBottom() - 50, ob.getWidth(), 32), Justification::centred);
        if (! keys.isEmpty())
        {
            auto lr = b.withTrimmedLeft (182.0f).reduced (6, 14);
            g.setColour (Colour (0xffc9d5ff)); g.setFont (MaxHW::font (9.5f, true, 0.24f));
            g.drawText ("WHAT IT HEARD", lr.removeFromTop (18), Justification::centredLeft);
            lr.removeFromTop (6);
            const float rh = jmin (40.0f, lr.getHeight() / (float) keys.size());
            for (auto& k : keys)
            {
                auto row = lr.removeFromTop (rh);
                g.setColour (Colours::white.withAlpha (0.08f)); g.fillRect (row.withHeight (1.0f));
                g.setColour (dimTxt); g.setFont (FontOptions (11.0f));
                g.drawText (k, row.withTrimmedTop (3).withHeight (14), Justification::centredLeft);
                g.setColour (lightTxt); g.setFont (FontOptions (12.0f));
                g.drawText (plugin.heard (k), row.withTrimmedTop (17).withHeight (16), Justification::centredLeft, true);
            }
        }
        // the knob row
        if (selected == air)
        {
            knobCard (g, 0, plugin.airAuto() ? "AIR (AUTO)" : "AIR", (plugin.airShownDb() >= 0 ? "+" : "") + String (plugin.airShownDb(), 1) + " dB", (float) (plugin.airShownDb() + 6.0) / 18.0f);
            knobCard (g, 1, "WIDTH", String (roundToInt (plugin.widthPct())) + " %", (float) plugin.widthPct() / 200.0f);
            knobCard (g, 2, "DOUBLER", String (roundToInt (plugin.doublerPct())) + " %", (float) plugin.doublerPct() / 100.0f);
            knobCard (g, 3, "FREQ", String (plugin.airHz() / 1000.0, 1) + " kHz", (float) std::log2 (plugin.airHz() / 2000.0) / 3.32f);
            return;
        }
    }
    void freqGrid (Graphics& g, Rectangle<float> v)
    {
        for (float f : { 100.0f, 1000.0f, 10000.0f }) { g.setColour (Colours::white.withAlpha (0.07f)); g.fillRect (fx (f, v), v.getY() + 10, 1.0f, v.getHeight() - 34); }
        g.setColour (Colour (0x99a0b4f0)); g.setFont (FontOptions (10.0f));
        for (auto [f, t] : { std::pair<float, const char*> { 50, "50" }, { 100, "100" }, { 200, "200" }, { 500, "500" }, { 1000, "1k" }, { 2000, "2k" }, { 5000, "5k" }, { 10000, "10k" } })
            g.drawText (t, Rectangle<float> (fx (f, v) - 16, v.getBottom() - 20, 32, 14), Justification::centred);
    }
    void toneDetail (Graphics& g, Rectangle<float> v)
    {
        freqGrid (g, v);
        const auto plot = v.reduced (0, 14).withTrimmedBottom (14);
        auto yOf = [&] (float db) { return jlimit (plot.getY(), plot.getBottom(), plot.getY() + (6.0f - db) / 86.0f * plot.getHeight()); };
        // the live analyser (eased) with its peak line
        Path fill, line, pk;
        for (int i = 0; i < bins; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * i / (bins - 1), y = yOf (spec[(size_t) i] + 10.0f), py = yOf (peak[(size_t) i] + 10.0f);
            if (i == 0) { fill.startNewSubPath (x, plot.getBottom()); fill.lineTo (x, y); line.startNewSubPath (x, y); pk.startNewSubPath (x, py); }
            else { fill.lineTo (x, y); line.lineTo (x, y); pk.lineTo (x, py); }
        }
        fill.lineTo (plot.getRight(), plot.getBottom()); fill.closeSubPath();
        { ColourGradient ag (Colour (0x8c8caaff), 0, plot.getY(), Colour (0x003c64ff), 0, plot.getBottom(), false); g.setGradientFill (ag); g.fillPath (fill); }
        g.setColour (Colour (0xb3bed2ff)); g.strokePath (line, PathStrokeType (1.0f));
        g.setColour (Colours::white.withAlpha (0.25f)); g.strokePath (pk, PathStrokeType (1.0f));
        // the learnt voice (dashed) and the target (pink), dB re 1 kHz, around the middle of the plot
        const auto& m = plugin.matchEq();
        auto curve = [&] (const std::vector<float>& db, Colour c, bool dashed)
        {
            if ((int) db.size() != maxdsp::VoiceMatchEq::kGridN) return;
            Path p; for (int i = 0; i < maxdsp::VoiceMatchEq::kGridN; ++i) { const float x = fx ((float) maxdsp::VoiceMatchEq::gridHz (i), plot), y = yOf (db[(size_t) i] - 30.0f); if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
            g.setColour (c);
            if (dashed) { Path d; const float dl[] { 4, 4 }; PathStrokeType (1.4f).createDashedStroke (d, p, dl, 2); g.fillPath (d); }
            else g.strokePath (p, PathStrokeType (1.6f));
        };
        if (m.learnt()) curve (m.voiceDb(), Colour (0xd9c8d7ff), true);
        curve (m.targetDb(), pink, false);
        // the correction (white) at the current Match Amount, with its three numbered bands
        const float k = matchEase / 100.0f, mid = yOf (-30.0f);
        Path c; for (int i = 0; i <= 160; ++i) { const float hz = 30.0f * std::pow (20000.0f / 30.0f, i / 160.0f); const float x = fx (hz, plot), y = jlimit (plot.getY(), plot.getBottom(), mid - (float) plugin.toneCurveDb (hz) * 5.0f); if (i == 0) c.startNewSubPath (x, y); else c.lineTo (x, y); }
        { Path f2 = c; f2.lineTo (plot.getRight(), plot.getBottom()); f2.lineTo (plot.getX(), plot.getBottom()); f2.closeSubPath(); ColourGradient wg (Colour (0x29ffffff), 0, mid - 40, Colour (0x00ffffff), 0, plot.getBottom(), false); g.setGradientFill (wg); g.fillPath (f2); }
        g.setColour (Colours::white); g.strokePath (c, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
        // legend / state
        auto lg = Rectangle<float> (v.getX() + 10, v.getY() + 10, 360, 24);
        g.setColour (Colour (0xcc020828)); g.fillRoundedRectangle (lg, 12);
        g.setFont (MaxHW::font (9.0f, true, 0.06f));
        g.setColour (Colour (0xffc8d7ff)); g.drawText ("- - YOUR VOICE", lg.withTrimmedLeft (12).withWidth (110), Justification::centredLeft);
        g.setColour (pink); g.drawText (plugin.referenceName().isNotEmpty() ? "REFERENCE" : "TARGET", lg.withTrimmedLeft (124).withWidth (100), Justification::centredLeft);
        g.setColour (Colours::white); g.drawText ("CORRECTION", lg.withTrimmedLeft (224).withWidth (120), Justification::centredLeft);
        if (! m.learnt())
        {
            g.setColour (Colour (0xffc9d5ff)); g.setFont (FontOptions (13.0f));
            g.drawText (plugin.isListening() ? "Listening... play the vocal, then press Listen again." : "Press Listen and play the vocal: Max Voice learns it.", v.withTrimmedTop (36).withHeight (24), Justification::centred);
        }
        if (plugin.learnFailed) { g.setColour (pink); g.setFont (FontOptions (12.0f)); g.drawText ("Too little voice was heard - play a sung part and listen again.", v.withTrimmedTop (60).withHeight (20), Justification::centred); }
        // the numbered nodes (drag them): 1 low cut, 2 body, 3 mud, 4 presence, 5 air
        const Colour nc[5] { Colour (0xff3df5ff), Colour (0xff2fe0b0), Colour (0xff4d78ff), Colour (0xffff4daa), Colour (0xff9a6bff) };
        for (int i = 0; i < 5; ++i)
        {
            const auto c = nodePos (i);
            g.setColour (Colours::black.withAlpha (0.35f)); g.fillEllipse (Rectangle<float> (24, 24).withCentre (c.translated (0, 2)));
            g.setColour (nc[i]); g.fillEllipse (Rectangle<float> (22, 22).withCentre (c));
            g.setColour (Colours::white); g.drawEllipse (Rectangle<float> (22, 22).withCentre (c), 1.5f);
            g.setColour (Colour (0xff061247)); g.setFont (FontOptions (12.0f, Font::bold)); g.drawText (String (i + 1), Rectangle<float> (22, 22).withCentre (c), Justification::centred);
        }
    }
    // DYNAMICS (design/324_mod_dyn.png): the voice scrolling by - what comes in (light) and what is left after the gain reduction (white) as a
    // mirrored waveform -, the gain reduction riding on top, the newest moment on the right
    void dynDetail (Graphics& g, Rectangle<float> v)
    {
        const auto plot = v.reduced (16, 24);
        const float mid = plot.getY() + plot.getHeight() * 0.58f, half = plot.getHeight() * 0.36f;
        g.setColour (Colours::white.withAlpha (0.05f)); for (int i = 1; i < 4; ++i) g.fillRect (plot.getX(), plot.getY() + plot.getHeight() * i / 4, plot.getWidth(), 1.0f);
        auto wave = [&] (const float* h, Colour c, bool grad)
        {
            Path p;
            for (int i = 0; i < 240; ++i) { const float x = plot.getX() + plot.getWidth() * i / 239.0f, a = h[(grPos + i) % 240] * half; if (i == 0) p.startNewSubPath (x, mid - a); else p.lineTo (x, mid - a); }
            for (int i = 239; i >= 0; --i) { const float x = plot.getX() + plot.getWidth() * i / 239.0f, a = h[(grPos + i) % 240] * half; p.lineTo (x, mid + a); }
            p.closeSubPath();
            if (grad) { ColourGradient wg (c, 0, mid - half, c.withAlpha (0.55f), 0, mid, true); g.setGradientFill (wg); } else g.setColour (c);
            g.fillPath (p);
        };
        wave (inHist, Colour (0x667c96ff), false);              // in: what the compressor was given
        wave (outHist, Colour (0xf0eef2ff), true);              // what is left of it after the reduction
        // the gain reduction on top (0 dB at the top line, 12 dB down to a third of the plot)
        const float top = plot.getY() + 14;
        Path gp;
        for (int i = 0; i < 240; ++i) { const float x = plot.getX() + plot.getWidth() * i / 239.0f, y = top + jmin (1.0f, grHist[(grPos + i) % 240] / 12.0f) * plot.getHeight() * 0.3f; if (i == 0) gp.startNewSubPath (x, y); else gp.lineTo (x, y); }
        g.setColour (Colours::white); g.strokePath (gp, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        { Path d; Path ln; ln.startNewSubPath (plot.getX(), top); ln.lineTo (plot.getRight(), top); const float dl[] { 5, 5 }; PathStrokeType (1.0f).createDashedStroke (d, ln, dl, 2); g.setColour (Colours::white.withAlpha (0.3f)); g.fillPath (d); }
        // now: a soft line at the right edge
        g.setColour (Colours::white.withAlpha (0.7f)); g.fillRect (plot.getRight() - 1.0f, plot.getY(), 1.5f, plot.getHeight());
        g.setColour (Colour (0x99a0b4f0)); g.setFont (FontOptions (10.0f));
        for (int db : { 6, 12 }) g.drawText (String::fromUTF8 ("\xe2\x88\x92") + String (db), Rectangle<float> (plot.getRight() - 34, top + plot.getHeight() * 0.3f * db / 12.0f - 7, 30, 14), Justification::centredRight);
        // the reading
        auto box = Rectangle<float> (v.getX() + 18, v.getBottom() - 56, 150, 40);
        g.setColour (Colour (0xcc020828)); g.fillRoundedRectangle (box, 10);
        g.setColour (Colour (0xff9fb2f0)); g.setFont (MaxHW::font (8.5f, true, 0.16f)); g.drawText ("GAIN REDUCTION", box.reduced (12, 6).withHeight (12), Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (FontOptions (17.0f));
        g.drawText ((grShow > 0.05f ? String::fromUTF8 ("\xe2\x88\x92") + String (grShow, 1) : String ("0.0")) + " dB", box.reduced (12, 6).withTrimmedTop (12), Justification::centredLeft);
    }
    void orb (Graphics& g, Rectangle<float> area, float v01)
    {
        const auto c = area.getCentre(); const float R = jmin (area.getWidth(), area.getHeight()) * 0.33f;
        { ColourGradient rg (Colour (0x3878a0ff), c.x - 20, c.y - 25, Colour (0x000a1450), c.x + R * 1.1f, c.y, true); g.setGradientFill (rg); g.fillEllipse (Rectangle<float> (R * 2.2f, R * 2.2f).withCentre (c)); }
        // a turning sphere of dots (Fibonacci points), brighter in front; it breathes a little with the output
        const int n = 700; const float ga = MathConstants<float>::pi * (3.0f - std::sqrt (5.0f)), rot = (float) phase * 0.35f, tilt = 0.35f;
        for (int i = 0; i < n; ++i)
        {
            const float y = 1 - 2 * (i + 0.5f) / n, rr = std::sqrt (1 - y * y), a = i * ga;
            float X = std::cos (a) * rr, Z = std::sin (a) * rr; const float X2 = X * std::cos (rot) + Z * std::sin (rot); Z = -X * std::sin (rot) + Z * std::cos (rot); X = X2;
            const float Y = y * std::cos (tilt) - Z * std::sin (tilt), Z2 = y * std::sin (tilt) + Z * std::cos (tilt), depth = (Z2 + 1) / 2;
            const float r = R * (1.0f + 0.035f * outShow), s = 0.7f + 1.5f * depth;
            g.setColour (Colour::fromFloatRGBA (0.75f + 0.25f * depth, 0.8f + 0.2f * depth, 1.0f, 0.08f + 0.75f * depth * depth));
            g.fillRect (c.x + X * r - s / 2, c.y + Y * r - s / 2, s, s);
        }
        // the value arc: blue -> cyan -> violet -> pink (no yellow)
        const float R2 = R + 20, a0 = MathConstants<float>::pi * 0.75f, span = MathConstants<float>::pi * 1.5f;
        Path tr; tr.addCentredArc (c.x, c.y, R2, R2, 0, a0 + MathConstants<float>::halfPi, a0 + span + MathConstants<float>::halfPi, true);
        g.setColour (Colours::white.withAlpha (0.1f)); g.strokePath (tr, PathStrokeType (2.0f));
        const Colour cols[4] { Colour (0xff2a5bff), Colour (0xff3df5ff), Colour (0xff9a6bff), Colour (0xffff4daa) };
        const int N = 90; v01 = jlimit (0.0f, 1.0f, v01);
        for (int k = 0; k < N; ++k)
        {
            const float f = (float) k / N; if (f > v01) break;
            const float q = f * 3; const int j = jmin (2, (int) q); const Colour col = cols[j].interpolatedWith (cols[j + 1], q - j);
            Path seg; seg.addCentredArc (c.x, c.y, R2, R2, 0, a0 + span * f + MathConstants<float>::halfPi, a0 + span * (f + 1.0f / N) + MathConstants<float>::halfPi + 0.004f, true);
            g.setColour (col.withAlpha (0.35f + 0.65f * f / jmax (0.01f, v01))); g.strokePath (seg, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        const float ae = a0 + span * v01; g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (10, 10).withCentre ({ c.x + std::cos (ae) * R2, c.y + std::sin (ae) * R2 }));
    }
    void statusBar (Graphics& g)
    {
        const float y = (float) getHeight() - 52;
        auto sb = [&] (Rectangle<float> r, const String& t, bool on, Colour dot)
        {
            g.setColour (on ? Colour (0xff1636c9) : Colour (0xff12141b)); g.fillRoundedRectangle (r, 12);
            g.setColour (on ? blueHi : Colour (0xff1f2230)); g.drawRoundedRectangle (r, 12, 1);
            if (dot != Colours::transparentBlack) { g.setColour (dot); g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ r.getX() + 16, r.getCentreY() })); }
            g.setColour (on ? Colours::white : Colour (0xffc5cde6)); g.setFont (FontOptions (12.5f)); g.drawText (t, r.withTrimmedLeft (dot != Colours::transparentBlack ? 28 : 12).withTrimmedRight (8), Justification::centredLeft, true);
        };
        sb (gearR(), String::fromUTF8 ("\xe2\x9a\x99"), false, Colours::transparentBlack);
        sb (analysisR(), "Analysis", showAnalysis, Colour (0xff4d78ff));
        sb (againR(), plugin.isListening() ? String ("Stop and take") : String ("Listen again"), plugin.isListening(), Colours::transparentBlack);
        auto val = [&] (Rectangle<float> r, const String& k, const String& v)
        {
            g.setColour (Colour (0xff1f2230)); g.fillRect (r.getX(), r.getY() + 9, 1.0f, r.getHeight() - 18);
            g.setColour (Colour (0xff7a85a8)); g.setFont (FontOptions (12.5f)); g.drawText (k, r.withTrimmedLeft (12), Justification::centredLeft);
            g.setColour (Colours::white); g.drawText (v, r.withTrimmedRight (8), Justification::centredRight);
        };
        auto db = [] (double x) { return (x > 0.04 ? "+" : x < -0.04 ? String::fromUTF8 ("\xe2\x88\x92") : String()) + String (std::abs (x), 1) + " dB"; };
        val (inputR(), "Input", db (plugin.inDb())); val (outputR(), "Output", db (plugin.outDb())); val (mixR(), "Mix", String (roundToInt (plugin.mixPct())) + " %");
        { // intensity: a slim slider
            const auto r = intensityR();
            g.setColour (Colour (0xff12141b)); g.fillRoundedRectangle (r, 12); g.setColour (Colour (0xff1f2230)); g.drawRoundedRectangle (r, 12, 1);
            g.setColour (Colour (0xff9aa3bd)); g.setFont (MaxHW::font (9.0f, true, 0.16f)); g.drawText ("INTENSITY", r.withTrimmedLeft (12).withWidth (80), Justification::centredLeft);
            const auto t = Rectangle<float> (r.getX() + 96, r.getCentreY() - 3, r.getWidth() - 150, 6);
            g.setColour (Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (t, 3);
            ColourGradient ig (blueHi, t.getX(), 0, Colours::white, t.getRight(), 0, false); g.setGradientFill (ig); g.fillRoundedRectangle (t.withWidth (t.getWidth() * intensityEase / 150.0f), 3);
            g.setColour (Colours::white); g.fillRoundedRectangle (Rectangle<float> (18, 14).withCentre ({ t.getX() + t.getWidth() * intensityEase / 150.0f, t.getCentreY() }), 5);
            g.setFont (FontOptions (12.5f)); g.drawText (String (roundToInt (intensityEase)) + " %", r.withTrimmedRight (10), Justification::centredRight);
        }
        g.setColour (Colour (0xff7a85a8)); g.setFont (FontOptions (12.0f));
        g.drawText ("Latency " + String (roundToInt (plugin.getLatencySeconds() * 1000.0)) + " ms", Rectangle<float> (990, y, (float) getWidth() - 1016, 36), Justification::centredRight);
    }
    void referenceMenu()
    {
        PopupMenu m;
        m.addItem (String (CharPointer_UTF8 ("Load a reference vocal (isolated / acapella)\xe2\x80\xa6")), [this]
        {
            chooser = std::make_unique<FileChooser> ("Reference vocal", File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
            {
                const auto f = fc.getResult(); if (! f.existsAsFile()) return;
                String msg; if (! plugin.loadReference (f, msg)) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Voice", msg);
                repaint();
            });
        });
        m.addItem ("Use the built-in target", plugin.referenceName().isNotEmpty(), false, [this] { plugin.clearReference(); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (colorModeR (1).toNearestInt())));
    }
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxVoiceEditor)
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxVoicePlugin::createEditor() { return std::make_unique<MaxVoiceEditor> (*this); }
