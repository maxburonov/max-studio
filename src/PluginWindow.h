#pragma once
#include "Common.h"
#include "ChannelEQ.h"
#include "PerfLog.h"
#include "PluginThumbs.h"
#include "JobProgress.h"
#include "MaxLook.h"

//==============================================================================
// Generic editor for Tracktion built-in plugins (they have no GUI of their own)
// an editor of ours for a plug-in that has none of its own (the Drum Kit on Tracktion's sampler): set at start-up (Main.cpp)
inline std::function<std::unique_ptr<te::Plugin::EditorComponent> (te::Plugin&)>& customEditorHook()
{
    static std::function<std::unique_ptr<te::Plugin::EditorComponent> (te::Plugin&)> f;
    return f;
}

struct InternalPluginEditor : public te::Plugin::EditorComponent, private Timer
{
    InternalPluginEditor (te::Plugin& p) : plugin (p)
    {
        makeRows();
        startTimer (500);
    }

    // (2026-12-26, dsp-20) a rack module changed or the plug-in reloaded while this is open: the sliders are made again, for the new parameters
    // (2026-12-26, app6-12) of Max EQ only the bands that are there: the knobs of the 24 - n others did nothing
    juce::Array<te::AutomatableParameter*> shownParams() const
    {
        auto all = plugin.getAutomatableParameters();
        if (auto* eq = dynamic_cast<ChannelEQPlugin*> (&plugin))
            for (int b = 0; b < ChannelEQ::numBands; ++b)
                if (const auto& q = eq->params[(size_t) b]; ! eq->values[(size_t) b].used.get())
                    for (auto* x : { q.on.get(), q.freq.get(), q.gain.get(), q.q.get(), q.slope.get(), q.threshold.get(), q.range.get() }) all.removeFirstMatchingValue (x);
        return all;
    }
    void makeRows()
    {
        rows.clear(); made.clear();
        for (auto param : shownParams())
        {
            made.add (param);
            addAndMakeVisible (rows.add (new Row (*param)));
        }
        setSize (jmax (380, getWidth()), jmax (60, rows.size() * 34 + 16));
        resized();
    }
    void timerCallback() override
    {
        if (isMouseButtonDown (true)) return;
        const auto now = shownParams(); bool same = now.size() == made.size();
        for (int i = 0; same && i < now.size(); ++i) same = now[i] == made[i].get();
        if (! same) makeRows();
    }

    bool allowWindowResizing() override                 { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override { g.fillAll (P().bg1); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        for (auto* row : rows)
            row->setBounds (r.removeFromTop (34));
    }

    struct Row : public Component, private te::AutomatableParameter::Listener
    {
        struct Change : public UndoableAction             // (2026-12-26, c7-12) found by its ID: the parameters are made again by "Reload"
        {
            Change (te::Plugin& p, String i, float o, float n) : plugin (&p), id (std::move (i)), oldV (o), newV (n) {}
            bool perform() override { return set (newV); }
            bool undo() override    { return set (oldV); }
            bool set (float v) { if (auto prm = plugin->getAutomatableParameterByID (id)) prm->setParameter (v, sendNotification); return true; }     // (not there now: the rest of Undo goes on)
            te::Plugin::Ptr plugin; const String id; const float oldV, newV;
        };
        float before = 0;
        Row (te::AutomatableParameter& p) : hold (&p), param (p)
        {
            addAndMakeVisible (label);
            addAndMakeVisible (slider);
            label.setText (param.getParameterName(), dontSendNotification);
            label.setColour (Label::textColourId, P().text2);
            auto range = param.getValueRange();
            slider.setSliderStyle (Slider::LinearHorizontal);
            slider.setTextBoxStyle (Slider::TextBoxRight, false, 70, 20);
            slider.setRange (range.getStart(), range.getEnd(), 0.0);
            slider.setValue (param.getCurrentValue(), dontSendNotification);
            slider.onValueChange = [this] { param.setParameter ((float) slider.getValue(), sendNotification); };
            slider.textFromValueFunction = [this] (double) { return param.getCurrentValueAsString(); };
            // (2026-12-26, plugins-14) a typed text is read the way the value is shown ("-12 dB", "25 %"), not as 0..1
            slider.valueFromTextFunction = [this] (const String& t) { return (double) param.stringToValue (t); };
            // (2026-12-26, c7-12) the slider tells this for every move of the wheel and for a typed value too: a run of the wheel is one step
            slider.onDragStart = [this]
            {
                auto* pl = param.getPlugin(); if (pl == nullptr) return;
                const auto name = pl->getName() + ": " + param.getParameterName();
                if (slider.isMouseButtonDown()) MaxUndo::begin (*pl, name); else MaxWheel::step (*pl, &slider, name);
                before = param.getCurrentValue();
            };
            // (c7-12) an outside plug-in's own parameters are not in the project's state: Undo took back whatever was done before instead
            slider.onDragEnd = [this]
            {
                auto* ext = dynamic_cast<te::ExternalPlugin*> (param.getPlugin());
                if (ext == nullptr || &param == ext->wetGain.get() || &param == ext->dryGain.get()) return;
                if (const float now = param.getCurrentValue(); std::abs (now - before) > 1.0e-6f)
                    ext->edit.getUndoManager().perform (new Change (*ext, param.paramID, before, now));
            };
            param.addListener (this);
        }
        ~Row() override { param.removeListener (this); }
        void resized() override
        {
            auto r = getLocalBounds();
            label.setBounds (r.removeFromLeft (130));
            slider.setBounds (r);
        }
        void curveHasChanged (te::AutomatableParameter&) override {}
        void currentValueChanged (te::AutomatableParameter&) override
        {
            slider.setValue (param.getCurrentValue(), dontSendNotification);
        }
        te::AutomatableParameter::Ptr hold;            // (a rack module changed while this is open)
        te::AutomatableParameter& param;
        Label label;
        Slider slider;
    };

    te::Plugin& plugin;
    OwnedArray<Row> rows;
    ReferenceCountedArray<te::AutomatableParameter> made;
};

//==============================================================================
// Strip on top of every plugin window: Side Chain source (one click, any track)
// and Bypass. The plugin's own editor sits below it.
//==============================================================================
// Plugin presets (Max Studio's own, for any VST3 / AU / built-in-hosted plugin): saved as small XML files in
// app-data/Presets/<plugin>/. "_default" is the one a NEW instance of that plugin opens with.
namespace PluginPresets
{
    inline String keyOf (const PluginDescription& d) { return File::createLegalFileName (d.manufacturerName + " - " + d.name).trim(); }
    inline File dirFor (const PluginDescription& d)
    {
        auto dir = Settings::appDataDir().getChildFile ("Presets").getChildFile (keyOf (d));
        dir.createDirectory();
        return dir;
    }
    inline File defaultFile (const PluginDescription& d) { return dirFor (d).getChildFile ("_default.maxpreset"); }
    inline Array<File> list (const PluginDescription& d)
    {
        Array<File> out;
        for (auto& f : dirFor (d).findChildFiles (File::findFiles, false, "*.maxpreset"))
            if (! f.getFileName().startsWith ("_")) out.add (f);
        out.sort();
        return out;
    }
    // the plugin's whole state (what the edit stores), base64
    inline String stateOf (te::ExternalPlugin& p)
    {
        const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);      // (2026-12-26, session-26: saving a preset emptied Redo)
        p.flushPluginStateToValueTree();
        return p.state.getProperty (te::IDs::state).toString();
    }
    inline bool save (te::ExternalPlugin& p, const File& f)
    {
        XmlElement x ("MAXPRESET");
        x.setAttribute ("plugin", p.getName());
        x.setAttribute ("state", stateOf (p));
        x.setAttribute ("version", (int) p.state.getProperty ("maxVersion", 0));
        if (p.wetGain != nullptr) x.setAttribute ("wet", p.wetGain->getCurrentValue());
        if (p.dryGain != nullptr) x.setAttribute ("dry", p.dryGain->getCurrentValue());
        return x.writeTo (f);
    }
    inline String stateFromFile (const File& f)
    {
        if (auto x = parseXML (f)) return x->getStringAttribute ("state");
        return {};
    }
    inline bool load (te::ExternalPlugin& p, const File& f)
    {
        auto x = parseXML (f);
        if (x == nullptr) return false;
        MemoryBlock mb;
        if (! mb.fromBase64Encoding (x->getStringAttribute ("state")) || mb.getSize() == 0) return false;
        if (auto* pi = p.getAudioPluginInstance()) pi->setStateInformation (mb.getData(), (int) mb.getSize());
        p.syncDualMono();                                    // (2026-12-26, plugins-28: a mono plug-in's right side too)
        // (plugins-2) a preset with its MIX, saved before the dry part waited for the latency, keeps its sound
        if (x->hasAttribute ("dry") && x->getDoubleAttribute ("dry") > 0.0001)
        {
            if (x->getIntAttribute ("version", 0) >= 1) p.state.setProperty ("maxVersion", 1, &p.edit.getUndoManager());
            else p.state.removeProperty ("maxVersion", &p.edit.getUndoManager());
        }
        if (p.wetGain != nullptr && x->hasAttribute ("wet")) p.wetGain->setParameter ((float) x->getDoubleAttribute ("wet"), sendNotification);
        if (p.dryGain != nullptr && x->hasAttribute ("dry")) p.dryGain->setParameter ((float) x->getDoubleAttribute ("dry"), sendNotification);
        p.flushPluginStateToValueTree();
        return true;
    }
}

