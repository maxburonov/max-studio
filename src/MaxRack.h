#pragma once
// Max Virtual Mix Rack (built-in plug-in, 299): eight slots in series, each holding one of our fitted modules
// (maxdsp::RackModule - EQs, compressors, gates, colour, consoles, trim; every one fitted per measured setting of the
// reference rack's modules with Plugin Lab, docs/vmr_modules.md). Slot: module, power, solo, out gain, the module's
// knobs. Solo = only the soloed slots run (the others pass dry, in time). Window: design/max_rack_v7 (Graphite + Ice).
// Module names: for now the reference rack's own module names (the user's exception, 2026-11-12 07:27, CLAUDE.md: our
// names come later; review before Max Studio is shared outside, TODO 305); faces and artwork are our own.
// Threads: the window changes the state; a module is built on the message thread and handed to the audio thread;
// knob moves are worked out on the message thread by the module itself, the audio thread takes the numbers at the start of
// its block (2026-12-26, plugins-25: no memory asked for there).
// Automation (2026-12-26, plugins-42): every knob and switch of a loaded module is a parameter "s<slot's own number>.<control>".
#include "Common.h"
#include "MaxLook.h"
#include "MaxHardware.h"
#include "maxdsp/RackModule.h"
#include "MaxRackFaces.h"

namespace MaxRackInfo
{
    // names (for now the reference module's own name: the user's exception 2026-11-12 07:27), families and face style (family: 0 dynamics, 1 EQ, 2 colour, 3 console, 4 utility)
    struct Mod { const char* id; const char* name; int family; bool light; };
    inline const std::vector<Mod>& mods()
    {
        static const std::vector<Mod> m {
            { "The_Monster",    "The Monster",        0, false }, { "U73b",          "U73b",   0, true  },
            { "FG-2A",          "FG-2A",    0, true  }, { "Custom_Opto",   "Custom Opto", 0, true  },
            { "FG-116",         "FG-116",          0, false }, { "FG-116_Modern", "FG-116 Modern",  0, false },
            { "FG-116_Vintage", "FG-116 Vintage",  0, false }, { "FG-401",        "FG-401",         0, false },
            { "FG-Stress",      "FG-Stress",       0, false }, { "Gate_Classic",  "Gate Classic",             0, false },
            { "Gate_Drums",     "Gate Drums",        0, false },
            { "FG-S",           "FG-S",        1, false }, { "FG-N",          "FG-N",       1, true  },
            { "FG-A",           "FG-A",             1, false }, { "CS-EQ",         "CS-EQ",          1, false },
            { "CS-Lift",        "CS-Lift",              1, true  }, { "AirEQ_Air",     "AirEQ Air",         1, true  },
            { "AirEQ_Earth",    "AirEQ Earth",       1, true  },
            { "Hollywood",      "Hollywood",       2, false }, { "London",        "London",     2, false },
            { "New_York",       "New York",      2, false }, { "Revival",       "Revival",            2, true  },
            { "FG-73",          "FG-73",         2, false }, { "FG-76",         "FG-76",              2, true  },   // preamps (Lab 1.6.2)
            { "Blackbird_Studio", "Blackbird Studio", 2, false }, { "Classic_Instruments", "Classic Instruments", 2, false },   // virtual mics (Lab 1.6.2)
            { "Classic_Tubes",  "Classic Tubes", 2, false },
            { "VCC_Channel",    "VCC Channel",   3, false }, { "VCC_MixBuss",   "VCC MixBuss",      3, false },
            { "Trimmer",        "Trimmer",              4, false },
        };
        return m;
    }
    inline const Mod* find (const String& id) { for (auto& m : mods()) if (id == m.id) return &m; return nullptr; }
    inline const char* familyName (int f) { static const char* n[] { "DYNAMICS", "EQ", "COLOUR", "CONSOLE", "UTILITY" }; return n[jlimit (0, 4, f)]; }
    // Graphite Serious family colours (design/max_rack.html THEMES.serious, approved 2026-11-12 09:19)
    inline Colour famC1 (int f) { static const uint32 c[] { 0xffd6243c, 0xff0b9fd0, 0xffd8431f, 0xff2f63e0, 0xff8b8f99 }; return Colour (c[jlimit (0, 4, f)]); }
    inline Colour famC2 (int f) { static const uint32 c[] { 0xffb51e5e, 0xff2f63e0, 0xffc41f45, 0xff4b3fd6, 0xffb5b9c2 }; return Colour (c[jlimit (0, 4, f)]); }
    // a control's name as shown: the Lab's name made readable ("High_Pass_Filter" -> "HIGH PASS")
    inline String label (const std::string& c)
    {
        String s (c); s = s.replace ("_", " ").replace ("High Pass Filter", "High Pass").replace ("Low Pass Filter", "Low Pass").replace ("Frequency", "Freq")
                            .replace ("Sidechain Filters", "SC").replace ("Dynamic Filters", "Dyn").replace ("Detection", "Det").replace ("Transient Det", "Transient")
                            .replace ("High Freq Filter", "HF Filter").replace ("Peak Reduction", "Peak Red.");
        return s.toUpperCase();
    }
}

class MaxRackPlugin : public te::Plugin, private AsyncUpdater, private Timer
{
public:
    static constexpr int numSlots = 8;
    static const char* getPluginName() { return "Max Virtual Mix Rack"; }
    static const char* xmlTypeName;

    MaxRackPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        makeSlots();   // the eight slots exist from the start
        for (int i = 0; i < numSlots; ++i) makeParams (i);
        state.addListener (&slotListener);
        built = true;
    }
    ~MaxRackPlugin() override
    {
        stopTimer();
        notifyListenersOfDeletion();
        state.removeListener (&slotListener);
        cancelPendingUpdate();
        for (auto& s : live) delete s.exchange (nullptr);
        for (auto& s : incoming) delete s.exchange (nullptr);
        for (auto& s : retired) delete s.exchange (nullptr);
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "VMR"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    double getLatencySeconds() override                 { return (double) latencySamples.load() / jmax (1.0, sr); }

    // ---- the state (one child per slot) ----
    ValueTree slotTree (int i)
    {
        for (auto c : state) if (c.hasType ("SLOT") && (int) c.getProperty ("index", -1) == i) return c;
        return {};                      // (2026-12-26, dsp-2: while slots change places one is missing for a moment - it is never made here)
    }
    // the eight slots, each once (2026-12-26, dsp-2: a move used to leave an empty second slot in the state, behind the real one)
    void makeSlots()
    {
        bool seen[numSlots] {};
        for (int k = 0; k < state.getNumChildren();)
        {
            auto c = state.getChild (k); const int i = (int) c.getProperty ("index", -1);
            if (c.hasType ("SLOT") && (i < 0 || i >= numSlots || std::exchange (seen[i], true))) state.removeChild (k, nullptr); else ++k;
        }
        for (int i = 0; i < numSlots; ++i) if (! seen[i]) { ValueTree t ("SLOT"); t.setProperty ("index", i, nullptr); state.appendChild (t, nullptr); }
    }
    String moduleOf (int i)   { return slotTree (i).getProperty ("module", "").toString(); }
    bool powerOf (int i)      { return (bool) slotTree (i).getProperty ("power", true); }
    bool soloOf (int i)       { return (bool) slotTree (i).getProperty ("solo", false); }
    float outDbOf (int i)     { return (float) slotTree (i).getProperty ("outDb", 0.0f); }
    double knobOf (int i, const maxdsp::RackModule::Control& c)
    { return (double) slotTree (i).getProperty ("k_" + String (c.name), c.def); }
    String choiceOf (int i, const maxdsp::RackModule::Control& c)
    { return slotTree (i).getProperty ("c_" + String (c.name), String (c.defWord)).toString(); }

    void setModule (int i, const String& id)
    {
        auto t = slotTree (i); auto* um = getUndoManager();
        MaxUndo::begin (*this, id.isEmpty() ? "Rack Remove" : "Rack Module");
        if (id.isEmpty()) t.removeProperty ("solo", um);          // (2026-12-26, plugins-10: an empty slot's solo silenced the rest)
        // a new module starts at its own defaults (2026-12-26, c7-15: Power and OUT GAIN too; one changed for another keeps those)
        if (id.isEmpty() || moduleOf (i).isEmpty()) { t.removeProperty ("power", um); t.removeProperty ("outDb", um); }
        for (int p = t.getNumProperties(); --p >= 0;) { const auto n = t.getPropertyName (p).toString(); if (n.startsWith ("k_") || n.startsWith ("c_")) t.removeProperty (n, um); }
        t.setProperty ("module", id, um);
    }
    void clearAll()
    {
        MaxUndo::begin (*this, "Rack Clear"); auto* um = getUndoManager();
        for (int i = 0; i < numSlots; ++i) { auto t = slotTree (i); for (auto* k : { "solo", "power", "outDb" }) t.removeProperty (k, um); t.setProperty ("module", "", um); }     // (c7-15)
    }

    // ---- automation: a slot's own number stays with it when it is moved (so its automation goes along) ----
    int uidOf (int i)
    {
        auto t = slotTree (i); if (! t.isValid()) return -1;
        if (! t.hasProperty ("uid"))
        {
            StringArray used; for (auto c : state) if (c.hasType ("SLOT") && c.hasProperty ("uid")) used.add (c.getProperty ("uid").toString());
            int u = i; for (int k = 0; used.contains (String (u)); ++k) u = k;
            t.setProperty ("uid", u, nullptr);
        }
        return (int) t.getProperty ("uid");
    }
    struct SlotParam : public te::AutomatableParameter
    {
        SlotParam (MaxRackPlugin& r, int slot, const String& module, const maxdsp::RackModule::Control& ctl)
            : AutomatableParameter ("s" + String (r.uidOf (slot)) + "." + String (ctl.name), String (ctl.name), r,
                                    ctl.isSwitch ? NormalisableRange<float> (0.0f, (float) jmax (1, (int) ctl.words.size() - 1), 1.0f) : NormalisableRange<float> ((float) ctl.lo, (float) ctl.hi)),
              rack (r), uid (r.uidOf (slot)), mod (module), c (ctl) {}
        ~SlotParam() override { notifyListenersOfDeletion(); }
        int slot() const { for (int i = 0; i < numSlots; ++i) if (rack.uidOf (i) == uid) return i; return 0; }
        String getParameterName() const override
        {
            const auto* m = MaxRackInfo::find (mod);
            return String::charToString ((juce_wchar) ('A' + slot())) + " " + (m != nullptr ? String (m->name) : mod) + ": " + String (c.name).replace ("_", " ");
        }
        bool isDiscrete() const override { return c.isSwitch; }
        int getNumberOfStates() const override { return c.isSwitch ? (int) c.words.size() : 0; }
        float getValueForState (int i) const override { return (float) i; }
        int getStateForValue (float v) const override { return roundToInt (v); }
        float snapToState (float v) const override { return c.isSwitch ? std::round (v) : v; }
        bool hasLabels() const override { return c.isSwitch; }
        String getLabelForValue (float v) const override { return wordAt (v).replace ("_", " "); }
        StringArray getAllLabels() const override { StringArray a; if (c.isSwitch) for (auto& w : c.words) a.add (String (w).replace ("_", " ")); return a; }
        std::optional<float> getDefaultValue() const override { return c.isSwitch ? indexOf (c.defWord) : (float) c.def; }
        String valueToString (float v) override { return c.isSwitch ? getLabelForValue (v) : String (v, c.hi - c.lo >= 50 ? 0 : c.hi - c.lo >= 5 ? 1 : 2); }
        float stringToValue (const String& s) override
        {
            if (! c.isSwitch) return s.retainCharacters ("0123456789.-").getFloatValue();
            for (size_t k = 0; k < c.words.size(); ++k) if (String (c.words[k]).replace ("_", " ").equalsIgnoreCase (s.trim())) return (float) k;
            return getCurrentValue();
        }
        String wordAt (float v) const { return c.words.empty() ? String() : String (c.words[(size_t) jlimit (0, (int) c.words.size() - 1, roundToInt (v))]); }
        float indexOf (const String& w) const { for (size_t k = 0; k < c.words.size(); ++k) if (w == String (c.words[k])) return (float) k; return 0.0f; }
        // what the state says
        float stated() { const int i = slot(); return c.isSwitch ? indexOf (rack.choiceOf (i, c)) : (float) rack.knobOf (i, c); }
        void parameterChanged (float v, bool byAutomation) override
        {
            if (byAutomation) { moved = true; return; }       // (the audio thread: a render takes it at once, the timer otherwise)
            if (std::abs (stated() - v) < 1.0e-6f * (float) jmax (1.0, c.hi - c.lo)) return;
            write (v, rack.getUndoManager());
        }
        void write (float v, UndoManager* um)
        {
            auto t = rack.slotTree (slot()); if (t.getProperty ("module").toString() != mod) return;
            if (c.isSwitch) t.setProperty ("c_" + String (c.name), wordAt (v), um); else t.setProperty ("k_" + String (c.name), (double) v, um);
        }
        MaxRackPlugin& rack; const int uid; const String mod; const maxdsp::RackModule::Control c;
        std::atomic<bool> moved { false }; float rendered = std::numeric_limits<float>::quiet_NaN();
    };
    te::AutomatableParameter::Ptr paramOf (int i, const maxdsp::RackModule::Control& c) { return getAutomatableParameterByID ("s" + String (uidOf (i)) + "." + String (c.name)); }
    // the parameters of the module in slot i (message thread; the ones of the module that was there go)
    void makeParams (int i)
    {
        const String id = moduleOf (i), pre = "s" + String (uidOf (i)) + ".";
        bool same = false, any = false;
        for (auto* p : getAutomatableParameters()) if (p->paramID.startsWith (pre)) { any = true; if (auto* s = dynamic_cast<SlotParam*> (p)) same = s->mod == id; }
        if (any && same) { followState (i); return; }
        for (auto* p : getAutomatableParameters())
            if (p->paramID.startsWith (pre)) { te::AutomatableParameter::Ptr keep (p); removeActiveParameter (*p); deleteParameter (p); }
        {
            const ScopedLock sl (paramLock);
            slotParams[(size_t) i].clear();
            if (id.isNotEmpty())
                for (auto& c : maxdsp::RackModule::controlsOf (id.toStdString()))
                { auto* p = new SlotParam (*this, i, id, c); addAutomatableParameter (*p); slotParams[(size_t) i].add (p); }
        }
        followState (i);
        if (built && (any || id.isNotEmpty())) changed();
        if (id.isNotEmpty() && ! isTimerRunning()) startTimerHz (60);
    }
    // the parameters take the state's values (a move in the window, Undo, a preset)
    void followState (int i)
    {
        const String pre = "s" + String (uidOf (i)) + ".";
        for (auto* p : getAutomatableParameters())
            if (auto* s = dynamic_cast<SlotParam*> (p); s != nullptr && s->paramID.startsWith (pre) && ! s->moved.load())
                if (const float v = s->stated(); std::abs (v - s->getCurrentExplicitValue()) > 1.0e-6f * (float) jmax (1.0, s->c.hi - s->c.lo)) s->setParameter (v, dontSendNotification);
    }
    // automation that played: into the state (the window shows it) and into the sound
    void timerCallback() override
    {
        if (renderedAt.load() != 0 && Time::getMillisecondCounter() - renderedAt.load() < 250) return;      // (a render does this itself)
        const ScopedValueSetter<bool> svs (following, true);
        for (auto* p : getAutomatableParameters())
            if (auto* s = dynamic_cast<SlotParam*> (p)) if (s->moved.exchange (false)) s->write (s->getCurrentValue(), nullptr);
    }
    void takeAutomationNow()         // a render: exact at every block (its thread may wait and ask for memory)
    {
        renderedAt = jmax ((uint32) 1, Time::getMillisecondCounter());
        const ScopedLock sl (paramLock);
        for (int i = 0; i < numSlots; ++i)
            if (auto* m = live[i].load())
                for (auto* p : slotParams[(size_t) i])
                    if (auto* s = static_cast<SlotParam*> (p); s->isAutomationActive() && s->mod == String (m->name()))
                    {
                        s->moved = true;                                       // (the state follows after the render)
                        const ScopedLock cl (controlLock);
                        if (const float v = s->getCurrentValue(); s->rendered != v) { s->rendered = v; if (s->c.isSwitch) m->setChoice (s->c.name, s->wordAt (v).toStdString()); else m->setKnob (s->c.name, v); }
                    }
    }
    void setKnob (int i, const maxdsp::RackModule::Control& c, double v)
    { slotTree (i).setProperty ("k_" + String (c.name), jlimit (c.lo, c.hi, v), getUndoManager()); }
    void setChoice (int i, const maxdsp::RackModule::Control& c, const String& w)
    { slotTree (i).setProperty ("c_" + String (c.name), w, getUndoManager()); }
    // (user 2026-11-12 19:28) a slot dragged to another place: the slots between shift over by one, one undo step
    void moveSlotTo (int from, int to)
    {
        if (from == to || from < 0 || to < 0 || from >= numSlots || to >= numSlots) return;
        MaxUndo::begin (*this, "Rack Move Slot");
        std::vector<ValueTree> t; for (int k = 0; k < numSlots; ++k) t.push_back (slotTree (k));
        auto moved = t[(size_t) from]; t.erase (t.begin() + from); t.insert (t.begin() + to, moved);
        for (int k = 0; k < numSlots; ++k) if ((int) t[(size_t) k].getProperty ("index") != k) t[(size_t) k].setProperty ("index", k, getUndoManager());
    }
    void moveSlot (int from, int to)
    {
        if (from == to || from < 0 || to < 0 || from >= numSlots || to >= numSlots) return;
        MaxUndo::begin (*this, "Rack Move Slot");
        auto a = slotTree (from), b = slotTree (to);
        a.setProperty ("index", to, getUndoManager()); b.setProperty ("index", from, getUndoManager());
    }

    // ---- audio ----
    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        for (int i = 0; i < numSlots; ++i) rebuild (i);
        clearDry();
        for (auto* p : getAutomatableParameters()) if (auto* s = dynamic_cast<SlotParam*> (p)) s->rendered = std::numeric_limits<float>::quiet_NaN();
    }
    void deinitialise() override {}
    void reset() override { pendingReset = true; }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || rc.bufferNumSamples <= 0) return;
        ScopedNoDenormals noDenormals;
        auto& b = *rc.destBuffer;
        const int nch = jmin (2, b.getNumChannels()); if (nch <= 0) return;
        if (rc.isRendering) { handOver(); takeAutomationNow(); }
        processRange (b, rc.bufferStartSample, rc.bufferNumSamples, isEnabled());
    }
    // a module built on the message thread takes its slot here
    void handOver()
    {
        for (int i = 0; i < numSlots; ++i)
            if (clearSlot[i].exchange (false))                 // (2026-12-24) a removed module: a null hand-over alone was not seen and it played on
            { auto* old = live[i].exchange (nullptr); if (old != nullptr) if (auto* r = retired[i].exchange (old)) delete r; }
        for (int i = 0; i < numSlots; ++i)
            if (auto* inc = incoming[i].exchange (nullptr))
            { auto* old = live[i].exchange (inc); ran[i] = false; outFresh[i] = true; if (auto* r = retired[i].exchange (old)) delete r; }   // (the message thread deletes 'old' later; a second one now)
    }
    void processRange (AudioBuffer<float>& b, int start, int n, bool on)
    {
        const int nch = jmin (2, b.getNumChannels());
        handOver();
        if (pendingReset.exchange (false)) for (auto& s : live) if (auto* m = s.load()) m->reset();
        float inPk = 0; for (int c = 0; c < nch; ++c) inPk = jmax (inPk, b.getMagnitude (c, start, n));
        inPeak = jmax (inPeak.load(), inPk);
        if (on)
        {
            bool anySolo = false; for (int i = 0; i < numSlots; ++i) anySolo |= soloFlag[i].load() && live[i].load() != nullptr;    // (2026-12-26, plugins-10)
            dryRan = false;
            for (int i = 0; i < numSlots; ++i)
            {
                auto* m = live[i].load();
                const bool run = m != nullptr && powerFlag[i].load() && (! anySolo || soloFlag[i].load());
                float* p[2] = { b.getWritePointer (0, start), nch > 1 ? b.getWritePointer (1, start) : nullptr };
                slotGr[i] = 0.0f;
                if (run != ran[i])                 // (2026-12-26, plugins-38) switched on or off again: nothing of the old sound is left in it
                {
                    if (run && m != nullptr) m->reset();
                    else if (! run) for (auto& d : slotDelay[i]) std::fill (d.begin(), d.end(), 0.0f);
                    ran[i] = run;
                }
                if (run) { m->process (p, nch, n); slotGr[i] = m->grDb(); }
                // a slot that does not run still delays by its latency, so the chain stays in time
                else if (m != nullptr && m->latency() > 0) for (int c = 0; c < nch; ++c) delaySlot (i, c, p[c], n, m->latency());
                if (m != nullptr)
                {
                    // (app6-10: in a project from before the fix - no "maxVersion" - it keeps its OUT GAIN, as it was mixed)
                    const float g = run || offKeepsGain.load() ? Decibels::decibelsToGain (outDb[i].load()) : 1.0f;     // (2026-12-24: a slot that is off passes dry, its OUT GAIN too)
                    if (std::exchange (outFresh[i], false) && offKeepsGain.load()) outNow[i] = g;      // (app6-10: and starts at it, as it did)
                    const float from = std::exchange (outNow[i], g);           // (2026-12-26, plugins-39: it glides over the block)
                    if (std::abs (g - 1.0f) > 1e-6f || std::abs (from - 1.0f) > 1e-6f) for (int c = 0; c < nch; ++c) b.applyGainRamp (c, start, n, from, g);
                    // the slot's output level (rms of the block) for its face's meters
                    float ms = 0; for (int c = 0; c < nch; ++c) { const float r = b.getRMSLevel (c, start, n); ms = jmax (ms, r); }
                    slotLevel[i] = jmax (slotLevel[i].load(), ms);
                }
            }
        }
        else   // bypassed: the reported latency stays, so the dry signal waits for it
        {
            if (! dryRan) for (auto& d : dryDelay) std::fill (d.begin(), d.end(), 0.0f);
            dryRan = true; for (auto& r : ran) r = false;
        }
        if (! on)
            for (int c = 0; c < nch; ++c) delayDry (c, b.getWritePointer (c, start), n);
        float outPk = 0; for (int c = 0; c < nch; ++c) outPk = jmax (outPk, b.getMagnitude (c, start, n));
        outPeak = jmax (outPeak.load(), outPk);
    }
    // (the window preview hook: the same path without a host)
    void preview (AudioBuffer<float>& b, double rate)
    {
        handleUpdateNowIfNeeded();
        if (std::abs (rate - sr) > 0.5) { sr = rate; for (int i = 0; i < numSlots; ++i) rebuild (i); clearDry(); }

        for (int i = 0; i < b.getNumSamples(); i += 512) processRange (b, i, jmin (512, b.getNumSamples() - i), true);
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        state.copyPropertiesAndChildrenFrom (v, nullptr);
        makeSlots();
        for (int i = 0; i < numSlots; ++i) { rebuild (i); makeParams (i); }
    }

    std::unique_ptr<EditorComponent> createEditor() override;
    double getSampleRate() const { return sr; }
    int latencyNow() const { return latencySamples.load(); }
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<float> slotGr[numSlots] {};   // each slot's gain reduction (dynamics), for the faces' meters
    std::atomic<float> slotLevel[numSlots] {}; // each slot's output rms (the highest since the window last read it), for the faces' VU / LEDs

