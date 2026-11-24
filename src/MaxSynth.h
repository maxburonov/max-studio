// Max Synth (user 2026-11-23): the instrument. The engine is maxdsp/Synth.h, the sounds maxdsp/SynthPresets.h
// (Deep House, Slap House, Enigma, Pop, Analog Essentials). The window follows design/max_synth_v4: a categorised
// sound browser on the left and in the middle, macros and shaping on the right. Four macros everywhere:
// Bright, Motion, Grit, Body.
#pragma once
#include "maxdsp/SynthPresets.h"

namespace MaxSynthBank
{
    inline const std::vector<maxdsp::synth::Preset>& all() { static const auto b = maxdsp::synth::factoryPresets(); return b; }
    inline int indexOf (const String& name) { const auto& b = all(); for (size_t i = 0; i < b.size(); ++i) if (String (b[i].name) == name) return (int) i; return 0; }
    inline StringArray categories()
    {
        static const char* order[] = { "Pads", "Leads", "Bass", "Stabs", "Plucks", "Keys", "Strings", "Brass", "Flutes", "Drums", "Choir & Vox", "Atmos & FX", "Arp & Seq" };
        StringArray s; for (auto c : order) for (auto& p : all()) if (String (p.category) == c) { s.add (c); break; }
        return s;
    }
    inline StringArray packs() { StringArray s; for (auto& p : all()) s.addIfNotAlreadyThere (String (p.pack)); return s; }
}

class MaxSynthPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Synth"; }
    static const char* xmlTypeName;

    MaxSynthPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        volV.referTo (state, "volume", um, 0.0f);
        volume = addParam ("volume", "Volume", { -40.0f, 12.0f }, [] (float v) { return (v > 0 ? "+" : "") + String (v, 1) + " dB"; },
                           [] (const String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); });
        volume->attachToCurrentValue (volV);
        presetV.referTo (state, "preset", um, String ("Velvet Analog Pad"));
        for (int i = 0; i < 4; ++i) macroV[(size_t) i].referTo (state, "macro" + String (i + 1), um, 0.0f);
        { int i = 0; for (auto k : tweakKeys()) tweakV[(size_t) i++].referTo (state, k, um, 0.0f); }
        arpV.referTo (state, "arp", um, -1);                  // -1 = as the sound has it, 0 off, 1 on
        refresh();
    }
    ~MaxSynthPlugin() override { notifyListenersOfDeletion(); for (auto p : getAutomatableParameters()) p->detachFromCurrentValue(); }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Synth"; }
    String getSelectableDescription() override          { return getName(); }
    bool isSynth() override                             { return true; }
    bool takesMidiInput() override                      { return true; }
    bool takesAudioInput() override                     { return false; }
    bool producesAudioWhenNoAudioInput() override       { return true; }
    int getNumOutputChannelsGivenInputs (int) override  { return 2; }
    BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
    bool needsConstantBufferSize() override             { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        engine.prepare (info.sampleRate, jmax (512, info.blockSizeSamples));
        monoR.assign ((size_t) jmax (8192, info.blockSizeSamples * 4), 0.0f);
        seenVersion = -1;
    }
    void deinitialise() override {}
    void reset() override { engine.allNotesOff(); }

    static StringArray tweakKeys() { return { "tCut", "tReso", "tAtk", "tRel", "tDrive", "tChorus", "tDelay", "tReverb" }; }

    maxdsp::synth::Patch buildPatch() const
    {
        auto p = MaxSynthBank::all()[(size_t) MaxSynthBank::indexOf (presetV.get())].patch;
        auto t = [this] (int i) { return (float) state.getProperty (tweakKeys()[i], 0.0f); };
        p.filter.cutoff = jlimit (20.0f, 20000.0f, p.filter.cutoff * std::exp2 (t (0) * 2.5f));
        p.filter.reso = jlimit (0.0f, 0.95f, p.filter.reso + t (1) * 0.5f);
        p.amp.a = jmax (0.001f, p.amp.a * std::exp2 (t (2) * 3.0f)); p.amp.r = jmax (0.003f, p.amp.r * std::exp2 (t (3) * 2.5f));
        p.filter.drive = jlimit (0.0f, 1.0f, p.filter.drive + t (4) * 0.5f); p.fx.drive = jlimit (0.0f, 1.0f, p.fx.drive + jmax (0.0f, t (4)) * 0.6f);
        p.fx.chorus = jlimit (0.0f, 1.0f, p.fx.chorus + t (5) * 0.5f); p.fx.delay = jlimit (0.0f, 1.0f, p.fx.delay + t (6) * 0.5f); p.fx.reverb = jlimit (0.0f, 1.0f, p.fx.reverb + t (7) * 0.5f);
        const int a = (int) state.getProperty ("arp", -1); if (a == 0) p.arp.on = false; else if (a == 1 && ! p.arp.on) { p.arp.on = true; p.arp.mode = 0; }
        for (int i = 0; i < 4; ++i) p.macro[(size_t) i] = (float) state.getProperty ("macro" + String (i + 1), 0.0f);
        return p;
    }
    void refresh() { auto p = buildPatch(); const SpinLock::ScopedLockType sl (lock); pending = p; ++version; }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr) return;
        auto& buf = *rc.destBuffer;
        te::clearChannels (buf, 0, -1, rc.bufferStartSample, rc.bufferNumSamples);
        if (! isEnabled()) { engine.allNotesOff(); return; }
        if (buf.getNumChannels() < 1) return;
        ScopedNoDenormals noDenormals;
        { const SpinLock::ScopedLockType sl (lock); if (seenVersion != version) { engine.setPatch (pending); seenVersion = version; } }
        const double bpm = edit.tempoSequence.getBpmAt (rc.editTime.getStart());
        engine.setTempo (bpm);
        engine.setHost (rc.isPlaying, rc.isPlaying ? edit.tempoSequence.toBeats (rc.editTime.getStart()).inBeats() : -1.0);
        float* l = buf.getWritePointer (0, rc.bufferStartSample);
        const bool mono = buf.getNumChannels() < 2;
        if (mono && (int) monoR.size() < rc.bufferNumSamples) return;
        float* r = mono ? monoR.data() : buf.getWritePointer (1, rc.bufferStartSample);
        int done = 0;
        auto renderTo = [&] (int upTo) { upTo = jlimit (done, rc.bufferNumSamples, upTo); if (upTo > done) engine.process (l + done, r + done, upTo - done); done = upTo; };
        if (rc.bufferForMidiMessages != nullptr)
        {
            if (rc.bufferForMidiMessages->isAllNotesOff) engine.allNotesOff();
            for (auto& m : *rc.bufferForMidiMessages)
            {
                renderTo (roundToInt (m.getTimeStamp() * sampleRate));
                if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
                else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
                else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
                else if (m.isPitchWheel()) engine.pitchBend ((m.getPitchWheelValue() - 8192) / 8192.0f);
                else if (m.isController()) { if (m.getControllerNumber() == 1) engine.modWheel (m.getControllerValue() / 127.0f); else if (m.getControllerNumber() == 64) engine.sustain (m.getControllerValue() >= 64); }
                else if (m.isChannelPressure()) engine.aftertouch (m.getChannelPressureValue() / 127.0f);
            }
        }
        renderTo (rc.bufferNumSamples);
        const float g = Decibels::decibelsToGain (volume->getCurrentValue());
        if (std::abs (g - 1.0f) > 1.0e-6f) for (int c = 0; c < jmin (2, buf.getNumChannels()); ++c) buf.applyGain (c, rc.bufferStartSample, rc.bufferNumSamples, g);
        if (mono) for (int i = 0; i < rc.bufferNumSamples; ++i) l[i] = (l[i] + r[i]) * 0.5f;
        voices.store (engine.activeVoices());
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, volV, presetV, arpV);
        for (auto& m : macroV) te::copyPropertiesToCachedValues (v, m);
        for (auto& t : tweakV) te::copyPropertiesToCachedValues (v, t);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
        refresh();
    }
    void valueTreePropertyChanged (ValueTree& v, const Identifier& id) override { te::Plugin::valueTreePropertyChanged (v, id); if (v == state) refresh(); }

    void setPreset (const String& name) { state.setProperty ("preset", name, getUndoManager()); for (auto k : tweakKeys()) state.setProperty (k, 0.0f, nullptr); state.setProperty ("arp", -1, nullptr); }
    String preset() const { return presetV.get(); }
    float getTweak (int i) const { return (float) state.getProperty (tweakKeys()[i], 0.0f); }
    void setTweak (int i, float v) { state.setProperty (tweakKeys()[i], jlimit (-1.0f, 1.0f, v), getUndoManager()); }
    float getMacro (int i) const { return (float) state.getProperty ("macro" + String (i + 1), 0.0f); }
    void setMacro (int i, float v) { state.setProperty ("macro" + String (i + 1), jlimit (0.0f, 1.0f, v), getUndoManager()); }
    bool arpOn() const { const int a = (int) state.getProperty ("arp", -1); return a == 1 || (a < 0 && MaxSynthBank::all()[(size_t) MaxSynthBank::indexOf (presetV.get())].patch.arp.on); }
    void setArp (bool on) { state.setProperty ("arp", on ? 1 : 0, getUndoManager()); }
    int activeVoices() const { return voices.load(); }
    void playPreview (int note, bool on) { if (on) engine.noteOn (note, 0.8f); else engine.noteOff (note); }

    std::unique_ptr<EditorComponent> createEditor() override;

    te::AutomatableParameter::Ptr volume;
    CachedValue<float> volV;
    CachedValue<String> presetV;
    CachedValue<int> arpV;
    std::array<CachedValue<float>, 4> macroV;
    std::array<CachedValue<float>, 8> tweakV;