// (2026-12-24) a preset, a reset or pasted settings: Undo gives the plug-in its whole state back (only the text kept
// in the project went back before - the sound stayed new)
struct PluginStateUndo
{
    struct Change : public UndoableAction
    {
        Change (te::Plugin::Ptr p, MemoryBlock b, MemoryBlock a) : plugin (std::move (p)), before (std::move (b)), after (std::move (a)) {}
        bool perform() override { if (first) { first = false; return true; } return give (after); }
        bool undo() override    { return give (before); }
        bool give (const MemoryBlock& mb)
        {
            if (auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                if (auto* pi = ext->getAudioPluginInstance()) { pi->setStateInformation (mb.getData(), (int) mb.getSize()); ext->syncDualMono(); return true; }
            return true;                    // (a plug-in that is not loaded now: the text in the project goes back)
        }
        int getSizeInUnits() override { return (int) ((before.getSize() + after.getSize()) / 64 + 10); }
        te::Plugin::Ptr plugin; MemoryBlock before, after; bool first = true;
    };
    // `change` does the work; one Undo step named "<plug-in>: <what>"
    static void run (te::ExternalPlugin& ext, const String& what, const std::function<void()>& change)
    {
        auto* pi = ext.getAudioPluginInstance();
        if (pi == nullptr) { change(); return; }
        MemoryBlock before, after;
        pi->getStateInformation (before);
        auto& um = ext.edit.getUndoManager();
        MaxUndo::begin (ext, ext.getName() + ": " + what);
        change();
        ext.syncDualMono();
        pi->getStateInformation (after);
        if (before != after) um.perform (new Change (&ext, before, after));
        { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true); ext.flushPluginStateToValueTree(); }
    }
};

void showGenericControls (te::Plugin::Ptr plugin);     // (below, after GenericPluginPanel)

class PluginFrame : public Component, private Timer, private AudioProcessorListener
{
public:
    static constexpr int headerH = 48;
    // set by the main window: open an automation lane for a parameter, and the parameter moved last
    static inline std::function<void (te::AutomatableParameter::Ptr)> automateParam;
    static inline std::function<te::AutomatableParameter::Ptr()> lastTouchedParam;

    PluginFrame (te::Plugin& p, Component& ed) : plugin (p), editor (ed), ext (dynamic_cast<te::ExternalPlugin*> (&p))
    {
        addAndMakeVisible (editor);
        for (auto* b : { &power, &trackB, &presetB, &prevB, &nextB, &starB, &aB, &bB, &copyB, &undoB, &redoB, &scB, &latB, &autoB, &pinB, &moreB })
            addAndMakeVisible (b);
        moreB.onClick = [this] { showMoreMenu(); };
        moreB.setTooltip ("More: generic controls, copy / paste settings, randomize, rename, reload");
        power.onClick = [this] { plugin.setEnabled (! plugin.isEnabled()); repaint(); };
        power.setTooltip ("Bypass: the plug-in is skipped while off");
        trackB.onClick = [this] { showTrackMenu(); };
        trackB.setTooltip ("The track and slot of this plug-in: click to open another plug-in of the track");
        presetB.onClick = [this] { showPresetMenu(); };
        presetB.setTooltip ("Presets: your own and factory ones, Save, Set as default (a dot: changed since it was loaded)");
        prevB.onClick = [this] { stepPreset (-1); };
        nextB.onClick = [this] { stepPreset (1); };
        prevB.setTooltip ("Previous preset"); nextB.setTooltip ("Next preset");
        starB.onClick = [this] { toggleFavourite(); };
        starB.setTooltip ("Favourite preset: favourites come first in the preset menu");
        aB.onClick = [this] { goAB (0); };
        bB.onClick = [this] { goAB (1); };
        copyB.onClick = [this] { copyAB(); };
        aB.setTooltip ("A / B: compare two settings (the other one is remembered)"); bB.setTooltip (aB.getTooltip());
        copyB.setTooltip ("Copy the settings you hear into the other slot (A to B, or B to A)");
        undoB.onClick = [this] { if (undoIsOurs (false)) plugin.edit.getUndoManager().undo(); updateLabels(); };
        redoB.onClick = [this] { if (undoIsOurs (true)) plugin.edit.getUndoManager().redo(); updateLabels(); };
        scB.onClick = [this] { showSidechainMenu(); };
        autoB.onClick = [this] { showAutomateMenu(); };
        autoB.setTooltip ("Automate: open an automation lane for a parameter (the one you moved last first)");
        pinB.onClick = [this] { setPinned (! isPinned()); };
        pinB.setTooltip ("Keep on top: the window stays over every other window, even other apps");
        latB.setTooltip ("Latency");
        const bool hasPresets = ext != nullptr;
        for (auto* b : { &presetB, &prevB, &nextB, &starB, &aB, &bB, &copyB }) b->setVisible (hasPresets);
        scB.setVisible (plugin.canSidechain());
        latB.setVisible (ext != nullptr);
        if (ext != nullptr && ! ext->isSynth() && ext->wetGain != nullptr && ext->dryGain != nullptr)
        {
            addAndMakeVisible (mix);
            mix.value = ext->wetGain->getCurrentValue();
            mix.onStart = [this] { MaxUndo::begin (plugin, plugin.getName() + ": mix"); };
            mix.onWheel = [this] { MaxWheel::step (plugin, &mix, plugin.getName() + ": mix"); };
            mix.onChange = [this] (float m)
            {
                ext->wetGain->setParameter (m, sendNotification);
                ext->dryGain->setParameter (1.0f - m, sendNotification);
            };
            mix.setTooltip ("Dry / wet: drag or scroll (Shift = fine); double-click = 100% wet");
        }
        if (ext != nullptr) if (auto* pi = ext->getAudioPluginInstance()) { instance = pi; pi->addListener (this); }
        restoreAB();
        updateLabels();
        startTimerHz (4);
        setSize (jmax (editor.getWidth(), minWidth), editor.getHeight() + headerH);
    }
    ~PluginFrame() override
    {
        // (after "Reload plug-in" the old instance is gone: only the one we listen to is told)
        if (instance != nullptr && ext != nullptr && ext->getAudioPluginInstance() == instance) instance->removeListener (this);
    }

    static constexpr int minWidth = 380;          // (the header gets compact down to this; a narrower plugin GUI sits centred)

    // the window stays over every window (the plugin's own state keeps it, so it opens pinned again)
    bool isPinned() const { return (bool) plugin.state.getProperty ("maxPinned", false); }
    void setPinned (bool on) { plugin.state.setProperty ("maxPinned", on, nullptr); pinB.repaint(); }