private:
    double sr = 48000.0;
    std::atomic<maxdsp::RackModule*> live[numSlots] {}, incoming[numSlots] {}, retired[numSlots] {};
    std::atomic<bool> clearSlot[numSlots] {};
    std::atomic<bool> powerFlag[numSlots], soloFlag[numSlots];
    std::atomic<float> outDb[numSlots];
    std::atomic<bool> pendingReset { false }, offKeepsGain { false };
    std::atomic<int> latencySamples { 0 };
    int slotLatency[numSlots] {};
    // the module built last for each slot (message thread): it is the one that plays or is about to, and nobody but a newer
    // build of its slot can put it away - knob moves go straight to it
    maxdsp::RackModule* newest[numSlots] {};
    CriticalSection controlLock, paramLock;                      // the controls' side of the modules / the lists below: message thread and a render's thread, never playback
    std::array<ReferenceCountedArray<te::AutomatableParameter>, numSlots> slotParams;
    std::atomic<uint32> renderedAt { 0 };
    bool ran[numSlots] {}, outFresh[numSlots] {}, dryRan = false; float outNow[numSlots] { 1, 1, 1, 1, 1, 1, 1, 1 };   // (audio thread)
    // delays for slots that do not run and for bypass
    std::vector<float> slotDelay[numSlots][2]; int slotDelayPos[numSlots][2] {};
    std::vector<float> dryDelay[2]; int dryPos[2] {};
    // (independent test 2026-11-12) room made once here, so the audio thread's resize never allocates
    struct DelayRoom { DelayRoom (std::vector<float> (&s)[numSlots][2], std::vector<float> (&d)[2])
        { for (auto& a : s) for (auto& v : a) v.reserve (1 << 16); for (auto& v : d) v.reserve (1 << 18); } };
    DelayRoom delayRoom { slotDelay, dryDelay };
    void delaySlot (int i, int c, float* x, int n, int L)
    {
        auto& d = slotDelay[i][c]; if ((int) d.size() != L) { d.assign ((size_t) L, 0.0f); slotDelayPos[i][c] = 0; }
        int& p = slotDelayPos[i][c];
        for (int k = 0; k < n; ++k) { const float o = d[(size_t) p]; d[(size_t) p] = x[k]; x[k] = o; p = (p + 1) % L; }
    }
    void clearDry() { for (auto& d : dryDelay) d.assign ((size_t) jmax (1, latencySamples.load()), 0.0f); dryPos[0] = dryPos[1] = 0; }
    void delayDry (int c, float* x, int n)
    {
        auto& d = dryDelay[c]; const int L = latencySamples.load();
        if (L <= 0) return;
        if ((int) d.size() != L) { d.assign ((size_t) L, 0.0f); dryPos[c] = 0; }
        int& p = dryPos[c];
        for (int k = 0; k < n; ++k) { const float o = d[(size_t) p]; d[(size_t) p] = x[k]; x[k] = o; p = (p + 1) % L; }
    }

    // a slot's module, built here (message thread) and handed to the audio thread
    void rebuild (int i)
    {
        const ScopedLock cl (controlLock);
        const String id = moduleOf (i);
        offKeepsGain = MaxState::version (state) == 0;
        powerFlag[i] = powerOf (i); soloFlag[i] = soloOf (i); outDb[i] = outDbOf (i);
        std::unique_ptr<maxdsp::RackModule> m;
        if (id.isNotEmpty())
        {
            m = std::make_unique<maxdsp::RackModule>();
            if (! m->create (id.toStdString(), sr, MaxState::version (state))) m.reset();
            else
            {
                m->hold (true);
                for (auto& c : maxdsp::RackModule::controlsOf (id.toStdString()))
                    if (c.isSwitch) m->setChoice (c.name, choiceOf (i, c).toStdString()); else m->setKnob (c.name, knobOf (i, c));
                m->hold (false);
            }
            if (m) m->reset();
        }
        slotLatency[i] = m ? m->latency() : 0;
        if (auto* r = retired[i].exchange (nullptr)) delete r;
        newest[i] = m.get();
        clearSlot[i] = m == nullptr;
        if (auto* old = incoming[i].exchange (m.release())) delete old;
        int total = 0; for (int k = 0; k < numSlots; ++k) total += slotLatency[k];
        if (total != latencySamples.load()) { latencySamples = total; triggerAsyncUpdate(); }
    }
    void handleAsyncUpdate() override
    {
        if (std::exchange (moving, false))                         // the slots moved: each one's parameters by its number
        {
            { const ScopedLock sl (paramLock); for (auto& a : slotParams) a.clear(); }
            for (int i = 0; i < numSlots; ++i)
            {
                rebuild (i);
                const String pre = "s" + String (uidOf (i)) + "."; const ScopedLock sl (paramLock);
                for (auto* p : getAutomatableParameters()) if (p->paramID.startsWith (pre)) slotParams[(size_t) i].add (p);
            }
            changed();
        }
        if (std::exchange (latencyTold, latencySamples.load()) != latencySamples.load()) edit.restartPlayback();   // the engine picks up the new latency
    }
    int latencyTold = 0;

    // (te::Plugin is itself a ValueTree listener: the slots' changes come through this small one)
    struct SlotListener : ValueTree::Listener
    {
        MaxRackPlugin& o; explicit SlotListener (MaxRackPlugin& p) : o (p) {}
        void valueTreePropertyChanged (ValueTree& t, const Identifier& p) override { o.slotChanged (t, p); }
    } slotListener { *this };
    void slotChanged (ValueTree& t, const Identifier& p)
    {
        if (t == state && p.toString() == "maxVersion") { for (int k = 0; k < numSlots; ++k) rebuild (k); return; }
        if (! t.hasType ("SLOT")) return;
        const int i = (int) t.getProperty ("index", -1); if (i < 0 || i >= numSlots) return;
        const String n = p.toString();
        // (independent test 2026-11-12) only the slot that changed is built again; the others keep their state
        if (n == "module") { rebuild (i); makeParams (i); return; }
        if (n == "index") { moving = true; triggerAsyncUpdate(); return; }   // (dsp-2: built again once, when all have their places) a move swaps two slots' indices one after the other
        if (n == "power") { powerFlag[i] = powerOf (i); return; }
        if (n == "solo") { soloFlag[i] = soloOf (i); return; }
        if (n == "outDb") { outDb[i] = outDbOf (i); return; }
        if (n.startsWith ("k_") || n.startsWith ("c_"))
        {
            // (a property that was removed - an Undo back to "never touched"; 2026-12-24 - reads as the control's default)
            const String name = n.substring (2);
            for (auto& k : maxdsp::RackModule::controlsOf (moduleOf (i).toStdString()))
                if (name == String (k.name))
                {
                    { const ScopedLock cl (controlLock); if (auto* m = newest[i]) { if (k.isSwitch) m->setChoice (k.name, choiceOf (i, k).toStdString()); else m->setKnob (k.name, knobOf (i, k)); } }
                    if (auto pp = paramOf (i, k)) if (auto* s = dynamic_cast<SlotParam*> (pp.get()); s != nullptr && ! following)
                        if (const float v = s->stated(); std::abs (v - s->getCurrentExplicitValue()) > 1.0e-6f * (float) jmax (1.0, k.hi - k.lo)) s->setParameter (v, dontSendNotification);
                    break;
                }
        }
    }
    bool moving = false, following = false, built = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxRackPlugin)
};

inline const char* MaxRackPlugin::xmlTypeName = "MaxVirtualMixRack";