private:
    maxdsp::synth::Engine engine;
    SpinLock lock; maxdsp::synth::Patch pending; int version = 0, seenVersion = -1;
    std::vector<float> monoR; std::atomic<int> voices { 0 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxSynthPlugin)
};
inline const char* MaxSynthPlugin::xmlTypeName = "MaxSynth";

//==============================================================================
class MaxSynthEditor : public te::Plugin::EditorComponent, private Timer, private TextEditor::Listener
{
public:
    explicit MaxSynthEditor (MaxSynthPlugin& p) : plugin (p)
    {
        setSize (1240, 760); constrainer.setMinimumSize (1040, 640);
        addAndMakeVisible (search); search.setTextToShowWhenEmpty ("Search sounds", MaxLook::faint); search.setFont (FontOptions (UI::fs (13.0f)));
        search.setColour (TextEditor::backgroundColourId, Colour (0xff171718)); search.setColour (TextEditor::textColourId, MaxLook::text);
        search.setColour (TextEditor::outlineColourId, Colours::transparentBlack); search.setColour (TextEditor::focusedOutlineColourId, accent().withAlpha (0.6f));
        search.addListener (this);
        cats = MaxSynthBank::categories(); packs = MaxSynthBank::packs();
        rebuild(); startTimerHz (20);
    }
    ~MaxSynthEditor() override { plugin.playPreview (heldNote, false); }
    bool allowWindowResizing() override                         { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return &constrainer; }
    static Colour accent() { return Colour (0xff00b8ff); }

    void textEditorTextChanged (TextEditor&) override { rebuild(); }

    void resized() override
    {
        auto r = getLocalBounds().toFloat();
        top = r.removeFromTop (54.0f);
        auto t = top.reduced (16.0f, 9.0f);
        powerB = t.removeFromRight (28.0f); t.removeFromRight (10.0f);
        nextB = t.removeFromRight (30.0f); t.removeFromRight (6.0f); prevB = t.removeFromRight (30.0f); t.removeFromRight (10.0f);
        nameR = t.removeFromLeft (jmin (460.0f, t.getWidth()));
        auto body = r.reduced (14.0f, 12.0f);
        right = body.removeFromRight (330.0f); body.removeFromRight (12.0f);
        left = body.removeFromLeft (190.0f); body.removeFromLeft (12.0f);
        auto mid = body;
        searchR = mid.removeFromTop (34.0f); mid.removeFromTop (8.0f);
        search.setBounds (searchR.toNearestInt());
        listR = mid;
    }