    // ---- colours: the header has the main window's top-bar colour; cyan and violet are the accents
    static bool grey()          { return ThemeManager::get().isLogicTheme(); }
    static Colour cyan()        { return grey() ? Colour (0xff0a9fd6) : P().accent2; }
    static Colour violet()      { return grey() ? Colour (0xff6a4ff0) : P().accent; }
    static Colour groupFill()   { return grey() ? Colour (0xffb3b3b3) : Colour (0xff1d1d1d); }
    static Colour groupLine()   { return grey() ? Colour (0xff7d7d7d) : Colour (0xff3a3a3a); }
    static Colour fieldFill()   { return grey() ? Colour (0xffc4c4c4) : Colour (0xff353535); }
    static Colour ink()         { return P().topText; }
    static Colour dim()         { return grey() ? Colour (0xff3d3d3d) : Colour (0xff868686); }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().removeFromTop (headerH).toFloat();
        g.setColour (P().topBar); g.fillRect (r);
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRect (r.removeFromBottom (1.0f));
        for (auto gr : groups)
        {
            auto f = gr.toFloat().reduced (0.5f);
            g.setColour (groupFill()); g.fillRoundedRectangle (f, 9.0f);
            g.setColour (groupLine()); g.drawRoundedRectangle (f, 9.0f, 1.0f);
        }
        if (! sepX.isEmpty()) { g.setColour (groupLine()); g.fillRect (sepX); }
    }

    // The header fits the plugin's own width (a narrow plugin gets a compact header, not a wide empty window).
    // What does not fit goes, in this order, into the "..." menu: the track chip, latency, undo / redo, automate +
    // keep on top, the favourite star, A->B copy; then the side-chain chip and the mix knob get compact, then the
    // preset arrows go and the preset name gets narrower.
    // the editors of our own plug-ins that draw a power switch (power) / an undo-redo pair (! power) of their own
    static bool editorDrawsOwn (te::Plugin& p, bool power)
    {
        static const StringArray withPower { "MaxChannelEQ", "MaxAType", "MaxBreath", "MaxCompressor", "MaxGBus", "MaxGlow", "MaxVirtualMixRack",
                                             "MaxRemixFX", "MaxSampler", "MaxTape", "MaxVoice", "MaxVerb" };      // (2026-12-26, design-37: Max Verb had two of each)
        static const StringArray withUndo  { "MaxChannelEQ", "MaxAType", "MaxBreath", "MaxCompressor", "MaxGBus", "MaxGlow", "MaxVirtualMixRack",
                                             "MaxRemixFX", "MaxSampler", "MaxTape", "MaxVerb" };
        return (power ? withPower : withUndo).contains (p.getPluginType());
    }
    struct Fit { bool track = true, lat = true, undo = true, autoPin = true, star = true, copy = true, scFull = true, mixFull = true, arrows = true; int level = 0; };
    Fit fit;
    static constexpr int fitLevels = 10;
    static Fit fitFor (int level)
    {
        Fit f; f.level = level;
        if (level >= 1) f.track = false;
        if (level >= 2) f.lat = false;
        if (level >= 3) f.undo = false;
        if (level >= 4) f.autoPin = false;
        if (level >= 5) f.star = false;
        if (level >= 6) f.copy = false;
        if (level >= 7) f.scFull = false;
        if (level >= 8) f.mixFull = false;
        if (level >= 9) f.arrows = false;
        return f;
    }
    static constexpr int bw = 26, gap = 8, nameFull = 130, nameMin = 64, scCompactW = 58, mixCompactW = 34;
    int trackChipW() const { return jlimit (110, 230, GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.0f), Font::bold), trackB.label + trackB.sub) + 46); }
    static int chipW (const String& label, const char* pre, int lo, int hi)
    {
        return jlimit (lo, hi, GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f), Font::bold), label)
                               + GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f)), String (CharPointer_UTF8 (pre))) + 32);
    }
    // the header's width at one level, with the preset name at nameW
    int neededWidth (const Fit& f, int nameW) const
    {
        const bool hasPresets = ext != nullptr;
        int w = 20 + 34 + gap;                                                    // margins, power
        if (f.track && plugin.getOwnerTrack() != nullptr) w += trackChipW() + gap;
        if (hasPresets)
        {
            w += (f.arrows ? 2 * (bw + 2) : 0) + (f.star ? bw + 2 : 0) + nameW + 8 + gap;
            w += 2 * bw + 2 + (f.copy ? 2 + 40 : 0) + 8 + gap;
        }
        if (f.undo) w += 2 * bw + 2 + 8 + gap;
        w += (f.autoPin ? 3 * bw + 4 : bw) + 8 + gap;
        if (mix.isVisible()) w += (f.mixFull ? 78 : mixCompactW) + 1 + 2 * gap;
        if (f.lat && ext != nullptr) w += chipW (latB.label, "\xe2\x97\xb7", 70, 120) + 6;
        if (scB.isVisible()) w += (f.scFull ? chipW (scB.label, "\xe2\x87\xa2 SC", 96, 180) : scCompactW) + 6;
        return w;
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int W = getWidth();
        const bool hasPresets = ext != nullptr;
        fit = fitFor (fitLevels - 1);
        for (int lv = 0; lv < fitLevels; ++lv)
            if (neededWidth (fitFor (lv), nameFull) <= W) { fit = fitFor (lv); break; }
        const int nameW = jmax (nameMin, jmin (nameFull + 130, nameFull + W - neededWidth (fit, nameFull)));

        auto h = r.removeFromTop (headerH).reduced (10, 7);          // 34 px tall
        groups.clear(); sepX = {};
        auto group = [this] (Rectangle<int> area) { groups.add (area); return area.reduced (4, 4); };

        // right side first: [automate pin more] | mix | latency | side chain
        autoB.setVisible (fit.autoPin); pinB.setVisible (fit.autoPin);
        {
            auto gr = group (h.removeFromRight ((fit.autoPin ? 3 * bw + 4 : bw) + 8));
            if (fit.autoPin) for (auto* b : { &autoB, &pinB }) { b->setBounds (gr.removeFromLeft (bw)); gr.removeFromLeft (2); }
            moreB.setBounds (gr.removeFromLeft (bw));
            h.removeFromRight (gap);
        }
        mix.compact = ! fit.mixFull;
        if (mix.isVisible()) { sepX = h.removeFromRight (1).withSizeKeepingCentre (1, 22); h.removeFromRight (gap); mix.setBounds (h.removeFromRight (fit.mixFull ? 78 : mixCompactW)); h.removeFromRight (gap); }
        auto chip = [&] (HeaderButton& b, int w) { b.setBounds (h.removeFromRight (w).withSizeKeepingCentre (w, 26)); h.removeFromRight (6); };
        if (ext != nullptr) latB.setVisible (fit.lat);
        if (latB.isVisible()) chip (latB, chipW (latB.label, "\xe2\x97\xb7", 70, 120));
        scB.compact = ! fit.scFull;
        if (scB.isVisible())  chip (scB, fit.scFull ? chipW (scB.label, "\xe2\x87\xa2 SC", 96, 180) : scCompactW);

        // left: power | track | presets | A B copy | undo redo
        power.setVisible (! editorDrawsOwn (plugin, true));
        if (power.isVisible()) { power.setBounds (h.removeFromLeft (34)); h.removeFromLeft (gap); }
        trackB.setVisible (fit.track && plugin.getOwnerTrack() != nullptr);
        if (trackB.isVisible()) { trackB.setBounds (group (h.removeFromLeft (trackChipW())).expanded (4, 4).reduced (1)); h.removeFromLeft (gap); }
        prevB.setVisible (hasPresets && fit.arrows); nextB.setVisible (hasPresets && fit.arrows);
        starB.setVisible (hasPresets && fit.star); copyB.setVisible (hasPresets && fit.copy);
        if (hasPresets)
        {
            auto gr = group (h.removeFromLeft ((fit.arrows ? 2 * (bw + 2) : 0) + (fit.star ? bw + 2 : 0) + nameW + 8));
            if (fit.arrows) { prevB.setBounds (gr.removeFromLeft (bw)); gr.removeFromLeft (2); }
            if (fit.star) { starB.setBounds (gr.removeFromRight (bw)); gr.removeFromRight (2); }
            if (fit.arrows) { nextB.setBounds (gr.removeFromRight (bw)); gr.removeFromRight (2); }
            presetB.setBounds (gr);
            h.removeFromLeft (gap);
            auto ab = group (h.removeFromLeft (2 * bw + 2 + (fit.copy ? 2 + 40 : 0) + 8));
            aB.setBounds (ab.removeFromLeft (bw)); ab.removeFromLeft (2); bB.setBounds (ab.removeFromLeft (bw));
            if (fit.copy) { ab.removeFromLeft (2); copyB.setBounds (ab); }
            h.removeFromLeft (gap);
        }
        // (2026-11-14, review DS2) our own editors draw their power / undo themselves: the header ones go (two power
        // buttons and two undo pairs side by side read as different things)
        const bool ownUndo = editorDrawsOwn (plugin, false);
        undoB.setVisible (fit.undo && ! ownUndo); redoB.setVisible (fit.undo && ! ownUndo);
        if (fit.undo && ! ownUndo)
        {
            auto gr = group (h.removeFromLeft (2 * bw + 2 + 8));
            undoB.setBounds (gr.removeFromLeft (bw)); gr.removeFromLeft (2); redoB.setBounds (gr.removeFromLeft (bw));
        }
        // the plugin's own GUI keeps its size, centred when the header is wider
        editor.setBounds (r.withSizeKeepingCentre (editor.getWidth(), r.getHeight()).withY (headerH));
        repaint (0, 0, getWidth(), headerH);
    }

    void childBoundsChanged (Component* c) override
    {
        if (c == &editor)
        {
            auto w = jmax (editor.getWidth(), minWidth), hgt = editor.getHeight() + headerH;
            if (getWidth() != w || getHeight() != hgt) setSize (w, hgt);
        }
    }