//==============================================================================
// The window (design/max_rack.html v7, approved 2026-11-11; colours Graphite Serious, approved 2026-11-12 09:19): toolbar (logo, chain name, undo / redo,
// A / B, power), the module browser on the left (families, our names; click puts the module into the chosen slot,
// drag drops it onto a slot), five 190 px slots in view of eight (the tabs at the bottom scroll and pick), each slot:
// header (power, solo, its module, letter, remove), the module's face (its controls with a sound in this build: pearl
// knobs in the family's two-tone rings, switches as pills; dark night glass or frosted, per module), OUT GAIN.
// Knobs: drag up / down (shift: fine), wheel, double-click = default.
class MaxRackEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxRackEditor (MaxRackPlugin& p) : plugin (p) { setSize (1200, 870); startTimerHz (30); }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    // ---- geometry ----
    static constexpr float slotW = 190.0f, slotStep = 194.0f;
    Rectangle<float> slotsArea() const   { return { 222, 94, 966, 690 }; }
    Rectangle<float> slotRect (int i) const { return { slotsArea().getX() + (i - first) * slotStep, slotsArea().getY(), slotW, 690 }; }
    bool visible (int i) const           { return i >= first && i < first + 5; }
    int slotAt (Point<float> p) const     // the slot (or its letter tab) under p; -1: none
    {
        for (int i = 0; i < 8; ++i) if (tabR (i).contains (p)) return i;
        for (int i = first; i < first + 5; ++i) if (slotRect (i).contains (p)) return i;
        return -1;
    }
    Rectangle<float> headR (int i) const { return slotRect (i).withHeight (28); }
    Rectangle<float> faceR (int i) const { return { slotRect (i).getX(), slotRect (i).getY() + 32, slotW, 570 }; }
    Rectangle<float> ogR (int i) const   { return { slotRect (i).getX(), slotRect (i).getY() + 608, slotW, 36 }; }
    Rectangle<float> tabR (int i) const  { const float w = (966 - 7 * 4) / 8.0f; return { 222 + i * (w + 4), 802, w, 26 }; }
    // (user 2026-11-12 19:26) each row carries the module's own face picture; the list scrolls (all modules reachable)
    static constexpr int listRows = 8;
    Rectangle<float> listR (int k) const { return { 18, 160.0f + k * 80.0f, 184, 76 }; }
    int listTop() const { return jlimit (0, jmax (0, (int) shown().size() - listRows), listFirst); }
    Rectangle<float> famR (int f) const  { return { 18.0f + (f % 3) * 62.0f, 102.0f + (f / 3) * 24.0f, 58, 20 }; }

    void paint (Graphics& g) override
    {
        using namespace MaxRackInfo;
        // window: graphite night
        { ColourGradient bg (Colour (0xff1b1c1f), 720, 1044, Colour (0xff070708), 720, -300, true); bg.addColour (0.45, Colour (0xff0f1012)); g.setGradientFill (bg); g.fillAll(); }
        const Colour panel (0xd9121316), line (0xff26282d), dim (0xff6b6f7a), txt (0xffdcdee4);
        // toolbar
        g.setColour (panel); g.fillRect (0, 0, getWidth(), 52); g.setColour (line); g.fillRect (0, 52, getWidth(), 1);
        g.setColour (Colour (0xfff0f1f4)); g.setFont (MaxHW::font (10.5f, false, 0.2f)); g.drawText ("MAX", Rectangle<float> (14, 10, 196, 16), Justification::centredLeft);
        g.setFont (MaxHW::font (10.5f, true, 0.2f)); g.drawText ("VIRTUAL MIX RACK", Rectangle<float> (14, 25, 196, 16), Justification::centredLeft);
        box (g, chainR, line); g.setColour (dim); g.setFont (MaxHW::font (8.0f, true, 0.15f)); g.drawText ("CHAIN", chainR.reduced (10, 4).withHeight (10), Justification::topLeft);
        g.setColour (Colour (0xfff0f1f4)); g.setFont (FontOptions (12.5f)); g.drawText (MaxPresets::shown (plugin, "Manual"), chainR.reduced (10, 4).withTrimmedTop (10).withTrimmedRight (16), Justification::bottomLeft);
        g.setColour (dim); g.drawText (MaxHW::u8 ("\xe2\x96\xbe"), chainR.reduced (10, 0), Justification::centredRight);
        icon (g, undoR, MaxHW::u8 ("\xe2\x86\xb6"), false, MaxUndo::isMine (plugin, false)); icon (g, redoR, MaxHW::u8 ("\xe2\x86\xb7"), false, MaxUndo::isMine (plugin, true));
        const bool slotB = (int) plugin.state.getProperty ("rackAB", 0) == 1;
        icon (g, aR, "A", ! slotB); icon (g, bR, "B", slotB); icon (g, clearR, MaxHW::u8 ("\xe2\x8c\xab"), false);
        { // power
            const bool on = plugin.isEnabled();
            if (on) { ColourGradient pg (Colour (0xff0b9fd0), powerR.getX(), 0, Colour (0xff2f63e0), powerR.getRight(), 0, false); g.setGradientFill (pg); }
            else g.setColour (Colour (0xff26282d));
            g.fillRoundedRectangle (powerR, 12);
            g.setColour (Colours::white); g.fillEllipse (Rectangle<float> (18, 18).withCentre ({ on ? powerR.getRight() - 12 : powerR.getX() + 12, powerR.getCentreY() }));
        }
        g.setColour (dim); g.setFont (MaxHW::font (8.0f, true, 0.25f));
        g.drawText ("LATENCY " + String (plugin.latencyNow()) + " SMP", Rectangle<float> (760, 14, 160, 24), Justification::centredRight);

        // the browser
        g.setColour (panel); g.fillRoundedRectangle (side, 12); g.setColour (line); g.drawRoundedRectangle (side, 12, 1);
        g.setColour (Colour (0x55000000)); g.fillRoundedRectangle (Rectangle<float> (18, 68, 186, 26), 9);
        g.setColour (Colour (0x332f63e0)); g.fillRoundedRectangle (Rectangle<float> (21, 71, 180, 20), 7);
        g.setColour (Colours::white); g.setFont (MaxHW::font (10.0f, true, 0.1f)); g.drawText ("MODULES", Rectangle<float> (21, 71, 180, 20), Justification::centred);
        static const char* famNames[] { "DYN", "EQ", "COLOUR", "CONSOLE", "UTILITY", "ALL" };
        for (int f = 0; f < 6; ++f)
        {
            const auto r = famR (f); const bool on = filter == (f == 5 ? -1 : f); const Colour c = famC1 (f == 5 ? 4 : f);
            g.setColour (on ? c.withAlpha (0.28f) : Colours::transparentBlack); g.fillRoundedRectangle (r, 7);
            g.setColour (on ? c : line); g.drawRoundedRectangle (r, 7, 1);
            g.setColour (on ? Colours::white : Colour (0xff7d818b)); g.setFont (MaxHW::font (8.5f, true, 0.1f)); g.drawText (famNames[f], r, Justification::centred);
        }
        const auto list = shown(); const int top = listTop();
        for (int k = 0; k < listRows && top + k < (int) list.size(); ++k)
        {
            const auto& m = *list[(size_t) (top + k)]; const auto r = listR (k); const Colour c = famC1 (m.family);
            if (r.contains (mousePos)) { g.setColour (Colour (0x142f63e0)); g.fillRoundedRectangle (r, 9); g.setColour (Colour (0xff33363d)); g.drawRoundedRectangle (r, 9, 1); }
            const auto th = Rectangle<float> (r.getX() + 6, r.getY() + 3, 70.0f * 214.0f / 570.0f, 70);
            const auto pic = moduleThumb (m.id);
            if (pic.isValid())
            {
                { Path sh; sh.addRoundedRectangle (th, 2); DropShadow (Colours::black.withAlpha (0.55f), 5, { 0, 2 }).drawForPath (g, sh); }
                g.drawImage (pic, th, RectanglePlacement::stretchToFit);
                g.setColour (Colours::black.withAlpha (0.6f)); g.drawRoundedRectangle (th, 2, 0.8f);
            }
            else
            {
                g.setColour (m.light ? Colour (0xffdfe3ef) : Colour (0xff10131a)); g.fillRoundedRectangle (th, 3);
                g.setColour (c); g.fillRect (th.withHeight (2));
            }
            const auto tx = r.withTrimmedLeft (th.getRight() - r.getX() + 10);
            g.setColour (Colour (0xfff0f1f4)); g.setFont (FontOptions (11.0f, Font::bold)); g.drawText (m.name, tx.withHeight (24).translated (0, 16), Justification::centredLeft, true);
            g.setColour (c); g.setFont (MaxHW::font (8.0f, true, 0.15f)); g.drawText (familyName (m.family), tx.withTrimmedTop (38).withHeight (14), Justification::centredLeft);
        }
        if ((int) list.size() > listRows)   // the list's scroll bar
        {
            const float y0 = 160, h = listRows * 80.0f - 4, frac = (float) listRows / (float) list.size();
            g.setColour (Colour (0x14a0afeb)); g.fillRoundedRectangle (Rectangle<float> (204, y0, 4, h), 2);
            g.setColour (Colour (0x4da0afeb)); g.fillRoundedRectangle (Rectangle<float> (204, y0 + h * (float) top / (float) list.size(), 4, h * frac), 2);
        }
        g.setColour (dim); g.setFont (FontOptions (9.5f));
        g.drawText ("Click: into slot " + String::charToString ((juce_wchar) ('A' + selected)) + "   Drag: onto any slot", Rectangle<float> (18, 818, 186, 30), Justification::centred);

        // the slots
        { Graphics::ScopedSaveState ss (g); g.reduceClipRegion (slotsArea().toNearestInt()); for (int i = first; i < first + 5 && i < MaxRackPlugin::numSlots; ++i) paintSlot (g, i); }
        // scroll bar and slot tabs
        g.setColour (Colour (0x14a0afeb)); g.fillRoundedRectangle (Rectangle<float> (222, 790, 966, 6), 3);
        g.setColour (Colour (0x4da0afeb)); g.fillRoundedRectangle (Rectangle<float> (222 + 966.0f * first / 8.0f, 790, 966 * 5.0f / 8.0f, 6), 3);
        for (int i = 0; i < MaxRackPlugin::numSlots; ++i)
        {
            const auto r = tabR (i); const auto* m = find (plugin.moduleOf (i)); const Colour c = m ? famC1 (m->family) : Colour (0xff4a4d55);
            g.setColour (panel); g.fillRoundedRectangle (r, 7);
            g.setColour (i == selected ? c : (visible (i) ? Colour (0xff3a3d45) : line)); g.drawRoundedRectangle (r, 7, i == selected ? 1.5f : 1.0f);
            g.setFont (FontOptions (9.0f, Font::bold)); g.setColour (c); g.drawText (String::charToString ((juce_wchar) ('A' + i)), r.withWidth (22).translated (6, 0), Justification::centred);
            g.setFont (FontOptions (9.0f)); g.setColour (m ? (visible (i) ? txt : Colour (0xff7d818b)) : Colour (0xff4a4d55));
            g.drawText (m ? m->name : "+", r.withTrimmedLeft (26), Justification::centredLeft, true);
        }
        // IN / OUT meters
        g.setColour (dim); g.setFont (MaxHW::font (9.0f, true, 0.15f));
        g.drawText ("IN", Rectangle<float> (900, 836, 20, 26), Justification::centredLeft); g.drawText ("OUT", Rectangle<float> (1040, 836, 30, 26), Justification::centredLeft);
        meter (g, { 922, 845, 110, 8 }, inShown); meter (g, { 1070, 845, 110, 8 }, outShown);
        // a slot being moved: where it lands, and its name at the mouse
        if (slotDrag >= 0 && dragging)
        {
            const auto* sm = find (plugin.moduleOf (slotDrag)); const Colour sc = sm ? famC1 (sm->family) : Colour (0xff6b6f7a);
            if (slotDragOver >= 0 && slotDragOver != slotDrag)
            {
                const Colour mk (0xff3d8bff);
                if (visible (slotDragOver))
                {
                    const auto r = slotRect (slotDragOver); const bool left = slotDragOver < slotDrag;
                    g.setColour (mk.withAlpha (0.10f)); g.fillRoundedRectangle (r, 12);
                    g.setColour (mk); g.fillRoundedRectangle (Rectangle<float> (4, r.getHeight()).withCentre ({ left ? r.getX() - 6 : r.getRight() + 6, r.getCentreY() }), 2);
                }
                g.setColour (mk); g.drawRoundedRectangle (tabR (slotDragOver), 7, 2);
            }
            const String nm = String::charToString ((juce_wchar) ('A' + slotDrag)) + "  " + (sm ? String (sm->name) : String ("empty"));
            const auto gr = Rectangle<float> (150, 24).withCentre (mousePos.translated (0, -16));
            g.setColour (Colour (0xe6141518)); g.fillRoundedRectangle (gr, 7); g.setColour (sc); g.drawRoundedRectangle (gr, 7, 1.2f);
            g.setColour (Colours::white); g.setFont (FontOptions (11.0f, Font::bold)); g.drawText (nm, gr, Justification::centred, true);
        }
        // a module being dragged
        if (knobDrag.on || sliderDrag != nullptr)                      // the value while it is moved (2026-12-26, plugins-41)
        {
            const int s = knobDrag.on ? knobDrag.slot : sliderSlot; const auto c = knobDrag.on ? std::optional<maxdsp::RackModule::Control> (knobDrag.c) : ctlOf (s, sliderDrag->control);
            if (c) MaxLook::bubble (g, { jlimit (60.0f, (float) getWidth() - 60.0f, mousePos.x), jmax (66.0f, mousePos.y - 30.0f) }, label (c->name) + "  " + (c->isSwitch ? pillText (*c, plugin.choiceOf (s, *c).toStdString()) : valueText (*c, plugin.knobOf (s, *c))), 1.0f);
        }
        if (dragMod != nullptr && dragging) { g.setColour (famC1 (dragMod->family).withAlpha (0.85f)); g.setFont (FontOptions (11.0f, Font::bold)); g.drawText (dragMod->name, Rectangle<float> (140, 22).withCentre (mousePos), Justification::centred); }
    }

    void paintSlot (Graphics& g, int i)
    {
        using namespace MaxRackInfo;
        const auto* m = find (plugin.moduleOf (i));
        const Colour c1 = m ? famC1 (m->family) : Colour (0xff4a4d55), c2 = m ? famC2 (m->family) : Colour (0xff4a4d55), line (0xff26282d);
        const auto h = headR (i);
        // header: power, solo, module, letter, remove
        auto sq = [&] (Rectangle<float> r, const String& t, bool on)
        {
            g.setColour (on ? c1.withAlpha (0.35f) : Colours::transparentBlack); g.fillRoundedRectangle (r, 6);
            g.setColour (on ? c1 : line); g.drawRoundedRectangle (r, 6, 1);
            g.setColour (on ? Colours::white : Colour (0xff6b6f7a)); g.setFont (FontOptions (9.0f, Font::bold)); g.drawText (t, r, Justification::centred);
        };
        sq (pwrR (i), MaxHW::u8 ("\xe2\x8f\xbb"), m != nullptr && plugin.powerOf (i)); sq (soloR (i), "S", plugin.soloOf (i));
        { const auto r = modR (i); g.setColour (Colour (0x99050506)); g.fillRoundedRectangle (r, 6); g.setColour (line); g.drawRoundedRectangle (r, 6, 1);
          g.setColour (m ? Colour (0xffc3c6cf) : Colour (0xff6b6f7a)); g.setFont (FontOptions (9.5f)); g.drawText (m ? m->name : "empty", r.reduced (6, 0), Justification::centredLeft, true); }
        { const auto r = letterR (i); g.setColour (c1); g.fillRoundedRectangle (r, 6); g.setColour (Colours::white); g.setFont (FontOptions (10.0f, Font::bold)); g.drawText (String::charToString ((juce_wchar) ('A' + i)), r, Justification::centred); }
        sq (removeR (i), MaxHW::u8 ("\xe2\x9c\x95"), false);
        // face
        const auto f = faceR (i);
        if (m == nullptr)
        {
            g.setColour (Colour (0x660e0f11)); g.fillRoundedRectangle (f, 12);
            g.setColour (i == selected ? Colour (0xff2f63e0) : line); { Path p; p.addRoundedRectangle (f.reduced (0.5f), 12); PathStrokeType st (1.0f); float dash[] { 5, 4 }; Path d; st.createDashedStroke (d, p, dash, 2); g.fillPath (d); }
            g.setColour (Colour (0xff6b6f7a)); g.setFont (FontOptions (11.0f)); g.drawText ("Drop a module here", f, Justification::centred);
            return;
        }
        if (const auto* fc = MaxRackFaces::find (m->id))
        {
            paintMeasuredFace (g, i, *fc, f);
            if (i == selected) { g.setColour (c1.withAlpha (0.5f)); g.drawRoundedRectangle (faceFrame (i).expanded (1.5f), 7, 1.2f); }
        }
        else
        {
        if (m->light)
        {
            ColourGradient bg (Colour (0xffe3e5ea), f.getCentreX(), f.getY(), Colour (0xffc9ccd4), f.getCentreX(), f.getBottom(), false); g.setGradientFill (bg); g.fillRoundedRectangle (f, 12);
        }
        else
        {
            ColourGradient bg (Colour (0xff141518).interpolatedWith (c1, 0.18f), f.getCentreX(), f.getY(), Colour (0xff08090a), f.getCentreX(), f.getBottom(), false);
            bg.addColour (0.55, Colour (0xff0e0f11)); g.setGradientFill (bg); g.fillRoundedRectangle (f, 12);
            g.setColour (c1.withAlpha (0.35f).interpolatedWith (line, 0.5f)); g.drawRoundedRectangle (f, 12, 1);
        }
        { ColourGradient tg (c1, f.getX(), 0, c2, f.getRight(), 0, false); g.setGradientFill (tg); g.fillRoundedRectangle (f.withHeight (3), 1.5f); }
        if (i == selected) { g.setColour (c1.withAlpha (0.5f)); g.drawRoundedRectangle (f.expanded (1.5f), 13, 1.2f); }
        const Colour ink = m->light ? Colour (0xff4b5170) : Colour (0xffdcdee4), sub = m->light ? Colour (0xff7d84a3) : Colour (0xff8c909a);
        if (m->family == 0) paintGrMeter (g, grMeterR (i), grShown[i], c1, c2);   // (generic faces only)
        for (auto& it : layout (i))
        {
            if (! it.c.isSwitch) paintKnob (g, it.r, it.c, plugin.knobOf (i, it.c), c1, c2, ink, sub, m->light);
            else paintPills (g, it.r, it.c, plugin.choiceOf (i, it.c), c1, sub, m->light);
        }
        const String title = String (m->name).toUpperCase();
        g.setColour (ink); g.setFont (MaxHW::font (title.length() > 12 ? 10.5f : 12.5f, false, title.length() > 12 ? 0.18f : 0.35f));
        g.drawText (title, Rectangle<float> (f.getX() + 4, f.getBottom() - 34, slotW - 8, 16), Justification::centred, true);
        g.setColour (c1); g.setFont (MaxHW::font (7.5f, true, 0.35f)); g.drawText (familyName (m->family), Rectangle<float> (f.getX(), f.getBottom() - 18, slotW, 10), Justification::centred);
        }
        // out gain
        const auto o = ogR (i);
        g.setColour (Colour (0xd9121316)); g.fillRoundedRectangle (o, 9); g.setColour (line); g.drawRoundedRectangle (o, 9, 1);
        g.setColour (Colour (0xff6b6f7a)); g.setFont (MaxHW::font (7.5f, true, 0.2f)); g.drawText ("OUT GAIN", o.withWidth (54).translated (10, 0), Justification::centredLeft);
        const auto tr = ogTrack (i); const float db = plugin.outDbOf (i), fr = (db + 24.0f) / 48.0f;
        g.setColour (Colour (0x24a0afeb)); g.fillRoundedRectangle (tr.withSizeKeepingCentre (tr.getWidth(), 4), 2);
        g.setColour (Colour (0x59a0afeb)); g.fillRect (Rectangle<float> (1, 10).withCentre (tr.getCentre()));
        const Point<float> th (tr.getX() + tr.getWidth() * fr, tr.getCentreY());
        g.setColour (c1.withAlpha (0.4f)); g.fillEllipse (Rectangle<float> (18, 18).withCentre (th));
        g.setColour (Colour (0xffeef1f9)); g.fillEllipse (Rectangle<float> (13, 13).withCentre (th));
        g.setColour (Colour (0xffdcdee4)); g.setFont (FontOptions (9.5f)); g.drawText (String (db, 1) + "dB", o.withTrimmedLeft (o.getWidth() - 50).withTrimmedRight (8), Justification::centredRight);
    }

    // ---- the measured faces (306): the face picture scaled into the slot (214 x 570 -> 190 wide), the moving parts on it ----
    AffineTransform faceXf (int i) const
    {
        const auto f = faceR (i); const float sc = slotW / 214.0f;
        return AffineTransform::scale (sc).translated (f.getX(), f.getY() + (570.0f - 570.0f * sc) * 0.5f);
    }
    Rectangle<float> faceFrame (int i) const { return Rectangle<float> (0, 0, 214, 570).transformedBy (faceXf (i)); }
    Point<float> toFace (int i, Point<float> p) const { return p.transformedBy (faceXf (i).inverted()); }
    std::optional<maxdsp::RackModule::Control> ctlOf (int i, const char* name) const
    {
        if (name == nullptr || *name == 0) return {};
        for (auto& c : maxdsp::RackModule::controlsOf (plugin.moduleOf (i).toStdString())) if (c.name == name) return c;
        return {};
    }
    float knobAngle (int i, const MaxRackFaces::Item& it) const
    {
        const auto c = ctlOf (i, it.control);
        if (! c) return it.kind == MaxRackFaces::Kind::selector && ! it.stops.empty() ? it.stops[0].angle : it.a0;   // no sound in this build: drawn at its picture's place
        if (it.kind == MaxRackFaces::Kind::selector)
        {
            const String w = plugin.choiceOf (i, *c);
            for (auto& st : it.stops) if (w == st.word) return st.angle;
            return it.stops.empty() ? 0.0f : it.stops[0].angle;
        }
        const double v = plugin.knobOf (i, *c);
        if (! it.stops.empty()) return angleOfValue (it, v);   // a printed scale that is not even (frequency knobs)
        return it.a0 + (it.a1 - it.a0) * (float) jlimit (0.0, 1.0, (v - c->lo) / jmax (1e-9, c->hi - c->lo));
    }
    // a numeric knob with a value -> angle map (its printed scale): piecewise between the printed values
    static float angleOfValue (const MaxRackFaces::Item& it, double v)
    {
        const auto& st = it.stops; const double v0 = std::atof (st.front().word);
        if (v <= v0) return st.front().angle;
        for (size_t k = 1; k < st.size(); ++k)
        {
            const double a = std::atof (st[k - 1].word), b = std::atof (st[k].word);
            if (v <= b) return st[k - 1].angle + (st[k].angle - st[k - 1].angle) * (float) ((v - a) / jmax (1e-9, b - a));
        }
        return st.back().angle;
    }
    static double valueOfAngle (const MaxRackFaces::Item& it, float ang)
    {
        const auto& st = it.stops;
        if (ang <= st.front().angle) return std::atof (st.front().word);
        for (size_t k = 1; k < st.size(); ++k)
            if (ang <= st[k].angle)
            {
                const double a = std::atof (st[k - 1].word), b = std::atof (st[k].word);
                return a + (b - a) * (ang - st[k - 1].angle) / jmax (1e-6f, st[k].angle - st[k - 1].angle);
            }
        return std::atof (st.back().word);
    }
    void paintMeasuredFace (Graphics& g, int i, const MaxRackFaces::Face& fc, Rectangle<float>)
    {
        using namespace MaxRackFaces;
        Graphics::ScopedSaveState ss (g);
        g.addTransform (faceXf (i));
        const auto img = picture (fc);
        if (img.isValid()) g.drawImage (img, Rectangle<float> (0, 0, 214, 570), RectanglePlacement::stretchToFit);
        else { g.setColour (Colour (0xff1c1d1f)); g.fillRoundedRectangle (0, 0, 214, 570, 6); }
        const float lvl = levelShown[i], vu = lvl > 1e-6f ? 20.0f * std::log10 (lvl) + 18.0f : -60.0f;   // 0 VU = -18 dBFS rms
        int keyIdx = 0;
        for (auto& it : fc.items)
        {
            switch (it.kind)
            {
                case Kind::knob: case Kind::selector:
                    if (*it.control != 0) drawKnob (g, { it.x, it.y }, it.r, capColour (it), it.style == 0, knobAngle (i, it));   // (2026-12-26, plugins-38: none where there is no control)
                    break;
                case Kind::vu:
                {
                    const float a = degreesToRadians (it.n == 1 ? 46.0f - 110.0f * jlimit (0.0f, 1.0f, std::sqrt (grShown[i] / 20.0f)) : vuAngle (it, vu));
                    g.setColour (Colour (0xff141010)); g.drawLine (it.px, it.py, it.px + it.L * std::sin (a), it.py - it.L * std::cos (a), 1.1f);
                    Path cap1; cap1.addCentredArc (it.px, it.y + it.h, 10, 7, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true); cap1.closeSubPath();
                    g.setColour (Colour (0xff2b2620)); g.fillPath (cap1);
                    Path cap2; cap2.addCentredArc (it.px, it.y + it.h, 7, 4.5f, 0, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true); cap2.closeSubPath();
                    g.setColour (Colour (0xffcfc4ad)); g.fillPath (cap2);
                    break;
                }
                case Kind::grLeds:
                {
                    static const float marks[] { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 17, 20, 23, 26 };
                    for (int k = 0; k < it.n && k < 16; ++k)
                    {
                        if (grShown[i] < marks[k] - 0.5f) continue;
                        const Colour c = k < 8 ? Colour (0xff3cc76a) : (k < 12 ? Colour (0xffe3a41c) : Colour (0xffd6243c));
                        const Point<float> pc (it.x, it.y + k * it.step);
                        g.setColour (c.withAlpha (0.35f)); g.fillEllipse (Rectangle<float> (9, 9).withCentre (pc));
                        g.setColour (c); g.fillEllipse (Rectangle<float> (5.2f, 5.2f).withCentre (pc));
                    }
                    break;
                }
                case Kind::ratio:
                {
                    const auto c = ctlOf (i, it.control); const String w = c ? plugin.choiceOf (i, *c) : String();
                    for (auto& st : it.stops)
                        if (w == st.word)
                        {
                            const Point<float> pc (it.x + st.angle * it.step, it.y);
                            g.setColour (Colour (0x66ff3b3b)); g.fillEllipse (Rectangle<float> (10, 10).withCentre (pc));
                            g.setColour (Colour (0xffff3b3b)); g.fillEllipse (Rectangle<float> (5.2f, 5.2f).withCentre (pc));
                        }
                    break;
                }
                case Kind::key:
                {
                    const auto c = ctlOf (i, it.control);
                    const bool on = c && plugin.choiceOf (i, *c) == String (it.word);
                    if (on && it.lx <= 0) { g.setColour (Colours::white.withAlpha (0.28f)); g.fillRoundedRectangle (keyRect (it), 2); g.setColour (Colour (0xff3d8bff)); g.drawRoundedRectangle (keyRect (it), 2, 1.2f); }
                    else if (on)
                    {
                        static const uint32 lit[] { 0xff3cc76a, 0xffe3a41c, 0xffff3b3b };
                        const Colour lc (lit[keyIdx % 3]); const Point<float> pc (it.lx, it.ly);
                        g.setColour (lc.withAlpha (0.4f)); g.fillEllipse (Rectangle<float> (9, 9).withCentre (pc));
                        g.setColour (lc); g.fillEllipse (Rectangle<float> (4.4f, 4.4f).withCentre (pc));
                        g.setColour (Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (keyRect (it), 3);   // the key sits in
                    }
                    ++keyIdx; break;
                }
                case Kind::grNeedle:
                {
                    const float a = degreesToRadians (it.a0 + (it.a1 - it.a0) * jlimit (0.0f, 1.0f, std::sqrt (grShown[i] / 20.0f)));
                    g.setColour (Colour (0xff141414)); g.drawLine (it.px, it.py, it.px + it.L * std::sin (a), it.py - it.L * std::cos (a), 1.4f);
                    break;
                }
                case Kind::readout:
                {
                    const auto c = ctlOf (i, it.control); if (! c) break;
                    g.setColour (Colour (0xff55585c)); g.setFont (FontOptions (9.0f, Font::bold));
                    if (c->isSwitch)   // a word: the mic's name on its body / band, the phase readout's 0 / 180
                    {
                        String w = plugin.choiceOf (i, *c);
                        if (String (it.control) == "Phase_Reverse") w = w == "On" ? "180" : "0";
                        else { w = w.replace ("_", " "); g.setColour (Colour (0xff3a3c40)); g.setFont (FontOptions (w.length() > 7 ? 6.6f : 7.6f, Font::bold)); }
                        g.drawText (w, Rectangle<float> (70, 12).withCentre ({ it.x, it.y - 3 }), Justification::centred);
                    }
                    else g.drawText (String (std::abs (roundToInt (plugin.knobOf (i, *c)))), Rectangle<float> (24, 12).withCentre ({ it.x, it.y - 3 }), Justification::centred);
                    break;
                }
                case Kind::valKey:
                {
                    const auto c = ctlOf (i, it.control); if (! c) break;
                    const bool on = (c->isSwitch ? plugin.choiceOf (i, *c) == String (it.word) : std::abs (plugin.knobOf (i, *c) - std::atof (it.word)) < 1e-3)
                                    && ! (c->name == "Ratio" && compressionOff (i));
                    if (on)
                    {
                        g.setColour (Colour (0xff3d8bff)); g.setFont (FontOptions (10.0f, Font::bold));
                        g.drawText (String (it.word).fromLastOccurrenceOf ("_", false, false), keyRect (it), Justification::centred);
                        g.setColour (Colour (0x223d8bff)); g.fillRoundedRectangle (keyRect (it), 2);
                    }
                    break;
                }
                case Kind::fader:
                {
                    const auto c = ctlOf (i, it.control); if (! c) break;
                    const float f = (float) jlimit (0.0, 1.0, (plugin.knobOf (i, *c) - c->lo) / jmax (1e-9, c->hi - c->lo)), y = it.y + it.h - f * it.h;
                    g.setColour (Colour (0xffdcdcdc)); g.fillRoundedRectangle (it.x - 10, y - 20, 20, 40, 2); g.setColour (Colour (0xff555555)); g.drawRoundedRectangle (it.x - 10, y - 20, 20, 40, 2, 1);
                    g.setColour (Colour (0xff888888)); for (float d : { -12.0f, -4.0f, 4.0f, 12.0f }) g.drawLine (it.x - 9, y + d, it.x + 9, y + d, 1);
                    g.setColour (Colour (0xff222222)); g.drawLine (it.x - 10, y, it.x + 10, y, 1.4f);
                    break;
                }
                case Kind::hslider:
                {
                    const auto c = ctlOf (i, it.control); if (! c) break;
                    const float x = it.x + 16 + (it.w - 32) * sliderFrac (i, *c);
                    if (! c->isSwitch)   // the mic modules' chrome fader cap (measured 22 x 20 on the slot at y 431)
                    {
                        const auto cr = Rectangle<float> (22, 20).withCentre ({ x, it.y });
                        { Path sh; sh.addRoundedRectangle (cr, 2); DropShadow (Colours::black.withAlpha (0.6f), 4, { 1, 2 }).drawForPath (g, sh); }
                        ColourGradient cg (Colour (0xff6d7176), cr.getX(), 0, Colour (0xff5d6166), cr.getRight(), 0, false);
                        cg.addColour (0.2, Colour (0xffd9dcdf)); cg.addColour (0.4, Colour (0xfff2f3f4)); cg.addColour (0.62, Colour (0xff9da1a6)); cg.addColour (0.85, Colour (0xffe2e4e6));
                        g.setGradientFill (cg); g.fillRoundedRectangle (cr, 2); g.setColour (Colour (0xff2e3034)); g.drawRoundedRectangle (cr, 2, 1);
                        g.setColour (Colour (0xff1d1d1d)); g.drawLine (x, cr.getY() + 2, x, cr.getBottom() - 2, 1.6f);
                        break;
                    }
                    g.setColour (Colour (0xff1d1d1d)); g.fillRoundedRectangle (x - 16, it.y - 9, 33, 18, 2); g.setColour (Colours::black); g.drawRoundedRectangle (x - 16, it.y - 9, 33, 18, 2, 1);
                    g.setColour (Colour (0xffdddddd)); g.drawLine (x, it.y - 8, x, it.y + 8, 1.4f);
                    break;
                }
                case Kind::micPic:   // the chosen mic's own picture (natural metal, our M badge) over the face's window
                {
                    const auto c = ctlOf (i, it.control);
                    const auto img = micPicture (it.word, c ? plugin.choiceOf (i, *c) : String());
                    if (img.isValid()) g.drawImage (img, Rectangle<float> (it.x, it.y, it.w, it.h), RectanglePlacement::stretchToFit);
                    break;
                }
                case Kind::screwSlot:   // a slotted screw head that turns with its switch
                {
                    const auto c = ctlOf (i, it.control); const bool on = c && plugin.choiceOf (i, *c) == String (it.word);
                    Graphics::ScopedSaveState s2 (g);
                    g.addTransform (AffineTransform::rotation (degreesToRadians (on ? it.a1 : it.a0), it.x, it.y));
                    const auto sl = Rectangle<float> (2 * it.r, 5.0f).withCentre ({ it.x, it.y });
                    g.setColour (Colour (0xff2a2a2a)); g.fillRoundedRectangle (sl, 1.5f);
                    g.setColour (Colours::white.withAlpha (0.35f)); g.drawLine (sl.getX() + 1, sl.getBottom(), sl.getRight() - 1, sl.getBottom(), 0.8f);
                    break;
                }
                case Kind::toggle:
                {
                    const auto c = ctlOf (i, it.control); const bool on = c && plugin.choiceOf (i, *c) == String (it.word);
                    const float dir = on ? -1.0f : 1.0f;   // up = 180 (reversed), down = 0
                    Path lever; lever.startNewSubPath (it.x - 3, it.y); lever.lineTo (it.x - 4, it.y + dir * 16); lever.quadraticTo (it.x, it.y + dir * 22, it.x + 4, it.y + dir * 16); lever.lineTo (it.x + 3, it.y); lever.closeSubPath();
                    g.setColour (Colour (0xffd9dbdf)); g.fillPath (lever); g.setColour (Colour (0xff6b6e74)); g.strokePath (lever, PathStrokeType (0.7f));
                    const auto tip = Rectangle<float> (9, 6.8f).withCentre ({ it.x, it.y + dir * 17 });
                    g.setColour (Colour (0xffeef0f2)); g.fillEllipse (tip); g.setColour (Colour (0xff6b6e74)); g.drawEllipse (tip, 0.7f);
                    break;
                }
                case Kind::strip:
                {
                    // SIG -45 -36 -24 -12 -3 C under the strip at x 34 + k * 24.5
                    static const float dbAt[] { -60, -45, -36, -24, -12, -3, 0 };
                    const float db = vu - 18.0f; float xs = 34.0f;
                    if (db <= dbAt[0]) xs = 0;
                    else for (int k = 0; k < 6; ++k) if (db <= dbAt[k + 1]) { xs = 34.0f + 24.5f * (k + (db - dbAt[k]) / (dbAt[k + 1] - dbAt[k])); break; } else xs = 181.0f;
                    for (int k = 0; k < it.n; ++k)
                    {
                        const float x = it.x + k * it.step; if (x + it.w * 0.5f > xs) break;
                        g.setColour (k < 15 ? Colour (0xff2fae4a) : (k < 22 ? Colour (0xffd4a01c) : Colour (0xffd6243c)));
                        g.fillRect (Rectangle<float> (x, it.y, it.w, it.h));
                    }
                    break;
                }
            }
        }
    }
    // a click on a measured face: true when a part took it
    bool faceMouseDown (int i, Point<float> pw)
    {
        using namespace MaxRackFaces;
        const auto* fc = find (plugin.moduleOf (i)); if (fc == nullptr) return false;
        const auto p = toFace (i, pw);
        for (auto& it : fc->items)
        {
            if (hitKnob (it, p))
            {
                const auto c = ctlOf (i, it.control); if (! c) return true;
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                if (it.kind == Kind::selector)
                {
                    int idx = 0; const String w = plugin.choiceOf (i, *c);
                    for (size_t k = 0; k < it.stops.size(); ++k) if (w == it.stops[k].word) idx = (int) k;
                    knobDrag = { i, *c, (double) idx, pw.y, true }; selDrag = &it;
                }
                else if (! it.stops.empty()) { knobDrag = { i, *c, (double) angleOfValue (it, plugin.knobOf (i, *c)), pw.y, true }; selDrag = nullptr; angDrag = &it; }
                else { knobDrag = { i, *c, plugin.knobOf (i, *c), pw.y, true }; selDrag = nullptr; }
                return true;
            }
            const auto c = ctlOf (i, it.control);
            if (it.kind == Kind::key && keyRect (it).contains (p) && c)
            {
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                if (*it.word == 0)   // a key that steps through the words (the mic modules' MICS key)
                {
                    const String cur = plugin.choiceOf (i, *c); size_t k = 0;
                    for (size_t n = 0; n < c->words.size(); ++n) if (cur == String (c->words[n])) k = n;
                    if (! c->words.empty()) plugin.setChoice (i, *c, c->words[(k + 1) % c->words.size()]);
                    repaint(); return true;
                }
                const bool on = plugin.choiceOf (i, *c) == String (it.word);
                const bool hasOff = std::find (c->words.begin(), c->words.end(), std::string ("Off")) != c->words.end();
                plugin.setChoice (i, *c, on && hasOff ? std::string ("Off") : std::string (it.word)); repaint(); return true;
            }
            if (it.kind == Kind::ratio && c)
            {
                for (auto& st : it.stops)
                    if (ratioRect (it, (int) st.angle).contains (p)) { MaxUndo::begin (plugin, "Rack Ratio"); plugin.setChoice (i, *c, st.word); repaint(); return true; }
                if (Rectangle<float> (174, 385, 34, 18).contains (p))   // the RATIO key: the next ratio
                {
                    const String w = plugin.choiceOf (i, *c); int idx = 0;
                    for (auto& st : it.stops) if (w == st.word) idx = (int) st.angle;
                    for (auto& st : it.stops) if ((int) st.angle == (idx + 1) % it.n) { MaxUndo::begin (plugin, "Rack Ratio"); plugin.setChoice (i, *c, st.word); }
                    repaint(); return true;
                }
            }
            if (((it.kind == Kind::toggle && toggleRect (it).contains (p)) || (it.kind == Kind::screwSlot && screwRect (it).contains (p))) && c && c->words.size() >= 2)
            {
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                const String cur = plugin.choiceOf (i, *c); std::string to = c->words[0];
                for (auto& w : c->words) if (String (w) != cur) { to = w; break; }
                plugin.setChoice (i, *c, to); repaint(); return true;
            }
            if (it.kind == Kind::valKey && keyRect (it).contains (p) && c)
            {
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                // (2026-12-26, plugins-38) the lit ratio key pressed again: all keys out, no compression (Compression Off); any ratio brings it back
                const auto comp = c->name == "Ratio" ? ctlOf (i, "Compression") : std::optional<maxdsp::RackModule::Control>();
                const bool isOn = ! c->isSwitch && std::abs (plugin.knobOf (i, *c) - std::atof (it.word)) < 1e-3;
                if (comp) { const bool off = isOn && ! compressionOff (i); if (off != compressionOff (i)) plugin.setChoice (i, *comp, off ? "Off" : "On"); if (off) { repaint(); return true; } }
                if (c->isSwitch) plugin.setChoice (i, *c, it.word); else plugin.setKnob (i, *c, std::atof (it.word));
                repaint(); return true;
            }
            if (it.kind == Kind::fader && faderRect (it).contains (p) && c)
            {
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                knobDrag = { i, *c, plugin.knobOf (i, *c), pw.y, true }; faderDrag = &it; return true;
            }
            if (it.kind == Kind::hslider && sliderRect (it).contains (p) && c && (! c->isSwitch || ! c->words.empty()))
            {
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c->name));
                setSlider (i, it, *c, p.x); sliderDrag = &it; sliderSlot = i; repaint(); return true;
            }
        }
        return false;
    }
    bool compressionOff (int i) const { const auto c = ctlOf (i, "Compression"); return c && plugin.choiceOf (i, *c) == "Off"; }
    // the numeric control or slider under the mouse, of any face (for a typed value, the default and the wheel)
    std::optional<maxdsp::RackModule::Control> controlAt (int i, Point<float> pw) const
    {
        if (const auto* k = faceKnobAt (i, pw)) return ctlOf (i, k->control);
        if (const auto* fc = MaxRackFaces::find (plugin.moduleOf (i)))
        {
            const auto p = toFace (i, pw);
            for (auto& it : fc->items)
                if ((it.kind == MaxRackFaces::Kind::fader && MaxRackFaces::faderRect (it).contains (p)) || (it.kind == MaxRackFaces::Kind::hslider && MaxRackFaces::sliderRect (it).contains (p)))
                    if (auto c = ctlOf (i, it.control)) return c;
        }
        for (auto& it : layout (i)) if (! it.c.isSwitch && it.r.contains (pw)) return it.c;
        return {};
    }
    void setDefault (int i, const maxdsp::RackModule::Control& c) { if (c.isSwitch) plugin.setChoice (i, c, c.defWord); else plugin.setKnob (i, c, c.def); }
    // a horizontal slider: a switch's words at even steps, or a number over its range
    float sliderFrac (int i, const maxdsp::RackModule::Control& c) const
    {
        if (! c.isSwitch) return (float) jlimit (0.0, 1.0, (plugin.knobOf (i, c) - c.lo) / jmax (1e-9, c.hi - c.lo));
        int idx = 0; const String w = plugin.choiceOf (i, c);
        for (size_t k = 0; k < c.words.size(); ++k) if (w == String (c.words[k])) idx = (int) k;
        return (float) idx / (float) jmax (1, (int) c.words.size() - 1);
    }
    void setSlider (int i, const MaxRackFaces::Item& it, const maxdsp::RackModule::Control& c, float faceX)
    {
        const float f = jlimit (0.0f, 1.0f, (faceX - it.x - 16) / jmax (1.0f, it.w - 32));
        if (c.isSwitch) plugin.setChoice (i, c, c.words[(size_t) roundToInt (f * (float) (c.words.size() - 1))]);
        else plugin.setKnob (i, c, c.lo + (c.hi - c.lo) * f);
    }
    const MaxRackFaces::Item* faceKnobAt (int i, Point<float> pw) const
    {
        const auto* fc = MaxRackFaces::find (plugin.moduleOf (i)); if (fc == nullptr) return nullptr;
        const auto p = toFace (i, pw);
        for (auto& it : fc->items) if (MaxRackFaces::hitKnob (it, p) && ctlOf (i, it.control)) return &it;
        return nullptr;
    }
    void stepSelector (int i, const MaxRackFaces::Item& it, int to)
    {
        const auto c = ctlOf (i, it.control); if (! c || it.stops.empty()) return;
        plugin.setChoice (i, *c, it.stops[(size_t) jlimit (0, (int) it.stops.size() - 1, to)].word); repaint();
    }
    int selectorIndex (int i, const MaxRackFaces::Item& it) const
    {
        const auto c = ctlOf (i, it.control); if (! c) return 0; const String w = plugin.choiceOf (i, *c);
        for (size_t k = 0; k < it.stops.size(); ++k) if (w == it.stops[k].word) return (int) k;
        return 0;
    }

    // ---- the face's controls: knobs two per row, switches as pill rows ----
    struct Item { maxdsp::RackModule::Control c; Rectangle<float> r; };
    std::vector<Item> layout (int i) const
    {
        std::vector<Item> v; const auto f = faceR (i);
        if (MaxRackFaces::find (plugin.moduleOf (i)) != nullptr) return v;   // a measured face has its own parts
        const auto cs = maxdsp::RackModule::controlsOf (plugin.moduleOf (i).toStdString());
        const auto* md = MaxRackInfo::find (plugin.moduleOf (i));
        float y = f.getY() + (md != nullptr && md->family == 0 ? grMeterR (i).getHeight() + 22 : 20); int col = 0;
        const int nKnobs = (int) std::count_if (cs.begin(), cs.end(), [] (auto& c) { return ! c.isSwitch; });
        const float kh = nKnobs <= 4 ? 100.0f : (nKnobs <= 8 ? (md != nullptr && md->family == 0 ? 76.0f : 82.0f) : 68.0f);
        for (auto& c : cs)
        {
            if (c.isSwitch) continue;
            v.push_back ({ c, Rectangle<float> (f.getX() + 8 + col * 87.0f, y, 87, kh) });
            if (++col == 2) { col = 0; y += kh; }
        }
        if (col != 0) y += kh;
        for (auto& c : cs)
        {
            if (! c.isSwitch) continue;
            const int rows = jmax (1, ((int) c.words.size() + 4) / 5);
            v.push_back ({ c, Rectangle<float> (f.getX() + 8, y + 14, slotW - 16, rows * 20.0f) });
            y += 20 + rows * 20.0f;
        }
        return v;
    }
    void paintKnob (Graphics& g, Rectangle<float> r, const maxdsp::RackModule::Control& c, double v, Colour c1, Colour c2, Colour ink, Colour sub, bool light)
    {
        const float R = jmin (r.getWidth() * 0.3f, (r.getHeight() - 50.0f) * 0.5f);
        const Point<float> ctr (r.getCentreX(), r.getY() + 8 + R + 6);
        const float fr = (float) ((v - c.lo) / jmax (1e-9, c.hi - c.lo));
        const bool bi = c.lo < 0 && c.hi > 0;
        const float a0 = degreesToRadians (-135.0f), a1 = degreesToRadians (135.0f), av = a0 + (a1 - a0) * fr;
        const float az = bi ? a0 + (a1 - a0) * (float) (-c.lo / (c.hi - c.lo)) : a0;
        const float RR = R + 6;
        Path tr; tr.addCentredArc (ctr.x, ctr.y, RR, RR, 0, a0, a1, true);
        g.setColour (light ? Colour (0x33787faa) : Colour (0x22a0afeb)); g.strokePath (tr, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
        if (std::abs (av - az) > 0.01f)
        {
            Path val; val.addCentredArc (ctr.x, ctr.y, RR, RR, 0, jmin (az, av), jmax (az, av), true);
            ColourGradient gg (c1, ctr.x - RR, ctr.y + RR, c2, ctr.x + RR, ctr.y - RR, false);
            g.setGradientFill (gg); g.strokePath (val, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        { ColourGradient cap (Colours::white, ctr.x - R * 0.3f, ctr.y - R * 0.45f, Colour (0xffcdd3e6), ctr.x + R * 0.5f, ctr.y + R * 0.8f, true);
          g.setColour (Colours::black.withAlpha (light ? 0.18f : 0.45f)); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (ctr.translated (0, 3)));
          g.setGradientFill (cap); g.fillEllipse (Rectangle<float> (2 * R, 2 * R).withCentre (ctr)); }
        g.setColour (c1); g.fillEllipse (Rectangle<float> (4, 4).withCentre ({ ctr.x + R * 0.62f * std::sin (av), ctr.y - R * 0.62f * std::cos (av) }));
        g.setColour (ink); g.setFont (FontOptions (9.0f)); g.drawText (valueText (c, v), Rectangle<float> (r.getWidth(), 12).withCentre ({ ctr.x, ctr.y + RR + 9 }), Justification::centred);
        g.setColour (sub); g.setFont (MaxHW::font (7.2f, true, 0.12f)); g.drawText (MaxRackInfo::label (c.name), Rectangle<float> (r.getWidth(), 10).withCentre ({ ctr.x, ctr.y + RR + 21 }), Justification::centred, true);
    }
    // the dynamics faces' gain-reduction meter: an arc of ticks in a night-glass inset (design v7)
    Rectangle<float> grMeterR (int i) const { const auto f = faceR (i); return { f.getX() + 12, f.getY() + 14, slotW - 24, 66 }; }
    void paintGrMeter (Graphics& g, Rectangle<float> r, float gr, Colour c1, Colour c2)
    {
        { ColourGradient bg (Colour (0xff1a1c20), r.getCentreX(), r.getBottom() + 40, Colour (0xff050506), r.getCentreX(), r.getY() - 30, true); bg.addColour (0.5, Colour (0xff0c0d0f)); g.setGradientFill (bg); g.fillRoundedRectangle (r, 10); }
        g.setColour (Colour (0x2ea0afeb)); g.drawRoundedRectangle (r, 10, 1);
        const float fr = jlimit (0.0f, 1.0f, gr / 20.0f);   // 0 .. 20 dB
        const Point<float> cc (r.getCentreX(), r.getBottom() + 18); const float R0 = r.getHeight() - 8, R1 = r.getHeight() + 4;
        for (int k = 0; k <= 30; ++k)
        {
            const float f = k / 30.0f, a = degreesToRadians (-48.0f + 96.0f * f); const bool lit = f >= 1.0f - fr, big = k % 5 == 0;
            const float rr = R1 + (big ? 4.0f : 0.0f);
            g.setColour (lit ? c1.interpolatedWith (c2, f) : Colour (0x33a0afeb));
            g.drawLine (cc.x + R0 * std::sin (a), cc.y - R0 * std::cos (a), cc.x + rr * std::sin (a), cc.y - rr * std::cos (a), lit ? 2.2f : 1.2f);
        }
        g.setColour (Colours::white); g.setFont (FontOptions (20.0f).withStyle ("Light"));
        g.drawText (gr > 0.05f ? String (-gr, 1) : String ("0.0"), r.withTrimmedTop (r.getHeight() * 0.38f).withHeight (24), Justification::centred);
        g.setColour (Colour (0xff80848e)); g.setFont (MaxHW::font (6.5f, true, 0.25f)); g.drawText ("GAIN REDUCTION  dB", r.withTrimmedTop (r.getHeight() - 14), Justification::centred);
    }
    static String valueText (const maxdsp::RackModule::Control& c, double v)
    {
        const double span = c.hi - c.lo;
        return String (v, span >= 50 ? 0 : (span >= 5 ? 1 : 2));
    }
    // a switch position as shown: the sidechain / detection filters' small numbers are kHz ("1.50" -> "1.5K")
    static String pillText (const maxdsp::RackModule::Control& c, const std::string& w)
    {
        const String n (c.name), t (w);
        if (n.contains ("Sidechain_Filters") || n.contains ("Detection_") || n.contains ("Dynamic_Filters"))
        {
            const double v = t.getDoubleValue(); const bool lp = n.endsWith ("LP");
            if (lp ? v <= 20.0 : v < 20.0) return String (v, v < 10 ? 1 : 0) + "K";
            return String (roundToInt (v));
        }
        return t.replace ("_", " ").toUpperCase();
    }
    std::vector<Rectangle<float>> pillRects (Rectangle<float> r, int n) const
    {
        std::vector<Rectangle<float>> v; const int perRow = jmin (5, n); const float w = (r.getWidth() - (perRow - 1) * 3) / perRow;
        for (int k = 0; k < n; ++k) v.push_back ({ r.getX() + (k % perRow) * (w + 3), r.getY() + (k / perRow) * 20.0f, w, 17 });
        return v;
    }
    void paintPills (Graphics& g, Rectangle<float> r, const maxdsp::RackModule::Control& c, const String& cur, Colour c1, Colour sub, bool light)
    {
        g.setColour (sub); g.setFont (MaxHW::font (7.2f, true, 0.12f)); g.drawText (MaxRackInfo::label (c.name), r.withY (r.getY() - 11).withHeight (10), Justification::centred);
        const auto ps = pillRects (r, (int) c.words.size());
        for (size_t k = 0; k < ps.size(); ++k)
        {
            const bool on = cur == String (c.words[k]);
            g.setColour (on ? c1.withAlpha (light ? 1.0f : 0.32f) : (light ? Colour (0xfff2f4fa) : Colours::transparentBlack)); g.fillRoundedRectangle (ps[k], 8);
            g.setColour (on ? c1 : (light ? Colour (0x33787faa) : Colour (0xff2c2e34))); g.drawRoundedRectangle (ps[k], 8, 1);
            g.setColour (on ? Colours::white : (light ? Colour (0xff7d84a3) : Colour (0xff7d818b))); g.setFont (MaxHW::font (7.5f, true, 0.05f));
            g.drawText (pillText (c, c.words[k]), ps[k].reduced (2, 0), Justification::centred, true);
        }
    }

    // ---- mouse ----
    void mouseMove (const MouseEvent& e) override { mousePos = e.position; repaint(); }
    void mouseExit (const MouseEvent&) override   { mousePos = { -100, -100 }; repaint(); }
    void mouseDown (const MouseEvent& e) override
    {
        const auto p = e.position; mousePos = p; dragMod = nullptr; dragging = false; knobDrag = {}; angDrag = nullptr; selDrag = nullptr; faderDrag = nullptr; sliderDrag = nullptr;
        if (undoR.contains (p)) { MaxUndo::run (plugin, false); repaint(); return; }
        if (redoR.contains (p)) { MaxUndo::run (plugin, true); repaint(); return; }
        if (chainR.contains (p))                                          // (2026-12-26, plugins-40) chains saved by the user
        {
            PopupMenu m; m.addItem ("Empty rack", [this] { plugin.clearAll(); MaxPresets::mark (plugin); repaint(); });
            MaxPresets::addTo (m, plugin, *this);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition()); return;
        }
        if (e.mods.isCommandDown())                                       // (2026-12-26, plugins-41) Cmd-click: type the value
            for (int i = first; i < first + 5; ++i)
            {
                if (ogR (i).contains (p))
                { MaxType::open (*this, p, String (plugin.outDbOf (i), 1), [this, i] (const String& t) { MaxUndo::begin (plugin, "Rack Out Gain"); plugin.slotTree (i).setProperty ("outDb", jlimit (-24.0f, 24.0f, t.getFloatValue()), plugin.getUndoManager()); repaint(); }); return; }
                if (const auto c = controlAt (i, p); c && ! c->isSwitch)
                { MaxType::open (*this, p, valueText (*c, plugin.knobOf (i, *c)), [this, i, c = *c] (const String& t) { MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (c.name)); plugin.setKnob (i, c, t.getDoubleValue()); repaint(); }); return; }
            }
        if (powerR.contains (p)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (aR.contains (p) || bR.contains (p)) { switchAB (bR.contains (p) ? 1 : 0); return; }
        if (clearR.contains (p)) { plugin.clearAll(); return; }
        for (int f = 0; f < 6; ++f) if (famR (f).contains (p)) { filter = f == 5 ? -1 : f; listFirst = 0; repaint(); return; }
        const auto list = shown();
        for (int k = 0; k < listRows && listTop() + k < (int) list.size(); ++k) if (listR (k).contains (p)) { dragMod = list[(size_t) (listTop() + k)]; return; }
        // a slot picked up by its letter tab or its header (not the buttons): dragged onto another slot it moves there
        for (int i = 0; i < MaxRackPlugin::numSlots; ++i)
            if (tabR (i).contains (p)) { slotDrag = i; slotDragOver = -1; selected = i; repaint(); return; }
        for (int i = first; i < first + 5; ++i)
            if (headR (i).contains (p) && ! pwrR (i).contains (p) && ! soloR (i).contains (p) && ! removeR (i).contains (p))
            { slotDrag = i; slotDragOver = -1; selected = i; slotDragMenu = modR (i).contains (p); repaint(); return; }
        for (int i = first; i < first + 5; ++i)
        {
            if (! slotRect (i).contains (p)) continue;
            selected = i;
            auto t = plugin.slotTree (i); auto* pum = plugin.getUndoManager();
            if (pwrR (i).contains (p)) { MaxUndo::begin (plugin, "Rack Slot Power"); t.setProperty ("power", ! plugin.powerOf (i), pum); repaint(); return; }
            if (soloR (i).contains (p)) { MaxUndo::begin (plugin, "Rack Slot Solo"); t.setProperty ("solo", ! plugin.soloOf (i), pum); repaint(); return; }
            if (removeR (i).contains (p)) { plugin.setModule (i, ""); repaint(); return; }
            if (modR (i).contains (p)) { moduleMenu (i); return; }
            if (ogR (i).contains (p)) { MaxUndo::begin (plugin, "Rack Out Gain"); ogDrag = i; setOg (i, p.x); return; }
            if (faceMouseDown (i, p)) { gesture (true); return; }
            for (auto& it : layout (i))
            {
                if (! it.r.contains (p)) continue;
                if (it.c.isSwitch)
                {
                    const auto ps = pillRects (it.r, (int) it.c.words.size());
                    for (size_t k = 0; k < ps.size(); ++k) if (ps[k].contains (p)) { MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (it.c.name)); plugin.setChoice (i, it.c, it.c.words[k]); repaint(); }
                    return;
                }
                MaxUndo::begin (plugin, "Rack " + MaxRackInfo::label (it.c.name));
                knobDrag = { i, it.c, plugin.knobOf (i, it.c), p.y, true }; gesture (true);
                return;
            }
            repaint(); return;
        }
    }
    // the parameter under a drag: held (automation is written over, not fought)
    te::AutomatableParameter::Ptr held;
    void gesture (bool on)
    {
        if (held != nullptr) { held->parameterChangeGestureEnd(); held = nullptr; }
        if (! on) return;
        if (knobDrag.on) held = plugin.paramOf (knobDrag.slot, knobDrag.c);
        else if (sliderDrag != nullptr) if (const auto c = ctlOf (sliderSlot, sliderDrag->control)) held = plugin.paramOf (sliderSlot, *c);
        if (held != nullptr) held->parameterChangeGestureBegin();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        mousePos = e.position;

        if (dragMod != nullptr) { dragging = e.getDistanceFromDragStart() > 4; repaint(); return; }
        if (slotDrag >= 0)
        {
            dragging = dragging || e.getDistanceFromDragStart() > 4;
            slotDragOver = dragging ? slotAt (e.position) : -1;
            // held at the rack's left / right edge: the rack scrolls to show the slots out of sight
            if (dragging && slotsArea().getY() < e.position.y && e.position.y < slotsArea().getBottom())
            {
                if (e.position.x < slotsArea().getX() + 24 && first > 0) --first;
                else if (e.position.x > slotsArea().getRight() - 24 && first < MaxRackPlugin::numSlots - 5) ++first;
            }
            repaint(); return;
        }
        if (ogDrag >= 0) { setOg (ogDrag, e.position.x); return; }
        if (knobDrag.on && selDrag != nullptr)
        {
            const int to = (int) knobDrag.start + (int) std::floor ((knobDrag.startY - e.position.y) / 16.0f + 0.5f);
            if (to != selectorIndex (knobDrag.slot, *selDrag)) stepSelector (knobDrag.slot, *selDrag, to);
            return;
        }
        if (knobDrag.on && faderDrag != nullptr)
        {
            const auto& c = knobDrag.c; const double per = (c.hi - c.lo) / jmax (1.0f, faderDrag->h * slotW / 214.0f);
            plugin.setKnob (knobDrag.slot, c, jlimit (c.lo, c.hi, knobDrag.start + FineDrag::up (e) * per)); repaint(); return;
        }
        if (sliderDrag != nullptr)
        {
            const auto p = toFace (sliderSlot, e.position); const auto c = ctlOf (sliderSlot, sliderDrag->control);
            if (c && (! c->isSwitch || ! c->words.empty())) { setSlider (sliderSlot, *sliderDrag, *c, p.x); repaint(); }
            return;
        }
        if (knobDrag.on && angDrag != nullptr)
        {
            const float a = jlimit (angDrag->stops.front().angle, angDrag->stops.back().angle,
                                    (float) knobDrag.start + FineDrag::up (e) * 1.35f);
            plugin.setKnob (knobDrag.slot, knobDrag.c, valueOfAngle (*angDrag, a)); repaint(); return;
        }
        if (knobDrag.on)
        {
            const auto& c = knobDrag.c;
            const double per = (c.hi - c.lo) * 0.005;
            plugin.setKnob (knobDrag.slot, c, knobDrag.start + FineDrag::up (e) * per);
            repaint();
        }
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (dragMod != nullptr)
        {
            int target = -1;
            if (! dragging) target = selected;   // a click puts it into the chosen slot
            else for (int i = first; i < first + 5; ++i) if (slotRect (i).contains (e.position)) target = i;
            if (target >= 0) { plugin.setModule (target, dragMod->id); selected = target; }
        }
        if (slotDrag >= 0)
        {
            const int from = slotDrag, to = slotDragOver; const bool menu = slotDragMenu && ! dragging;
            slotDrag = -1; slotDragOver = -1; slotDragMenu = false;
            if (dragging && to >= 0 && to != from) { plugin.moveSlotTo (from, to); selected = to; if (! visible (to)) first = jlimit (0, MaxRackPlugin::numSlots - 5, to - 2); }
            else if (! dragging && ! visible (from)) first = jlimit (0, MaxRackPlugin::numSlots - 5, from - 2);      // (2026-12-24: a click on F, G, H brings it into view)
            dragging = false; repaint();
            if (menu) moduleMenu (from);
            return;
        }
        gesture (false);
        dragMod = nullptr; dragging = false; ogDrag = -1; knobDrag = {}; selDrag = nullptr; angDrag = nullptr; faderDrag = nullptr; sliderDrag = nullptr; repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        for (int i = first; i < first + 5; ++i)
        {
            if (ogR (i).contains (e.position)) { MaxUndo::begin (plugin, "Rack Out Gain"); plugin.slotTree (i).setProperty ("outDb", 0.0f, plugin.getUndoManager()); repaint(); return; }
            // (2026-12-26, plugins-38: faders and sliders too)
            if (const auto c = controlAt (i, e.position)) { knobDrag = {}; sliderDrag = nullptr; MaxUndo::begin (plugin, "Rack Default"); setDefault (i, *c); repaint(); return; }
        }
    }
    Wheel::Pixels wheelList; Wheel::Steps wheelSlots, wheelSelector;
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (side.contains (e.position) && e.position.y > 150)
        {
            const int n = wheelList.take (Wheel::amount (w) * 12.0); if (n == 0) return;        // (2026-12-26, control-18: a line per tiny move of a trackpad)
            listFirst = jlimit (0, jmax (0, (int) shown().size() - listRows), listTop() - n); repaint(); return;
        }
        if (slotsArea().contains (e.position) && std::abs (w.deltaX) > std::abs (w.deltaY))
        { if (const int n = wheelSlots.take (w); n != 0) { first = jlimit (0, MaxRackPlugin::numSlots - 5, first - n); repaint(); } return; }
        if (w.isInertial) return;                                    // (no turning on by momentum)
        for (int i = first; i < first + 5; ++i)
            if (const auto* fk = faceKnobAt (i, e.position))
            {
                const auto c = ctlOf (i, fk->control); MaxWheel::step (plugin, &wheelOf[i], "Rack " + MaxRackInfo::label (c->name));
                const float dy = Wheel::turn (w);
                if (fk->kind == MaxRackFaces::Kind::selector) { if (const int n = wheelSelector.turn (w); n != 0) stepSelector (i, *fk, selectorIndex (i, *fk) + n); }
                else if (! fk->stops.empty())
                    plugin.setKnob (i, *c, valueOfAngle (*fk, jlimit (fk->stops.front().angle, fk->stops.back().angle, angleOfValue (*fk, plugin.knobOf (i, *c)) + dy * (e.mods.isShiftDown() ? 3.0f : 14.0f))));
                else plugin.setKnob (i, *c, plugin.knobOf (i, *c) + dy * (c->hi - c->lo) * (e.mods.isShiftDown() ? 0.01 : 0.05));
                repaint(); return;
            }
        for (int i = first; i < first + 5; ++i)
            if (const auto c = controlAt (i, e.position); c && ! c->isSwitch)
            {
                MaxWheel::step (plugin, &wheelOf[i], "Rack " + MaxRackInfo::label (c->name));
                const double d = Wheel::turn (w) * (c->hi - c->lo) * (e.mods.isShiftDown() ? 0.01 : 0.05);
                plugin.setKnob (i, *c, plugin.knobOf (i, *c) + d); repaint(); return;
            }
    }