    void paint (Graphics& g) override
    {
        using namespace MaxLook;
        g.fillAll (bg); const auto ac = accent();
        g.setColour (line); g.fillRect (top.getX(), top.getBottom() - 1.0f, top.getWidth(), 1.0f);
        g.setColour (text); g.setFont (caps (14.0f, 0.14f)); g.drawText ("MAX SYNTH", top.withTrimmedLeft (0).removeFromRight (top.getWidth() * 0.5f).withTrimmedRight (60.0f), Justification::centredRight);
        cardFill (g, nameR, 10.0f, Colour (0xff070709));
        const auto* cur = currentPreset();
        g.setColour (text); g.setFont (FontOptions (UI::fs (16.5f), Font::bold)); g.drawText (cur ? String (cur->name) : String(), nameR.reduced (16.0f, 0.0f), Justification::centredLeft);
        g.setColour (dim); g.setFont (FontOptions (UI::fs (12.0f)));
        if (cur) g.drawText (String (cur->pack) + "  \xe2\x80\xba  " + String (cur->category), nameR.reduced (16.0f, 0.0f), Justification::centredRight);
        iconButton (g, prevB, Icon::prev, false, ac, 0.0f); iconButton (g, nextB, Icon::next, false, ac, 0.0f);
        iconButton (g, powerB, Icon::power, plugin.isEnabled(), ac, 0.0f);

        // left: categories and packs
        cardFill (g, left, 14.0f, card);
        catR.clear(); packR.clear();
        auto l = left.reduced (8.0f, 10.0f);
        g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("CATEGORY", l.removeFromTop (18.0f).withTrimmedLeft (6.0f), Justification::centredLeft);
        auto row = [&] (const String& label, int count, bool on, Rectangle<float> r)
        {
            if (on) { g.setColour (ac.withAlpha (0.18f)); g.fillRoundedRectangle (r, 7.0f); g.setColour (ac); g.fillRect (r.getX(), r.getY() + 5.0f, 2.0f, r.getHeight() - 10.0f); }
            g.setColour (on ? text : dim); g.setFont (FontOptions (UI::fs (13.0f))); g.drawText (label, r.withTrimmedLeft (10.0f), Justification::centredLeft);
            g.setColour (faint); g.setFont (FontOptions (UI::fs (11.0f))); g.drawText (String (count), r.withTrimmedRight (8.0f), Justification::centredRight);
        };
        auto countCat = [&] (const String& c) { int n = 0; for (auto& p : MaxSynthBank::all()) if (c.isEmpty() || String (p.category) == c) ++n; return n; };
        { auto r = l.removeFromTop (26.0f); catR.push_back (r); row ("All sounds", countCat ({}), catSel.isEmpty(), r); }
        for (auto& c : cats) { auto r = l.removeFromTop (26.0f); catR.push_back (r); row (c, countCat (c), catSel == c, r); }
        l.removeFromTop (10.0f);
        g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("PACK", l.removeFromTop (18.0f).withTrimmedLeft (6.0f), Justification::centredLeft);
        { auto r = l.removeFromTop (26.0f); packR.push_back (r); row ("All packs", (int) MaxSynthBank::all().size(), packSel.isEmpty(), r); }
        for (auto& pk : packs) { auto r = l.removeFromTop (26.0f); packR.push_back (r); int n = 0; for (auto& p : MaxSynthBank::all()) if (String (p.pack) == pk) ++n; row (pk, n, packSel == pk, r); }

        // middle: the sound table
        cardFill (g, listR, 14.0f, card);
        auto lr = listR.reduced (4.0f, 4.0f);
        auto head = lr.removeFromTop (26.0f);
        g.setColour (faint); g.setFont (caps (9.5f, 0.18f));
        g.drawText ("SOUND", head.withTrimmedLeft (18.0f).removeFromLeft (head.getWidth() * 0.42f), Justification::centredLeft);
        g.drawText ("CATEGORY", Rectangle<float> (head.getX() + head.getWidth() * 0.42f, head.getY(), head.getWidth() * 0.2f, head.getHeight()), Justification::centredLeft);
        g.drawText ("PACK", Rectangle<float> (head.getX() + head.getWidth() * 0.62f, head.getY(), head.getWidth() * 0.2f, head.getHeight()), Justification::centredLeft);
        g.drawText ("CHARACTER", Rectangle<float> (head.getX() + head.getWidth() * 0.82f, head.getY(), head.getWidth() * 0.18f - 10.0f, head.getHeight()), Justification::centredLeft);
        rowH = 30.0f; visible = jmax (1, (int) (lr.getHeight() / rowH));
        scroll = jlimit (0, jmax (0, (int) shown.size() - visible), scroll);
        rowsR = lr;
        g.saveState(); g.reduceClipRegion (lr.toNearestInt());
        const String curName = cur ? String (cur->name) : String();
        const auto& bank = MaxSynthBank::all();
        for (int i = 0; i < visible; ++i)
        {
            const int k = scroll + i; if (k >= (int) shown.size()) break;
            const auto& p = bank[(size_t) shown[(size_t) k]];
            auto r = Rectangle<float> (lr.getX(), lr.getY() + i * rowH, lr.getWidth(), rowH);
            const bool on = String (p.name) == curName;
            if (on) { g.setColour (ac.withAlpha (0.16f)); g.fillRect (r); g.setColour (ac); g.fillRect (r.getX(), r.getY(), 2.0f, r.getHeight()); }
            g.setColour (on ? text : Colour (0xffc4c4cc)); g.setFont (FontOptions (UI::fs (13.5f), on ? Font::bold : Font::plain));
            g.drawText (String (p.name), r.withTrimmedLeft (18.0f).removeFromLeft (r.getWidth() * 0.42f), Justification::centredLeft);
            g.setColour (dim); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (String (p.category), Rectangle<float> (r.getX() + r.getWidth() * 0.42f, r.getY(), r.getWidth() * 0.2f, r.getHeight()), Justification::centredLeft);
            g.drawText (String (p.pack), Rectangle<float> (r.getX() + r.getWidth() * 0.62f, r.getY(), r.getWidth() * 0.2f, r.getHeight()), Justification::centredLeft);
            static const uint32 cc[6] = { 0xffff4d2e, 0xffff2d8a, 0xff00d26a, 0xff00b8d4, 0xff2979ff, 0xff7c4dff };   // dark bright active spiky wide dirty
            float x = r.getX() + r.getWidth() * 0.82f;
            for (int c = 0; c < 6; ++c) { g.setColour (p.character[(size_t) c] > 0 ? Colour (cc[c]).withAlpha (0.35f + 0.16f * p.character[(size_t) c]) : Colour (0xff2b3350)); g.fillEllipse (x, r.getCentreY() - 3.5f, 7.0f, 7.0f); x += 12.0f; }
        }
        g.restoreState();
        if (shown.empty()) { g.setColour (dim); g.setFont (FontOptions (UI::fs (13.0f))); g.drawText ("No sound matches.", listR, Justification::centred); }

        // right: macros, shaping, the arpeggiator switch
        cardFill (g, right, 14.0f, card);
        macroR.clear(); tweakR.clear();
        auto rr = right.reduced (14.0f, 12.0f);
        g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("MACROS", rr.removeFromTop (18.0f), Justification::centredLeft);
        static const char* mn[] = { "BRIGHT", "MOTION", "GRIT", "BODY" };
        { auto row4 = rr.removeFromTop (96.0f); const float w = row4.getWidth() / 4.0f; for (int i = 0; i < 4; ++i) { auto a = row4.removeFromLeft (w).reduced (3.0f, 0.0f); macroR.push_back (a); const float v = plugin.getMacro (i); knob (g, a, mn[i], String (roundToInt (v * 100)) + " %", v, Colour (0xff7c4dff), true, 0.0f, dragKind == 0 && dragIdx == i ? 1.0f : 0.0f); } }
        rr.removeFromTop (8.0f); g.setColour (line); g.fillRect (rr.removeFromTop (1.0f)); rr.removeFromTop (10.0f);
        g.setColour (faint); g.drawText ("SHAPE THE SOUND", rr.removeFromTop (18.0f), Justification::centredLeft);
        static const char* tn[] = { "CUTOFF", "RESO", "ATTACK", "RELEASE", "DRIVE", "CHORUS", "DELAY", "REVERB" };
        for (int rowI = 0; rowI < 2; ++rowI)
        {
            auto row4 = rr.removeFromTop (92.0f); const float w = row4.getWidth() / 4.0f;
            for (int c = 0; c < 4; ++c)
            {
                const int i = rowI * 4 + c; auto a = row4.removeFromLeft (w).reduced (3.0f, 0.0f); tweakR.push_back (a);
                const float v = plugin.getTweak (i);
                knob (g, a, tn[i], (v >= 0 ? "+" : "") + String (roundToInt (v * 100)) + " %", v * 0.5f + 0.5f, ac, true, 0.0f, dragKind == 1 && dragIdx == i ? 1.0f : 0.0f);
            }
        }
        rr.removeFromTop (6.0f);
        arpR = rr.removeFromTop (34.0f); const bool arp = plugin.arpOn();
        cardFill (g, arpR, 10.0f, arp ? ac.withAlpha (0.22f) : card2); g.setColour (arp ? text : dim); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (arp ? "Arpeggiator / sequence: on" : "Arpeggiator / sequence: off", arpR, Justification::centred);
        rr.removeFromTop (8.0f);
        auto vr = rr.removeFromTop (22.0f); g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("VOICES", vr.removeFromLeft (80.0f), Justification::centredLeft);
        g.setColour (text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold)); g.drawText (String (plugin.activeVoices()), vr.removeFromLeft (40.0f), Justification::centredLeft);
        g.setColour (faint); g.setFont (caps (9.5f, 0.2f)); g.drawText ("VOLUME", vr.removeFromLeft (70.0f), Justification::centredLeft);
        volR = vr; g.setColour (Colour (0xff2b3350)); g.fillRoundedRectangle (vr.withSizeKeepingCentre (vr.getWidth(), 5.0f), 2.5f);
        const float vf = (plugin.volV.get() + 40.0f) / 52.0f; g.setColour (ac); g.fillRoundedRectangle (vr.withSizeKeepingCentre (vr.getWidth() * vf, 5.0f).withX (vr.getX()), 2.5f);
        // a small piano: click to hear the sound
        auto kb = rr.removeFromBottom (jmin (70.0f, rr.getHeight())); keysR = kb;
        if (kb.getHeight() > 20.0f)
        {
            const int whites = 14; const float w = kb.getWidth() / whites; static const int wn[7] = { 0, 2, 4, 5, 7, 9, 11 };
            for (int i = 0; i < whites; ++i) { const int note = 48 + (i / 7) * 12 + wn[i % 7]; g.setColour (note == heldNote ? ac : Colour (0xffaeb9de)); g.fillRoundedRectangle (kb.getX() + i * w + 0.5f, kb.getY(), w - 1.0f, kb.getHeight(), 2.0f); }
            for (int i = 0; i < whites - 1; ++i) if (i % 7 != 2 && i % 7 != 6) { g.setColour (Colour (0xff0a0c12)); g.fillRoundedRectangle (kb.getX() + (i + 1) * w - w * 0.3f, kb.getY(), w * 0.6f, kb.getHeight() * 0.6f, 2.0f); }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto p = e.position; auto& um = plugin.edit.getUndoManager();
        if (powerB.contains (p)) { plugin.setEnabled (! plugin.isEnabled()); repaint(); return; }
        if (prevB.contains (p)) { step (-1); return; }
        if (nextB.contains (p)) { step (1); return; }
        for (size_t i = 0; i < catR.size(); ++i) if (catR[i].contains (p)) { catSel = i == 0 ? String() : cats[(int) i - 1]; scroll = 0; rebuild(); return; }
        for (size_t i = 0; i < packR.size(); ++i) if (packR[i].contains (p)) { packSel = i == 0 ? String() : packs[(int) i - 1]; scroll = 0; rebuild(); return; }
        if (rowsR.contains (p)) { const int k = scroll + (int) ((p.y - rowsR.getY()) / rowH); if (k >= 0 && k < (int) shown.size()) { um.beginNewTransaction ("Max Synth: sound"); plugin.setPreset (String (MaxSynthBank::all()[(size_t) shown[(size_t) k]].name)); repaint(); } return; }
        if (arpR.contains (p)) { um.beginNewTransaction ("Max Synth: arpeggiator"); plugin.setArp (! plugin.arpOn()); repaint(); return; }
        if (volR.contains (p.translated (0.0f, 0.0f)) || volR.expanded (0.0f, 8.0f).contains (p)) { um.beginNewTransaction ("Max Synth: volume"); dragKind = 2; mouseDrag (e); return; }
        for (size_t i = 0; i < macroR.size(); ++i) if (macroR[i].contains (p)) { if (e.getNumberOfClicks() > 1) { plugin.setMacro ((int) i, 0.0f); repaint(); return; } dragKind = 0; dragIdx = (int) i; dragStart = plugin.getMacro ((int) i); um.beginNewTransaction ("Max Synth: macro"); return; }
        for (size_t i = 0; i < tweakR.size(); ++i) if (tweakR[i].contains (p)) { if (e.getNumberOfClicks() > 1) { plugin.setTweak ((int) i, 0.0f); repaint(); return; } dragKind = 1; dragIdx = (int) i; dragStart = plugin.getTweak ((int) i); um.beginNewTransaction ("Max Synth: shape"); return; }
        if (keysR.contains (p) && keysR.getHeight() > 20.0f) { const int whites = 14; const int wi = jlimit (0, whites - 1, (int) ((p.x - keysR.getX()) / (keysR.getWidth() / whites))); static const int wn[7] = { 0, 2, 4, 5, 7, 9, 11 }; heldNote = 48 + (wi / 7) * 12 + wn[wi % 7]; plugin.playPreview (heldNote, true); repaint(); }
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (dragKind == 0) { plugin.setMacro (dragIdx, dragStart - e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 800.0f : 200.0f)); repaint(); }
        else if (dragKind == 1) { plugin.setTweak (dragIdx, dragStart - e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 400.0f : 100.0f)); repaint(); }
        else if (dragKind == 2) { const float f = jlimit (0.0f, 1.0f, (e.position.x - volR.getX()) / jmax (1.0f, volR.getWidth())); plugin.volV = -40.0f + f * 52.0f; repaint(); }
    }
    void mouseUp (const MouseEvent&) override { dragKind = -1; if (heldNote >= 0) { plugin.playPreview (heldNote, false); heldNote = -1; repaint(); } }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (listR.contains (e.position)) { scroll -= (int) std::lround (w.deltaY * 6.0f); repaint(); } }