private:
    // ---- header buttons, drawn to match the app
    struct HeaderButton : public Button
    {
        enum Kind { power, text, arrowL, arrowR, ab, sidechain, track, star, undo, redo, automate, pin, more, latency, copy } kind;
        String label, sub;
        std::function<bool()> lit, enabledFn;
        std::function<Colour()> dot;
        bool modified = false, compact = false;         // compact: the side-chain chip shows only "SC" and a dot
        HeaderButton (Kind k, String l = {}) : Button (l), kind (k), label (std::move (l)) {}
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = lit && lit();
            const bool en = enabledFn ? enabledFn() : true;
            const auto ink = PluginFrame::ink(), dim = PluginFrame::dim();
            if (kind == power)
            {
                auto col = on ? PluginFrame::violet() : dim;
                auto c = r.reduced (1.0f);
                g.setColour (col);
                g.fillEllipse (c.reduced (1.5f));
                if (over) { g.setColour (Colours::white.withAlpha (0.12f)); g.fillEllipse (c.reduced (1.5f)); }
                auto ir = c.reduced (10.0f);
                Path p; p.addCentredArc (ir.getCentreX(), ir.getCentreY(), ir.getWidth() / 2, ir.getHeight() / 2, 0, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
                g.setColour (on ? Colours::white : Colours::white.withAlpha (0.8f));
                g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
                g.drawLine (ir.getCentreX(), ir.getY() - 1.5f, ir.getCentreX(), ir.getCentreY() - 0.5f, 2.0f);
                return;
            }
            if (kind == sidechain || kind == latency)                  // round chips
            {
                g.setColour (PluginFrame::groupFill()); g.fillRoundedRectangle (r, r.getHeight() / 2);
                g.setColour (over && kind == sidechain ? PluginFrame::cyan().withAlpha (0.7f) : PluginFrame::groupLine()); g.drawRoundedRectangle (r, r.getHeight() / 2, 1.0f);
                auto tr = r.reduced (10.0f, 0.0f);
                g.setFont (FontOptions (UI::fs (11.0f)));
                g.setColour (dim);
                if (kind == sidechain && compact)
                {
                    // "SC" and a dot: cyan = a track feeds the side chain, hollow = off (the source is in the tooltip)
                    g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                    g.setColour (on ? (PluginFrame::grey() ? Colour (0xff005f82) : PluginFrame::cyan()) : dim);
                    g.drawText ("SC", tr.withTrimmedRight (12.0f), Justification::centred, false);
                    auto d = Rectangle<float> (tr.getRight() - 9.0f, r.getCentreY() - 3.5f, 7.0f, 7.0f);
                    if (on) { g.setColour (PluginFrame::cyan()); g.fillEllipse (d); }
                    else { g.setColour (dim); g.drawEllipse (d.reduced (0.5f), 1.2f); }
                    return;
                }
                auto pre = kind == sidechain ? String (CharPointer_UTF8 ("\xe2\x87\xa2 SC")) : String (CharPointer_UTF8 ("\xe2\x97\xb7"));
                auto pw = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f)), pre) + 6.0f;
                g.drawText (pre, tr.removeFromLeft (pw), Justification::centredLeft, false);
                g.setColour (kind == sidechain && ! on ? dim : (PluginFrame::grey() ? Colour (0xff005f82) : PluginFrame::cyan()));   // (darker on the light grey)
                g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (label, tr, Justification::centredLeft, true);
                return;
            }
            if (kind == track)
            {
                if (over) { g.setColour (ink.withAlpha (0.06f)); g.fillRoundedRectangle (r, 8.0f); }
                auto tr = r.reduced (8.0f, 0.0f);
                auto sw = tr.removeFromLeft (8.0f).withSizeKeepingCentre (8.0f, 20.0f);
                g.setColour (dot ? dot() : dim); g.fillRoundedRectangle (sw, 2.5f);
                tr.removeFromLeft (8.0f);
                auto ch = tr.removeFromRight (10.0f);
                Path t; t.addTriangle (ch.getX() + 1, ch.getCentreY() - 2, ch.getRight() - 1, ch.getCentreY() - 2, ch.getCentreX(), ch.getCentreY() + 3);
                g.setColour (dim); g.fillPath (t);
                AttributedString a; a.append (label, FontOptions (UI::fs (12.5f), Font::bold), ink); a.append (sub, FontOptions (UI::fs (11.5f)), dim);
                a.setJustification (Justification::centredLeft); a.setWordWrap (AttributedString::none);
                TextLayout l; l.createLayout (a, 1000.0f);
                Graphics::ScopedSaveState ss (g); g.reduceClipRegion (tr.toNearestInt());
                l.draw (g, tr.withTrimmedRight (-1000.0f));
                return;
            }
            // flat buttons inside a group
            const bool accentOn = on && (kind == ab || kind == pin);
            if (accentOn) { g.setColour (PluginFrame::cyan()); g.fillRoundedRectangle (r, 6.0f); }
            else if (kind == text) { g.setColour (PluginFrame::fieldFill().brighter (over ? 0.06f : 0.0f)); g.fillRoundedRectangle (r, 6.0f); }
            else if (over || down) { g.setColour (ink.withAlpha (down ? 0.16f : 0.09f)); g.fillRoundedRectangle (r, 6.0f); }
            const auto col = accentOn ? Colours::white : (en ? ink : ink.withAlpha (0.35f));
            g.setColour (col);
            auto cx = r.getCentreX(), cy = r.getCentreY();
            const PathStrokeType st (1.6f, PathStrokeType::curved, PathStrokeType::rounded);
            switch (kind)
            {
                case arrowL: case arrowR:
                {
                    Path t; const float d = kind == arrowL ? -1.0f : 1.0f;
                    t.startNewSubPath (cx - 2.0f * d, cy - 5.0f); t.lineTo (cx + 2.5f * d, cy); t.lineTo (cx - 2.0f * d, cy + 5.0f);
                    g.strokePath (t, st); return;
                }
                case undo: case redo:
                {
                    // a hook arrow: down on the right, round over the top, the head pointing back (undo: left)
                    const float d = kind == undo ? 1.0f : -1.0f;
                    Path p; p.startNewSubPath (cx + 5.0f * d, cy + 5.0f);
                    p.lineTo (cx + 5.0f * d, cy);
                    p.quadraticTo (cx + 5.0f * d, cy - 4.0f, cx + 1.0f * d, cy - 4.0f);
                    p.lineTo (cx - 3.0f * d, cy - 4.0f);
                    g.strokePath (p, st);
                    Path a; a.addTriangle (cx - 7.0f * d, cy - 4.0f, cx - 2.5f * d, cy - 7.5f, cx - 2.5f * d, cy - 0.5f);
                    g.fillPath (a); return;
                }
                case star:
                {
                    Path p; p.addStar ({ cx, cy }, 5, 3.0f, 7.0f, 0.0f);
                    if (on) { g.setColour (PluginFrame::violet()); g.fillPath (p); }
                    else g.strokePath (p, PathStrokeType (1.3f, PathStrokeType::mitered));
                    return;
                }
                case automate:
                {
                    g.drawEllipse (Rectangle<float> (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f), 1.5f);
                    g.fillEllipse (Rectangle<float> (cx - 2.0f, cy - 2.0f, 4.0f, 4.0f));
                    for (auto [dx, dy] : { std::pair { 0.0f, -1.0f }, { 0.0f, 1.0f }, { -1.0f, 0.0f }, { 1.0f, 0.0f } })
                        g.drawLine (cx + dx * 6.0f, cy + dy * 6.0f, cx + dx * 9.0f, cy + dy * 9.0f, 1.5f);
                    return;
                }
                case pin:
                {
                    // a push pin, leaning
                    Graphics::ScopedSaveState ss (g);
                    g.addTransform (AffineTransform::rotation (0.6f, cx, cy));
                    Path p;
                    p.addRoundedRectangle (cx - 3.0f, cy - 7.5f, 6.0f, 6.0f, 1.5f);
                    p.addRoundedRectangle (cx - 6.0f, cy - 2.0f, 12.0f, 2.5f, 1.2f);
                    g.fillPath (p);
                    g.drawLine (cx, cy + 0.5f, cx, cy + 7.5f, 1.5f);
                    return;
                }
                case more:
                    for (int i = -1; i <= 1; ++i) g.fillEllipse (cx + (float) i * 5.0f - 1.5f, cy - 1.5f, 3.0f, 3.0f);
                    return;
                default: break;
            }
            if (kind == text)
            {
                auto tr = r.reduced (10.0f, 0.0f);
                auto ch = tr.removeFromRight (10.0f);
                Path t; t.addTriangle (ch.getX() + 1, ch.getCentreY() - 2, ch.getRight() - 1, ch.getCentreY() - 2, ch.getCentreX(), ch.getCentreY() + 3);
                g.setColour (dim); g.fillPath (t);
                g.setColour (ink); g.setFont (FontOptions (UI::fs (12.5f)));
                auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (12.5f)), label);
                auto textR = tr.withTrimmedRight (modified ? 14.0f : 4.0f);
                g.drawText (label, textR, Justification::centredLeft, true);
                if (modified)
                {
                    auto x = jmin (textR.getX() + w + 6.0f, textR.getRight() + 4.0f);
                    g.setColour (PluginFrame::violet()); g.fillEllipse (x, cy - 3.0f, 6.0f, 6.0f);
                }
                return;
            }
            g.setFont (FontOptions (UI::fs (kind == copy ? 11.0f : 12.5f), kind == ab ? Font::bold : Font::plain));
            if (kind == copy && ! accentOn) g.setColour (dim);
            g.drawText (label, r, Justification::centred, false);
        }
    };

    te::Plugin& plugin;
    Component& editor;
    te::ExternalPlugin* ext = nullptr;
    AudioPluginInstance* instance = nullptr;
    HeaderButton power { HeaderButton::power }, trackB { HeaderButton::track }, presetB { HeaderButton::text, "Default" },
                 prevB { HeaderButton::arrowL }, nextB { HeaderButton::arrowR }, starB { HeaderButton::star },
                 aB { HeaderButton::ab, "A" }, bB { HeaderButton::ab, "B" }, copyB { HeaderButton::copy, String (CharPointer_UTF8 ("A\xe2\x86\x92" "B")) },
                 undoB { HeaderButton::undo }, redoB { HeaderButton::redo },
                 scB { HeaderButton::sidechain, "off" }, latB { HeaderButton::latency, "0 ms" },
                 autoB { HeaderButton::automate }, pinB { HeaderButton::pin }, moreB { HeaderButton::more };
    Array<Rectangle<int>> groups;
    Rectangle<int> sepX;

    // dry / wet: a ring knob with its value beside it
    struct MixKnob : public Component, public SettableTooltipClient
    {
        float value = 1.0f, startValue = 1.0f;
        bool compact = false;
        std::function<void()> onStart, onWheel;
        std::function<void (float)> onChange;
        bool held = false;
        void set (float v) { v = jlimit (0.0f, 1.0f, v); if (v != value) { value = v; if (onChange) onChange (v); repaint(); } }
        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            auto k = r.removeFromLeft (30.0f).withSizeKeepingCentre (30.0f, 30.0f).reduced (2.0f);
            // (angles clockwise from 12 o'clock: from 7:30 round to 4:30)
            const float a0 = -MathConstants<float>::pi * 0.75f, span = MathConstants<float>::pi * 1.5f;
            Path bgA; bgA.addCentredArc (k.getCentreX(), k.getCentreY(), k.getWidth() / 2 - 1.5f, k.getHeight() / 2 - 1.5f, 0, a0, a0 + span, true);
            g.setColour (PluginFrame::groupLine()); g.strokePath (bgA, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
            if (value > 0.001f)
            {
                Path vA; vA.addCentredArc (k.getCentreX(), k.getCentreY(), k.getWidth() / 2 - 1.5f, k.getHeight() / 2 - 1.5f, 0, a0, a0 + span * value, true);
                g.setColour (PluginFrame::cyan()); g.strokePath (vA, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            if (compact)
            {
                // only the ring, the value inside it
                g.setColour (PluginFrame::ink()); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
                g.drawText (String (roundToInt (value * 100.0f)), k, Justification::centred, false);
                return;
            }
            r.removeFromLeft (7.0f);
            g.setColour (PluginFrame::dim()); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText ("MIX", r.removeFromTop (r.getHeight() / 2).withTrimmedTop (2.0f), Justification::bottomLeft, false);
            g.setColour (PluginFrame::ink()); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText (String (roundToInt (value * 100.0f)) + "%", r.withTrimmedBottom (2.0f), Justification::topLeft, false);
        }
        void mouseDown (const MouseEvent&) override { held = true; startValue = value; if (onStart) onStart(); }
        void mouseUp (const MouseEvent&) override { held = false; }
        void mouseDrag (const MouseEvent& e) override
        {
            set (startValue + (FineDrag::right (e) + FineDrag::up (e)) / 150.0f);       // (2026-12-26, control-15)
        }
        void mouseDoubleClick (const MouseEvent&) override { if (onStart) onStart(); set (1.0f); }
        // (2026-12-26, plugins-16) by the way of the wheel: a trackpad sends dozens of small moves, each was 5 % (control-18: not by momentum)
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            const float d = Wheel::turn (w); if (d == 0.0f || w.isInertial) return;
            if (onWheel) onWheel();
            set (value + d * (e.mods.isShiftDown() ? 0.02f : 0.2f));
        }
    } mix;
    int latencySamples = -1;
    String presetName { "Default" };
    MemoryBlock abState[2];
    int abSlot = 0;
    float abMix[2] { -1.0f, -1.0f };
    // (2026-12-26, plugins-17) A / B, the preset's name and its "changed" dot stay with the plug-in when the window closes
    // (and with the project); MIX belongs to the slot too
    void goAB (int slot)
    {
        if (ext == nullptr || slot == abSlot) return;
        const bool had = abState[slot].getSize() > 0;
        if (ext->wetGain != nullptr) abMix[abSlot] = ext->wetGain->getCurrentValue();
        switchAB (slot);
        if (abSlot != slot) return;
        ext->syncDualMono();
        if (had && abMix[slot] >= 0.0f && mix.isVisible())
        {
            // (listening is no undo step: straight into the values)
            ext->wetValue.setValue (abMix[slot], nullptr); ext->dryValue.setValue (1.0f - abMix[slot], nullptr);
            ext->wetGain->updateFromAttachedValue(); ext->dryGain->updateFromAttachedValue();
            mix.value = abMix[slot]; mix.repaint();
        }
        else if (! had) abMix[slot] = abMix[1 - slot];
        keepAB();
    }
    void keepAB()
    {
        const int other = 1 - abSlot;
        if (ext == nullptr || abState[other].getSize() == 0) return;
        plugin.state.setProperty ("maxABslot", abSlot, nullptr);
        plugin.state.setProperty ("maxABother", abState[other].toBase64Encoding(), nullptr);
        plugin.state.setProperty ("maxABmix", abMix[other], nullptr);
    }
    void restoreAB()
    {
        if (ext == nullptr) return;
        presetName = plugin.state.getProperty ("maxPresetName", "Default").toString();
        changedSinceLoad = (bool) plugin.state.getProperty ("maxPresetChanged", false);
        MemoryBlock mb;
        if (! plugin.state.hasProperty ("maxABother") || ! mb.fromBase64Encoding (plugin.state["maxABother"].toString()) || mb.getSize() == 0) return;
        abSlot = jlimit (0, 1, (int) plugin.state["maxABslot"]);
        abState[1 - abSlot] = mb; abMix[1 - abSlot] = (float) plugin.state.getProperty ("maxABmix", -1.0f);
    }
    void keepPresetName()
    {
        if (ext == nullptr) return;
        if (presetName != plugin.state.getProperty ("maxPresetName", "Default").toString()) plugin.state.setProperty ("maxPresetName", presetName, nullptr);
        if (changedSinceLoad.load() != (bool) plugin.state.getProperty ("maxPresetChanged", false)) plugin.state.setProperty ("maxPresetChanged", changedSinceLoad.load(), nullptr);
    }
    std::atomic<bool> changedSinceLoad { false };
    std::atomic<uint32> ignoreChangesUntil { 0 };

    // a parameter moved: the preset name gets its "changed" dot (not while a preset / A-B state is being loaded)
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override
    {
        if (Time::getMillisecondCounter() > ignoreChangesUntil.load()) changedSinceLoad = true;
    }
    void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}
    void loaded() { ignoreChangesUntil = Time::getMillisecondCounter() + 400; changedSinceLoad = false; }

    void timerCallback() override
    {
        PerfLog::Activity act ("plug-in window header timer");
        // follow changes made elsewhere (bypass from the mixer, latency, side chain, undo)
        auto lat = ext != nullptr && ext->getAudioPluginInstance() != nullptr ? ext->getAudioPluginInstance()->getLatencySamples() : 0;
        if (lat != latencySamples) { latencySamples = lat; updateLabels(); resized(); }
        updateLabels(); keepPresetName();
        // (2026-12-26, plugins-15) MIX follows Undo and automation
        if (mix.isVisible() && ! mix.held && ext != nullptr)
            if (const float w = ext->wetGain->getCurrentValue(); std::abs (w - mix.value) > 0.0005f) { mix.value = w; mix.repaint(); }
        for (auto* b : { &power, &presetB, &undoB, &redoB, &pinB, &starB }) b->repaint();
    }

    bool undoIsOurs (bool redo) const
    {
        return MaxUndo::isMine (plugin, redo);          // (2026-12-26, plugins-12: by the plug-in itself, not by its name)
    }

    void updateLabels()
    {
        power.lit = [this] { return plugin.isEnabled(); };
        aB.lit = [this] { return abSlot == 0; };
        bB.lit = [this] { return abSlot == 1; };
        pinB.lit = [this] { return isPinned(); };
        starB.lit = [this] { return isFavourite (presetName); };
        undoB.enabledFn = [this] { return undoIsOurs (false); };
        redoB.enabledFn = [this] { return undoIsOurs (true); };
        undoB.setTooltip (undoIsOurs (false) ? "Undo " + plugin.edit.getUndoManager().getUndoDescription().fromFirstOccurrenceOf (": ", false, false) : String ("Undo (this plug-in's changes only)"));
        redoB.setTooltip (undoIsOurs (true) ? "Redo " + plugin.edit.getUndoManager().getRedoDescription().fromFirstOccurrenceOf (": ", false, false) : String ("Redo (this plug-in's changes only)"));
        const auto nowMs = Time::getMillisecondCounter();
        copyB.label = nowMs < copiedUntil ? String ("Copied") : copyText();
        presetB.label = nowMs < flashUntil ? flashText : presetName;
        presetB.modified = changedSinceLoad.load();
        if (auto* t = plugin.getOwnerTrack())
        {
            auto list = userPlugins (*t);
            auto idx = list.indexOf (&plugin);
            trackB.label = t->getName();
            trackB.sub = idx >= 0 ? String (CharPointer_UTF8 (" \xc2\xb7 slot ")) + String (idx + 1) + " of " + String (list.size()) : String();
            trackB.dot = [this] { auto* tt = plugin.getOwnerTrack(); return tt != nullptr && ! tt->getColour().isTransparent() ? tt->getColour() : P().accent; };
            trackB.repaint();
        }
        if (ext != nullptr)
        {
            const double rate = jmax (1.0, plugin.edit.engine.getDeviceManager().getSampleRate());
            const double ms = jmax (0, latencySamples) * 1000.0 / rate;
            latB.label = (ms < 0.05 ? String ("0") : String (ms, ms < 10.0 ? 1 : 0)) + " ms";
            latB.setTooltip ("Latency: " + String (jmax (0, latencySamples)) + " samples (made up for automatically)");
            latB.repaint();
        }
        if (plugin.canSidechain())
        {
            auto id = plugin.getSidechainSourceID();
            te::Track* src = nullptr;
            for (auto t : te::getAudioTracks (plugin.edit)) if (t->itemID == id) src = t;
            scB.label = src != nullptr ? src->getName() : String ("off");
            const bool feeds = src != nullptr;          // (2026-12-26, plugins-32: a deleted source track left it lit)
            scB.lit = [feeds] { return feeds; };
            scB.setTooltip ("Side chain: " + (src != nullptr ? src->getName() : String ("off")) + " (click: which track feeds the plug-in's side-chain input)");
            scB.repaint();
        }
        presetB.repaint(); copyB.repaint();
    }

    // the plugins a person put on the track (not the track's own volume / meter)
    static Array<te::Plugin*> userPlugins (te::Track& t)
    {
        Array<te::Plugin*> out;
        for (auto* p : t.pluginList)
            if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
                out.add (p);
        return out;
    }

    void showTrackMenu()
    {
        auto* t = plugin.getOwnerTrack();
        if (t == nullptr) return;
        PopupMenu m;
        m.addSectionHeader (t->getName());
        int i = 0;
        for (auto* p : userPlugins (*t))
        {
            ++i;
            te::Plugin::Ptr pp (p);
            m.addItem (String (i) + "   " + p->getDisplayName() + (p->isEnabled() ? String() : String ("  (off)")), true, p == &plugin,
                       [pp] { if (pp->windowState != nullptr) pp->showWindowExplicitly(); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&trackB));
    }

    // ---- favourite presets (kept per plugin type)
    String favKey() const { return ext != nullptr ? "presetFavourites." + String::toHexString (ext->desc.createIdentifierString().hashCode64()) : String(); }
    StringArray favourites() const { return StringArray::fromTokens (Settings::get().getValue (favKey()), "\n", {}); }
    bool isFavourite (const String& n) const { return ext != nullptr && favourites().contains (n); }
    void toggleFavourite()
    {
        if (ext == nullptr) return;
        auto f = favourites();
        if (f.contains (presetName)) f.removeString (presetName); else f.add (presetName);
        f.removeEmptyStrings();
        Settings::get().setValue (favKey(), f.joinIntoString ("\n"));
        starB.repaint();
    }

    void showAutomateMenu()
    {
        if (! automateParam) return;
        PopupMenu m;
        auto last = lastTouchedParam ? lastTouchedParam() : nullptr;
        if (last != nullptr && last->getPlugin() == &plugin)
        {
            m.addItem ("Last Moved: " + last->getParameterName(), [last] { automateParam (last); });
            m.addSeparator();
        }
        int n = 0;
        PopupMenu all;
        for (auto* prm : plugin.getAutomatableParameters())
        {
            if (++n > 200) break;
            te::AutomatableParameter::Ptr pp (prm);
            all.addItem (prm->getParameterName(), [pp] { automateParam (pp); });
        }
        if (n == 0) m.addItem ("This plug-in has no parameters to automate", false, false, [] {});
        else if (last == nullptr || last->getPlugin() != &plugin) { m.addSectionHeader ("Move a control in the plug-in, or pick one:"); m.addSubMenu ("All Parameters", all); }
        else m.addSubMenu ("All Parameters", all);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (autoB.isVisible() ? (Component*) &autoB : (Component*) &moreB));
    }

    void copyAB()
    {
        if (ext == nullptr) return;
        auto* pi = ext->getAudioPluginInstance();
        if (pi == nullptr) return;
        pi->getStateInformation (abState[1 - abSlot]);
        if (ext->wetGain != nullptr) abMix[1 - abSlot] = ext->wetGain->getCurrentValue();      // (2026-12-26, c7-7: here, for the menu's line too)
        keepAB();
        copiedUntil = Time::getMillisecondCounter() + 900; updateLabels();
    }
    String copyText() const { return String (abSlot == 0 ? "A" : "B") + String (CharPointer_UTF8 ("\xe2\x86\x92")) + String (abSlot == 0 ? "B" : "A"); }
    // (2026-12-26, c7-9) a message in the header stays its time: the timer writes the labels 4 times a second
    String flashText; uint32 flashUntil = 0, copiedUntil = 0;

    // ---- presets
    void showPresetMenu()
    {
        if (ext == nullptr) return;
        PopupMenu m;
        auto& d = ext->desc;
        auto user = PluginPresets::list (d);
        {
            auto fav = favourites();
            bool any = false;
            for (auto f : user) if (fav.contains (f.getFileNameWithoutExtension()))
            {
                if (! any) { m.addSectionHeader (String (CharPointer_UTF8 ("\xe2\x98\x85 Favourites"))); any = true; }
                m.addItem (f.getFileNameWithoutExtension(), true, f.getFileNameWithoutExtension() == presetName, [this, f] { loadPresetFile (f); });
            }
            // (2026-12-26, plugins-32) factory presets with a star
            for (int i = 0, n = jmin (ext->getNumPrograms(), 512); i < n && n > 1; ++i)
                if (const auto pn = ext->getProgramName (i); pn.isNotEmpty() && fav.contains (pn))
                {
                    if (! any) { m.addSectionHeader (String (CharPointer_UTF8 ("\xe2\x98\x85 Favourites"))); any = true; }
                    m.addItem (pn, true, pn == presetName, [this, i] { loadFactory (i); });
                }
        }
        if (! user.isEmpty())
        {
            m.addSectionHeader ("Your presets");
            for (auto f : user) m.addItem (f.getFileNameWithoutExtension(), [this, f] { loadPresetFile (f); });
        }
        auto n = ext->getNumPrograms();
        if (n > 1)
        {
            PopupMenu factory;
            for (int i = 0; i < jmin (n, 512); ++i)
                factory.addItem (ext->getProgramName (i).isNotEmpty() ? ext->getProgramName (i) : "Program " + String (i + 1),
                                 [this, i] { loadFactory (i); });
            m.addSubMenu ("Factory Presets", factory);
        }
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Save Preset\xe2\x80\xa6")), [this] { savePresetAs(); });
        auto def = PluginPresets::defaultFile (d);
        m.addItem ("Set as Default (new instances open like this)", [this, def] { flash (PluginPresets::save (*ext, def) ? "Default saved" : "Could not write it"); });
        m.addItem ("Clear the Default", def.existsAsFile(), false, [def] { def.deleteFile(); });
        m.addItem ("Reset to Factory Settings", [this] { resetToFactory(); });
        m.addSeparator();
        m.addItem ("Copy Settings", [this] { SystemClipboard::copyTextToClipboard ("MAXPLUGINSTATE:" + clipId() + ":" + PluginPresets::stateOf (*ext)); });
        m.addItem ("Paste Settings", [this]
        {
            auto t = SystemClipboard::getTextFromClipboard();
            if (! t.startsWith ("MAXPLUGINSTATE:")) return;
            // (2026-12-26, plugins-29) only settings of the same plug-in (copied before this, without a name: refused)
            const auto rest = t.fromFirstOccurrenceOf (":", false, false);
            if (rest.upToFirstOccurrenceOf (":", false, false) != clipId()) { flash ("From another plug-in"); return; }
            MemoryBlock mb;
            if (mb.fromBase64Encoding (rest.fromFirstOccurrenceOf (":", false, false)))
                if (auto* pi = ext->getAudioPluginInstance())
                    PluginStateUndo::run (*ext, "paste settings", [&] { pi->setStateInformation (mb.getData(), (int) mb.getSize()); });
        });
        m.addItem ("Show Presets Folder", [d] { PluginPresets::dirFor (d).revealToUser(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetB));
    }

    String clipId() const { return ext != nullptr ? String::toHexString (ext->desc.createIdentifierString().hashCode64()) : String(); }
    // a factory preset: one undo step that gives the sound back too (2026-12-26, plugins-5: from the menu it could not be undone)
    void loadFactory (int i)
    {
        loaded();
        PluginStateUndo::run (*ext, "preset", [&] { ext->setCurrentProgram (i, true); });
        loaded();
        presetName = ext->getProgramName (i); updateLabels();
    }

    void loadPresetFile (const File& f)
    {
        loaded();
        bool ok = false;
        PluginStateUndo::run (*ext, "preset", [&] { ok = PluginPresets::load (*ext, f); });
        if (ok) { loaded(); presetName = f.getFileNameWithoutExtension(); mix.value = ext->wetGain != nullptr ? ext->wetGain->getCurrentValue() : 1.0f; mix.repaint(); updateLabels(); }
    }

    void savePresetAs()
    {
        auto* aw = new AlertWindow ("Save preset", "A name for this preset of " + plugin.getName() + ":", MessageBoxIconType::NoIcon);
        aw->addTextEditor ("name", presetName == "Default" ? String() : presetName);
        aw->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, sp = SafePointer<PluginFrame> (this)] (int r)
        {
            auto name = File::createLegalFileName (aw->getTextEditorContents ("name").trim());
            if (r == 1 && sp != nullptr && name.isNotEmpty())
            {
                // (2026-12-26, plugins-30) a preset of that name is not lost: it goes to the Trash, or the new one is "name (2)"
                auto f = PluginPresets::dirFor (ext->desc).getChildFile (name + ".maxpreset");
                const bool there = f.existsAsFile();
                if (there && ! f.moveToTrash()) f = f.getNonexistentSibling();
                if (! PluginPresets::save (*ext, f)) { flash ("Could not write it"); return; }
                presetName = f.getFileNameWithoutExtension(); changedSinceLoad = false; updateLabels();
                if (there) flash (presetName == name ? "Saved (old one in Trash)" : "Saved as " + presetName);
            }
        }), true);
    }

    void stepPreset (int dir)
    {
        if (ext == nullptr) return;
        auto user = PluginPresets::list (ext->desc);
        if (! user.isEmpty())
        {
            int cur = -1;
            for (int i = 0; i < user.size(); ++i) if (user[i].getFileNameWithoutExtension() == presetName) cur = i;
            loadPresetFile (user[(cur + dir + user.size()) % user.size()]);
            return;
        }
        auto n = ext->getNumPrograms();
        if (n > 1)
        {
            loadFactory ((ext->getCurrentProgram() + dir + n) % n);
        }
    }

    void resetToFactory()
    {
        if (auto* pi = ext->getAudioPluginInstance())
        {
            PluginStateUndo::run (*ext, "reset", [&] { for (auto* prm : pi->getParameters()) prm->setValueNotifyingHost (prm->getDefaultValue()); });
            presetName = "Default"; loaded(); updateLabels();
        }
    }

    // A / B: the slot you leave keeps its settings, the slot you go to brings its own back
    void switchAB (int slot)
    {
        if (ext == nullptr || slot == abSlot) return;
        auto* pi = ext->getAudioPluginInstance();
        if (pi == nullptr) return;
        pi->getStateInformation (abState[abSlot]);
        ignoreChangesUntil = Time::getMillisecondCounter() + 400;
        // (2026-12-26, session-14) listening, not an edit: as an Undo step it gave A's sound back with B still lit, and the next
        // click wrote A over B; every comparison emptied Redo too
        if (abState[slot].getSize() > 0) pi->setStateInformation (abState[slot].getData(), (int) abState[slot].getSize());
        else abState[slot] = abState[abSlot];          // first time: B starts as a copy of A
        abSlot = slot;
        { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true); ext->flushPluginStateToValueTree(); }
        updateLabels(); aB.repaint(); bB.repaint();
    }

    // ---- side chain: a menu of tracks with their colours
    void showSidechainMenu()
    {
        PopupMenu m;
        m.addItem ("Off", true, ! plugin.getSidechainSourceID().isValid(), [this] { plugin.setSidechainSourceID ({}); updateLabels(); });
        m.addSeparator();
        auto owner = plugin.getOwnerTrack();
        for (auto t : te::getAudioTracks (plugin.edit))
        {
            if (t == owner) continue;
            PopupMenu::Item it (t->getName());
            it.setColour ((t->getColour().isTransparent() ? P().accent : t->getColour()).brighter (0.3f));
            it.setTicked (plugin.getSidechainSourceID() == t->itemID);
            auto id = t->itemID;
            it.setAction ([this, id] { plugin.setSidechainSourceID (id); plugin.guessSidechainRouting(); updateLabels(); });
            m.addItem (it);
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&scB));
    }

    void showMoreMenu()
    {
        PopupMenu m;
        // what the compact header left out (a narrow plugin): the same actions, with their state
        bool any = false;
        if (! undoB.isVisible())
        {
            m.addItem (undoB.getTooltip(), undoIsOurs (false), false, [this] { plugin.edit.getUndoManager().undo(); updateLabels(); });
            m.addItem (redoB.getTooltip(), undoIsOurs (true), false, [this] { plugin.edit.getUndoManager().redo(); updateLabels(); });
            any = true;
        }
        if (ext != nullptr && ! copyB.isVisible())
        {
            m.addItem ("Copy Settings " + copyText(),[this] { copyAB(); }); any = true;
        }
        if (ext != nullptr && ! starB.isVisible())
        {
            m.addItem ("Favourite Preset", true, isFavourite (presetName), [this] { toggleFavourite(); }); any = true;
        }
        if (! autoB.isVisible())
        {
            m.addItem (String (CharPointer_UTF8 ("Automate a Parameter\xe2\x80\xa6")), [this] { showAutomateMenu(); });
            m.addItem ("Keep on Top", true, isPinned(), [this] { setPinned (! isPinned()); });
            any = true;
        }
        if (ext != nullptr && ! latB.isVisible())
        {
            m.addItem ("Latency: " + latB.label + " (" + String (jmax (0, latencySamples)) + " samples)", false, false, [] {}); any = true;
        }
        if (any) m.addSeparator();
        m.addItem ("Generic Controls (every parameter as a slider)", [this] { showGenericControls (&plugin); });
        if (ext != nullptr)
            m.addItem ("Randomize Settings", [this]
            {
                if (auto* pi = ext->getAudioPluginInstance())
                {
                    PluginStateUndo::run (*ext, "randomize", [&]          // (2026-12-26, plugins-5: it could not be undone)
                    {
                    Random r;
                    for (auto* prm : pi->getParameters())
                        if (prm->isAutomatable() && ! prm->isMetaParameter() && prm->getName (32).containsIgnoreCase ("bypass") == false
                             && prm->getName (32).containsIgnoreCase ("volume") == false && prm->getName (32).containsIgnoreCase ("output") == false)
                            prm->setValueNotifyingHost (r.nextFloat());
                    });
                    presetName = "Random"; updateLabels();
                }
            });
        m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this]
        {
            auto* aw = new AlertWindow ("Rename plug-in", "A name for this plug-in (empty = its own name):", MessageBoxIconType::NoIcon);
            aw->addTextEditor ("name", plugin.getCustomName());
            aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
            aw->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, sp = SafePointer<PluginFrame> (this)] (int r)
            {
                if (r == 1 && sp != nullptr)
                {
                    plugin.setCustomName (aw->getTextEditorContents ("name"));
                    if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->setName (plugin.getDisplayName());
                }
            }), true);
        });
        if (ext != nullptr)
            m.addItem ("Reload Plug-in", [this] { ext->forceFullReinitialise(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&moreB));
    }

    void flash (const String& msg)
    {
        flashText = msg; flashUntil = Time::getMillisecondCounter() + 1200;
        updateLabels();                                     // (the timer puts the name back)
    }
};