private:
    MaxRackPlugin& plugin; char wheelOf[MaxRackPlugin::numSlots] {};
    int first = 0, selected = 0, filter = -1, ogDrag = -1, listFirst = 0, slotDrag = -1, slotDragOver = -1; bool slotDragMenu = false;
    Point<float> mousePos { -100, -100 };
    const MaxRackInfo::Mod* dragMod = nullptr; bool dragging = false;
    struct KnobDrag { int slot = -1; maxdsp::RackModule::Control c; double start = 0; float startY = 0; bool on = false; } knobDrag;
    float inShown = 0, outShown = 0, grShown[MaxRackPlugin::numSlots] {}, levelShown[MaxRackPlugin::numSlots] {};
    const MaxRackFaces::Item* selDrag = nullptr; const MaxRackFaces::Item* angDrag = nullptr; const MaxRackFaces::Item* faderDrag = nullptr; const MaxRackFaces::Item* sliderDrag = nullptr; int sliderSlot = 0;
    const Rectangle<float> chainR { 222, 9, 250, 34 }, undoR { 482, 10, 32, 32 }, redoR { 518, 10, 32, 32 }, aR { 566, 10, 32, 32 }, bR { 602, 10, 32, 32 },
                           clearR { 638, 10, 32, 32 }, powerR { 1136, 14, 50, 24 }, side { 10, 60, 202, 798 };
    Rectangle<float> pwrR (int i) const    { return headR (i).withWidth (22).withSizeKeepingCentre (22, 22); }
    Rectangle<float> soloR (int i) const   { return pwrR (i).translated (26, 0); }
    Rectangle<float> modR (int i) const    { return { headR (i).getX() + 52, headR (i).getY() + 3, slotW - 52 - 52, 22 }; }
    Rectangle<float> letterR (int i) const { return { headR (i).getRight() - 48, headR (i).getY() + 3, 22, 22 }; }
    Rectangle<float> removeR (int i) const { return { headR (i).getRight() - 22, headR (i).getY() + 3, 22, 22 }; }
    Rectangle<float> ogTrack (int i) const { const auto o = ogR (i); return { o.getX() + 62, o.getY(), o.getWidth() - 62 - 56, o.getHeight() }; }

    // a module's face as in the rack (its picture + the knobs, switches and mic at their defaults), made small once and kept
    static Image moduleThumb (const String& id)
    {
        using namespace MaxRackFaces;
        static std::map<String, Image> cache;
        if (auto f = cache.find (id); f != cache.end()) return f->second;
        Image out;
        if (const auto* fc = MaxRackFaces::find (id))
        {
            Image big (Image::ARGB, 428, 1140, true);
            {
                Graphics g (big); g.addTransform (AffineTransform::scale (2.0f));
                const auto img = picture (*fc);
                if (img.isValid()) g.drawImage (img, Rectangle<float> (0, 0, 214, 570), RectanglePlacement::stretchToFit);
                else { g.setColour (Colour (0xff1c1d1f)); g.fillRoundedRectangle (0, 0, 214, 570, 6); }
                const auto ctls = maxdsp::RackModule::controlsOf (id.toStdString());
                auto ctl = [&] (const char* n) -> const maxdsp::RackModule::Control* { if (n == nullptr || *n == 0) return nullptr; for (auto& c : ctls) if (c.name == n) return &c; return nullptr; };
                for (auto& it : fc->items)
                {
                    const auto* c = ctl (it.control);
                    if (it.kind == Kind::knob || it.kind == Kind::selector)
                    {
                        float a = it.kind == Kind::selector && ! it.stops.empty() ? it.stops[0].angle : it.a0;
                        if (c != nullptr && it.kind == Kind::selector) { for (auto& st : it.stops) if (c->defWord == st.word) a = st.angle; }
                        else if (c != nullptr && ! it.stops.empty()) a = angleOfValue (it, c->def);
                        else if (c != nullptr) a = it.a0 + (it.a1 - it.a0) * (float) jlimit (0.0, 1.0, (c->def - c->lo) / jmax (1e-9, c->hi - c->lo));
                        if (*it.control != 0) drawKnob (g, { it.x, it.y }, it.r, capColour (it), it.style == 0, a);
                    }
                    else if (it.kind == Kind::micPic)
                    {
                        const auto mic = micPicture (it.word, c != nullptr ? String (c->defWord) : String());
                        if (mic.isValid()) g.drawImage (mic, Rectangle<float> (it.x, it.y, it.w, it.h), RectanglePlacement::stretchToFit);
                    }
                }
            }
            out = big;   // halve step by step: a clean small picture (2x for sharp screens)
            while (out.getWidth() > 60) out = out.rescaled (out.getWidth() / 2, out.getHeight() / 2, Graphics::highResamplingQuality);
        }
        cache[id] = out; return out;
    }
    std::vector<const MaxRackInfo::Mod*> shown() const
    { std::vector<const MaxRackInfo::Mod*> v; for (auto& m : MaxRackInfo::mods()) if (filter < 0 || m.family == filter) v.push_back (&m); return v; }
    void setOg (int i, float x)
    {
        const auto tr = ogTrack (i); const float db = jlimit (-24.0f, 24.0f, ((x - tr.getX()) / tr.getWidth()) * 48.0f - 24.0f);
        plugin.slotTree (i).setProperty ("outDb", std::abs (db) < 0.4f ? 0.0f : db, plugin.getUndoManager()); repaint();
    }
    void moduleMenu (int i)
    {
        PopupMenu m;
        for (int f = 0; f < 5; ++f)
        {
            PopupMenu sub;
            for (auto& md : MaxRackInfo::mods()) if (md.family == f) sub.addItem (md.name, true, plugin.moduleOf (i) == md.id, [this, i, id = String (md.id)] { plugin.setModule (i, id); repaint(); });
            m.addSubMenu (MaxRackInfo::familyName (f), sub);
        }
        m.addSeparator(); m.addItem ("Empty", [this, i] { plugin.setModule (i, ""); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }
    void switchAB (int to)
    {
        const int cur = (int) plugin.state.getProperty ("rackAB", 0); if (to == cur) return;
        // the whole rack (all slots) is the snapshot
        auto snap = [&] { XmlElement x ("RACK"); for (int i = 0; i < MaxRackPlugin::numSlots; ++i) x.addChildElement (plugin.slotTree (i).createXml().release()); return x.toString(); };
        auto* um = plugin.getUndoManager(); MaxUndo::begin (plugin, "Rack A / B");      // (2026-12-26, app6-4: one undo step, @see MaxAB)
        plugin.state.setProperty (cur == 0 ? "rackA" : "rackB", snap(), um);
        if (auto x = parseXML (plugin.state.getProperty (to == 0 ? "rackA" : "rackB").toString()))
            for (auto* c : x->getChildIterator())
            {
                auto v = ValueTree::fromXml (*c); const int idx = (int) v.getProperty ("index", -1); if (idx < 0) continue;
                v.setProperty ("uid", plugin.uidOf (idx), nullptr);            // (the slot keeps its own number: its automation)
                plugin.slotTree (idx).copyPropertiesFrom (v, um);
            }
        plugin.state.setProperty ("rackAB", to, um); repaint();
    }
    void box (Graphics& g, Rectangle<float> r, Colour line) { g.setColour (Colour (0x99050506)); g.fillRoundedRectangle (r, 9); g.setColour (line); g.drawRoundedRectangle (r, 9, 1); }
    void icon (Graphics& g, Rectangle<float> r, const String& t, bool on, bool can = true)
    {
        Graphics::ScopedSaveState ss (g); if (! can) g.beginTransparencyLayer (0.35f);
        const ScopeGuard end { [&] { if (! can) g.endTransparencyLayer(); } };
        g.setColour (on ? Colour (0x382f63e0) : Colour (0x80141518)); g.fillRoundedRectangle (r, 9);
        g.setColour (on ? Colour (0xff2f63e0) : Colour (0xff26282d)); g.drawRoundedRectangle (r, 9, 1);
        g.setColour (on ? Colours::white : (r.contains (mousePos) ? Colour (0xffdcdee4) : Colour (0xff8c909a))); g.setFont (FontOptions (12.0f, Font::bold)); g.drawText (t, r, Justification::centred);
    }
    void meter (Graphics& g, Rectangle<float> r, float lin)
    {
        const float db = lin > 1e-6f ? 20.0f * std::log10 (lin) : -100.0f, fr = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (Colour (0x24a0afeb)); g.fillRoundedRectangle (r, 3);
        ColourGradient mg (Colour (0xff0b9fd0), r.getX(), 0, Colour (0xffff2a3d), r.getRight(), 0, false); mg.addColour (0.75, Colour (0xff2f63e0));
        g.setGradientFill (mg); g.fillRoundedRectangle (r.withWidth (r.getWidth() * fr), 3);
    }
    MaxUndo::Watch undoWatch; bool changedShown = false; int64 seenHash = 0; int hashTick = 0;
    void timerCallback() override
    {
        // (2026-12-26, c7-3) Undo, automation or a change from outside: the knobs follow (10 times a second)
        if (++hashTick % 3 == 0)
            if (const auto h = (int64) ((uint64) UI::treeHash (plugin.state) * 2) + (plugin.isEnabled() ? 1 : 0); h != seenHash) { seenHash = h; repaint(); }
        const bool nowChanged = MaxPresets::changed (plugin), undoMoved = undoWatch.moved (plugin);
        if (undoMoved || nowChanged != changedShown) { changedShown = nowChanged; repaint (0, 0, getWidth(), 53); }
        const float i = plugin.inPeak.exchange (0.0f), o = plugin.outPeak.exchange (0.0f);
        const float ni = jmax (i, inShown * 0.85f), no = jmax (o, outShown * 0.85f);
        if (std::abs (ni - inShown) > 1e-4f || std::abs (no - outShown) > 1e-4f) { inShown = ni; outShown = no; repaint (Rectangle<int> (880, 830, 320, 40)); }
        for (int s = first; s < first + 5 && s < MaxRackPlugin::numSlots; ++s)
        {
            // the meter rises at once and falls 20 dB/s
            const float t = plugin.slotGr[s].load(), nv = t >= grShown[s] ? t : jmax (t, grShown[s] - 20.0f / 30.0f);
            const bool measured = MaxRackFaces::find (plugin.moduleOf (s)) != nullptr;
            if (std::abs (nv - grShown[s]) > 0.02f) { grShown[s] = nv; repaint ((measured ? faceFrame (s) : grMeterR (s)).toNearestInt()); }
            // a VU's ballistics: about 300 ms to settle (30 frames a second)
            const float lv = plugin.slotLevel[s].exchange (0.0f), nl = levelShown[s] + (lv - levelShown[s]) * 0.25f;
            if (measured && std::abs (nl - levelShown[s]) > 1e-5f) { levelShown[s] = nl; repaint (faceFrame (s).toNearestInt()); }
            else levelShown[s] = nl;
        }
    }
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxRackPlugin::createEditor() { return std::make_unique<MaxRackEditor> (*this); }