private:
    const maxdsp::synth::Preset* currentPreset() const { const auto& b = MaxSynthBank::all(); return b.empty() ? nullptr : &b[(size_t) MaxSynthBank::indexOf (plugin.preset())]; }
    void rebuild()
    {
        shown.clear(); const auto& b = MaxSynthBank::all(); const auto q = search.getText().trim().toLowerCase();
        for (size_t i = 0; i < b.size(); ++i)
        {
            const auto& p = b[i];
            if (catSel.isNotEmpty() && String (p.category) != catSel) continue;
            if (packSel.isNotEmpty() && String (p.pack) != packSel) continue;
            if (q.isNotEmpty() && ! (String (p.name) + " " + p.tags + " " + p.category + " " + p.pack).toLowerCase().contains (q)) continue;
            shown.push_back ((int) i);
        }
        repaint();
    }
    void step (int d)
    {
        if (shown.empty()) return; int at = 0; const auto n = plugin.preset();
        for (size_t i = 0; i < shown.size(); ++i) if (String (MaxSynthBank::all()[(size_t) shown[i]].name) == n) at = (int) i;
        at = (at + d + (int) shown.size()) % (int) shown.size();
        plugin.edit.getUndoManager().beginNewTransaction ("Max Synth: sound"); plugin.setPreset (String (MaxSynthBank::all()[(size_t) shown[(size_t) at]].name)); repaint();
    }
    void timerCallback() override { if (plugin.activeVoices() > 0 || wasActive) { wasActive = plugin.activeVoices() > 0; repaint (right.toNearestInt()); } }

    MaxSynthPlugin& plugin; ComponentBoundsConstrainer constrainer; TextEditor search;
    StringArray cats, packs; String catSel, packSel; std::vector<int> shown;
    Rectangle<float> top, nameR, prevB, nextB, powerB, left, right, searchR, listR, rowsR, arpR, volR, keysR;
    std::vector<Rectangle<float>> catR, packR, macroR, tweakR;
    int scroll = 0, visible = 10, dragKind = -1, dragIdx = 0, heldNote = -1; float rowH = 30.0f, dragStart = 0; bool wasActive = false;
};
inline std::unique_ptr<te::Plugin::EditorComponent> MaxSynthPlugin::createEditor() { return std::make_unique<MaxSynthEditor> (*this); }