//==============================================================================
// Cmd+Z for a plugin's own controls: every knob move in a plugin window (a "gesture") becomes one undo step
// (2026-11-14, review C11) the project's edit now (set by Project with MaxUIBehaviour::focusedEdit): an undo step queued
// with callAsync must not reach a plug-in of a project that was replaced in between (its edit is gone)
namespace LiveEdit { inline te::Edit* current = nullptr; inline uint64 serial = 0; }      // serial: goes up with every project opened (2026-12-26, c5-4: the next one can get the same address)

class PluginParamUndo : private AudioProcessorListener
{
public:
    explicit PluginParamUndo (te::ExternalPlugin& p) : plugin (&p)
    {
        if (auto* pi = p.getAudioPluginInstance()) { instance = pi; pi->addListener (this); }
    }
    ~PluginParamUndo() override
    {
        if (instance == nullptr) return;
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()); ext != nullptr && ext->getAudioPluginInstance() == instance)
            instance->removeListener (this);
    }

private:
    struct Change : public UndoableAction
    {
        Change (te::Plugin::Ptr p, int i, float o, float n) : plugin (std::move (p)), index (i), oldV (o), newV (n) {}
        bool perform() override { return set (newV); }
        bool undo() override    { return set (oldV); }
        bool set (float v)
        {
            if (auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                if (auto* pi = ext->getAudioPluginInstance())
                    if (auto* prm = pi->getParameters()[index]) { prm->setValueNotifyingHost (v); return true; }
            return false;
        }
        te::Plugin::Ptr plugin; int index; float oldV, newV;
    };

    te::Plugin::Ptr plugin;
    AudioPluginInstance* instance = nullptr;
    CriticalSection lock;
    std::map<int, float> started;

    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (AudioProcessor* p, int i) override
    {
        if (auto* prm = p->getParameters()[i]) { const ScopedLock sl (lock); started[i] = prm->getValue(); }
    }
    void audioProcessorParameterChangeGestureEnd (AudioProcessor* p, int i) override
    {
        float oldV;
        { const ScopedLock sl (lock); auto it = started.find (i); if (it == started.end()) return; oldV = it->second; started.erase (it); }
        auto* prm = p->getParameters()[i];
        if (prm == nullptr) return;
        auto newV = prm->getValue();
        if (std::abs (newV - oldV) < 1.0e-6f) return;
        auto name = prm->getName (40);
        MessageManager::callAsync ([e = &plugin->edit, id = plugin->itemID, i, oldV, newV, name]
        {
            if (LiveEdit::current != e) return;              // (the project was replaced meanwhile)
            auto pl = e->getPluginCache().getPluginFor (id);
            if (pl == nullptr) return;
            auto& um = pl->edit.getUndoManager();
            MaxUndo::begin (*pl, pl->getName() + ": " + name);
            um.perform (new Change (pl, i, oldV, newV));
        });
    }
};

class PluginWindow : public DocumentWindow, private Timer
{
public:
    PluginWindow (te::Plugin& plug)
        : DocumentWindow (plug.getDisplayName(), P().bg1, DocumentWindow::closeButton, true),       // (2026-12-26, plugins-32: the name given with Rename)
          plugin (plug)
    {
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
        setResizeLimits (100, 50, 4000, 4000);
        setUsingNativeTitleBar (true);
        recreateEditor();
        // (plugins-32) a window that was made larger comes back in its size
        if (sizeIsFree() && (int) plugin.state.getProperty ("maxEditorW", 0) > 0)
            editor->setSize (jlimit (100, 4000, (int) plugin.state["maxEditorW"]), jlimit (50, 4000, (int) plugin.state["maxEditorH"]));
        setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
        updateStoredBounds = true;
        // a plugin window floats over the DAW (like Logic) until it is closed: clicking the arrange
        // or the mixer never hides it. It floats only while Max Studio is the active app, so it does
        // not sit over other programs.
        startTimer (250);
        timerCallback();
    }
    bool sizeIsFree() const { return editor != nullptr && (editor->allowWindowResizing() || editor->isEditorResizable()); }      // (or by the plug-in's own corner)
    void resized() override
    {
        DocumentWindow::resized();
        if (! updateStoredBounds || ! sizeIsFree()) return;
        const int w = editor->getWidth(), h = editor->getHeight();
        if (w > 0 && h > 0 && (w != (int) plugin.state.getProperty ("maxEditorW", 0) || h != (int) plugin.state.getProperty ("maxEditorH", 0)))
        { plugin.state.setProperty ("maxEditorW", w, nullptr); plugin.state.setProperty ("maxEditorH", h, nullptr); }
    }

    void timerCallback() override
    {
        // over Max Studio while it is in front (Settings > Plugins: can be switched off)
        auto front = (bool) plugin.state.getProperty ("maxPinned", false)
                     || (Process::isForegroundProcess() && Settings::get().getBoolValue ("plugins.onTop", true));
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
    }

    ~PluginWindow() override
    {
        stopTimer();
        updateStoredBounds = false;
        closeGeneric (plugin);
        { const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);       // (2026-12-26, code-8: closing a window emptied Redo)
          plugin.edit.flushPluginStateIfNeeded (plugin); }
        setEditor (nullptr);
    }

    static std::unique_ptr<Component> create (te::Plugin& plugin)
    {
        PerfLog::Activity act ("open plug-in window");
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
            if (ext->getAudioPluginInstance() == nullptr)
                return nullptr;

        auto w = std::make_unique<PluginWindow> (plugin);
        if (w->getEditor() == nullptr)
            return {};

        w->setVisible (true);
        w->toFront (true);
        w->nudgeLater();
        // Quick FX's picture of this plug-in, the first time its window is open (after its GUI had time to draw)
        String thumbId = "builtin:" + plugin.getPluginType();
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin)) thumbId = ext->desc.createIdentifierString();
        if (! PluginThumbs::has (thumbId))
            Timer::callAfterDelay (2500, [sp = SafePointer<PluginWindow> (w.get()), thumbId]
            {
                if (sp != nullptr && sp->isShowing())
                    if (auto* c = sp->getContentComponent()) PluginThumbs::capture (*c, thumbId);
            });
        return w;
    }

    // Some plugin GUIs (Metal / OpenGL ones, e.g. shell-hosted bundles) stay white until
    // their view gets a real layout pass after the window is on screen: give it a 1-px
    // resize and back, once early and once after the GUI had time to load.
    void nudgeLater()
    {
        for (int delay : { 250, 1200 })
            Timer::callAfterDelay (delay, [sp = SafePointer<PluginWindow> (this)]
            {
                if (sp == nullptr || sp->editor == nullptr) return;
                auto b = sp->getBounds();
                sp->updateStoredBounds = false;
                sp->setBounds (b.withWidth (b.getWidth() + 1));
                Timer::callAfterDelay (40, [sp, b]
                {
                    if (sp == nullptr) return;
                    sp->setBounds (b);
                    if (sp->editor != nullptr) sp->editor->repaint();
                    sp->updateStoredBounds = true;
                });
            });
    }

    te::Plugin::EditorComponent* getEditor() const { return editor.get(); }

    void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
    {
        JUCE_AUTORELEASEPOOL
        {
            setConstrainer (nullptr);
            clearContentComponent();
            frame.reset();
            editor.reset();

            frame.reset();
            if (newEditor != nullptr)
            {
                editor = std::move (newEditor);
                frame = std::make_unique<PluginFrame> (plugin, *editor);
                setContentNonOwned (frame.get(), true);
            }

            setResizable (editor == nullptr || editor->allowWindowResizing(), false);
        }
    }

    // (2026-12-26, plugins-13) the generic controls are a window of their own; it goes with the plug-in's window (and so
    // with the project) and when the plug-in is made again (its sliders hold the old parameters)
    static inline std::function<void (te::Plugin&)> onCloseGeneric;
    static void closeGeneric (te::Plugin& p) { if (onCloseGeneric) onCloseGeneric (p); }
    void recreateEditor()
    {
        closeGeneric (plugin);
        setEditor (nullptr);
        auto ed = plugin.createEditor();
        if (ed == nullptr && customEditorHook()) ed = customEditorHook() (plugin);
        if (ed == nullptr && dynamic_cast<te::ExternalPlugin*> (&plugin) == nullptr)
            ed = std::make_unique<InternalPluginEditor> (plugin);
        setEditor (std::move (ed));
        // (plugins-31) tied to the instance: made again after "Reload plug-in", or knob moves were no undo steps any more
        paramUndo.reset();
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin)) paramUndo = std::make_unique<PluginParamUndo> (*ext);
    }

    void recreateEditorAsync()
    {
        closeGeneric (plugin); paramUndo.reset();
        setEditor (nullptr);
        Timer::callAfterDelay (50, [sp = SafePointer<PluginWindow> (this)]
        {
            if (sp != nullptr)
                sp->recreateEditor();
        });
    }

private:
    void moved() override
    {
        if (updateStoredBounds)
        {
            plugin.windowState->lastWindowBounds = getBounds();
            plugin.edit.pluginChanged (plugin);
        }
    }

    void userTriedToCloseWindow() override          { plugin.windowState->closeWindowExplicitly(); }
public:
    void closeButtonPressed() override              { userTriedToCloseWindow(); }
    static inline std::function<bool (const KeyPress&)> onKey;   // Esc, Alt+number (set by the main window)
    bool keyPressed (const KeyPress& k) override
    {
        if (onKey && onKey (k)) return true;
        return DocumentWindow::keyPressed (k);
    }
private:
    float getDesktopScaleFactor() const override    { return 1.0f; }

    std::unique_ptr<te::Plugin::EditorComponent> editor;
    std::unique_ptr<PluginFrame> frame;
    std::unique_ptr<PluginParamUndo> paramUndo;
    te::Plugin& plugin;
    bool updateStoredBounds = false;
};

//==============================================================================
// "Generic controls": every parameter of any plugin as sliders, for a plugin whose own
// window doesn't draw.
struct GenericPluginPanel : public Component
{
    GenericPluginPanel (te::Plugin::Ptr p) : plugin (p), editor (*p)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&editor, false);
        viewport.setScrollBarsShown (true, false);
        setSize (420, jmin (640, editor.getHeight()));
    }
    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        editor.setSize (getWidth() - viewport.getScrollBarThickness(), editor.getHeight());
    }
    te::Plugin::Ptr plugin;
    InternalPluginEditor editor;
    Viewport viewport;
};

// (2026-12-26, plugins-13) an ordinary window over the program (it was a modal dialog: nothing else could be used)
struct GenericPluginWindow : public DocumentWindow, private Timer
{
    static Array<GenericPluginWindow*>& open() { static Array<GenericPluginWindow*> w; return w; }
    GenericPluginWindow (te::Plugin::Ptr p) : DocumentWindow (p->getDisplayName() + " - controls", P().bg1, DocumentWindow::closeButton, true), plugin (p)
    {
        open().add (this);
        getProperties().set ("maxDialog", true);          // (2026-12-26, c7-1) closed with its project: a slider moved after that crashed
        PluginWindow::onCloseGeneric = [] (te::Plugin& pl) { for (int i = open().size(); --i >= 0;) if (open()[i]->plugin.get() == &pl) delete open()[i]; };
        setUsingNativeTitleBar (true); setResizable (true, false); setAlwaysOnTop (true);
        setContentOwned (new GenericPluginPanel (p), true);
        centreWithSize (getWidth(), getHeight()); setVisible (true);
        startTimer (250);
    }
    ~GenericPluginWindow() override { stopTimer(); open().removeFirstMatchingValue (this); }
    // (2026-12-26, c7-1) the plug-in (or its track) was deleted: its controls close too. Only its state is asked, not the project
    void timerCallback() override { if (! plugin->state.getRoot().hasType (te::IDs::EDIT)) { stopTimer(); closeButtonPressed(); } }
    void closeButtonPressed() override { MessageManager::callAsync ([sp = SafePointer<GenericPluginWindow> (this)] { delete sp.getComponent(); }); }
    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::escapeKey) { closeButtonPressed(); return true; }
        return (PluginWindow::onKey && PluginWindow::onKey (k)) || DocumentWindow::keyPressed (k);
    }
    te::Plugin::Ptr plugin;
};
inline void showGenericControls (te::Plugin::Ptr plugin)
{
    for (auto* w : GenericPluginWindow::open()) if (w->plugin == plugin) { w->toFront (true); return; }
    new GenericPluginWindow (plugin);
}

//==============================================================================
// Plugins are scanned in a separate process: a plugin that crashes while being
// scanned (some copy-protected or broken VST3/AU) can't take Max Studio down.
bool maxPerfFlag (const char* key, bool def);     // Settings > Performance (defined in Main.cpp)

class MaxEngineBehaviour : public te::EngineBehaviour
{
public:
    // room for 16 inserts + instrument + up to 12 sends + volume / meter on a track, and a full master chain
    // (the engine's defaults are 16 per track and only 4 on the master, so the 4th master plugin silently failed)
    te::EditLimits getEditLimits() override
    {
        te::EditLimits l;
        l.maxPluginsOnClip = 16;
        l.maxPluginsOnTrack = 64;
        l.maxNumMasterPlugins = 32;
        return l;
    }
    bool canScanPluginsOutOfProcess() override { return true; }
    // a clip whose file has another sample rate than the session: resampled with a real sinc filter (the engine's
    // default, Lagrange, left the residual at -28 dB with sidebands; sinc is clean)
    ClipDefaults getClipDefaults() override { ClipDefaults d; d.resamplingQuality = te::ResamplingQuality::sincMedium; return d; }
    // efficiency (Settings > Performance)
    bool enableReadAheadForTimeStretchNodes() override { return maxPerfFlag ("perf.readAhead", true); }
    bool shouldBypassedPluginsBeRemovedFromPlaybackGraph() override { return maxPerfFlag ("perf.dropBypassed", false); }
    // (2026-12-26, sound-7) a muted track sends nothing to the buses, also when it runs on as the key of a side-chain
    bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin&) override { return false; }
    // (2026-12-26, ideas-A 1) Settings > Recording: the track's old clips are silent where a new audio take runs
    bool muteTrackContentsWhilstRecording() override { return maxPerfFlag ("rec.muteUnder", true); }
    // Settings > Performance > Audio threads (0 = every core)
    int getNumberOfCPUsToUseForAudio() override
    {
        // 0 = automatic: at most 4 (2026-11-13: all 10 cores of an M4, the efficiency cores too, left the audio thread
        // waiting for workers at 2-3 % load; a few fast cores keep up and wake in time)
        auto n = Settings::get().getIntValue ("perf.cpus", 0);
        // (the audioperf test: AUDIOPERF_CPUS=N sets it for that run only, nothing saved)
        if (auto e = SystemStats::getEnvironmentVariable ("AUDIOPERF_CPUS", {}); e.isNotEmpty()) n = e.getIntValue();
        const int full = n > 0 ? jlimit (1, SystemStats::getNumCpus(), n) : jlimit (1, 4, SystemStats::getNumCpus());
        return full;     // (review P2: no fewer threads while stopped - the pool is never rebuilt at Play)
    }
    // (302) stopped with the plug-ins resting: 2 audio threads instead of every core. Measured: with all plug-ins
    // resting the stopped load stayed 4.7 % - the graph's 10 threads waking for every block. Play gives them back
    // (Project::wakeForPlay, before the transport starts). Set by Project::IdleTracks, read by updateNumCPUs().
    static inline std::atomic<bool> stoppedLight { false };
};

//==============================================================================
class MaxUIBehaviour : public te::UIBehaviour
{
public:
    // the open project: MIDI controller mappings / MIDI learn go to it
    static inline te::Edit* focusedEdit = nullptr;
    te::Edit* getCurrentlyFocusedEdit() override { return focusedEdit; }
    te::Edit* getLastFocusedEdit() override      { return focusedEdit; }

    std::unique_ptr<Component> createPluginWindow (te::PluginWindowState& pws) override
    {
        if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void recreatePluginWindowContentAsync (te::Plugin& p) override
    {
        if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    void showWarningMessage (const String& message) override
    {
        std::cout << "WARNING " << message << std::endl;
        if (message.containsIgnoreCase ("submix")) return;      // internal note, not for the user
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Studio", message);
    }

    // Tracktion's base class does nothing here, which is why renders never ran.
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
    {
        struct Runner : public ThreadWithProgressWindow
        {
            Runner (te::ThreadPoolJobWithProgress& j)
                : ThreadWithProgressWindow (j.getJobName().isNotEmpty() ? j.getJobName() : String ("Rendering"), true, true), task (j) {}
            void run() override
            {
                while (! threadShouldExit())
                {
                    if (task.runJob() != ThreadPoolJob::jobNeedsRunningAgain) break;
                    setProgress (jlimit (0.0, 1.0, (double) task.getCurrentTaskProgress()));
                }
                if (threadShouldExit()) task.signalJobShouldExit();
            }
            te::ThreadPoolJobWithProgress& task;
        };
       #if JUCE_MODAL_LOOPS_PERMITTED
        // (2026-12-26, design-11) our own panel is open for this work already (Freeze): the bar and Cancel go there, no second window
        Component::SafePointer<Jobs::Overlay> panel (Jobs::Overlay::shown());
        if (const int card = Jobs::currentJob; card != 0 && MessageManager::existsAndIsCurrentThread() && panel != nullptr && panel->isShowing())
        {
            struct Worker : public Thread
            {
                Worker (te::ThreadPoolJobWithProgress& j, int c) : Thread ("render"), task (j), card (c) {}
                void run() override
                {
                    while (! threadShouldExit())
                    {
                        if (task.runJob() != ThreadPoolJob::jobNeedsRunningAgain) break;
                        Jobs::update (card, jlimit (0.0f, 1.0f, task.getCurrentTaskProgress()));
                    }
                    if (threadShouldExit()) task.signalJobShouldExit();
                }
                te::ThreadPoolJobWithProgress& task;
                const int card;
            };
            Jobs::setCancellable (card, true);
            panel->enterModalState (false);                 // (as the progress window did: nothing else can be clicked meanwhile)
            {
                Worker w (job, card);
                w.startThread();
                while (w.isThreadRunning())
                {
                    if (Jobs::isCancelled (card)) w.signalThreadShouldExit();
                    if (! MessageManager::getInstance()->runDispatchLoopUntil (20)) break;       // (the app quits)
                }
                w.stopThread (-1);
            }
            if (panel != nullptr) panel->exitModalState (0);
            Jobs::setCancellable (card, false);
            return;
        }
        Runner r (job);
        r.runThread();
       #else
        while (job.runJob() == ThreadPoolJob::jobNeedsRunningAgain) {}
       #endif
    }

    void showWarningAlert (const String& title, const String& message) override
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, title, message);
    }
};
