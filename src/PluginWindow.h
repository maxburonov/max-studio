#pragma once
#include "Common.h"

//==============================================================================
// Generic editor for Tracktion built-in plugins (they have no GUI of their own)
struct InternalPluginEditor : public te::Plugin::EditorComponent
{
    InternalPluginEditor (te::Plugin& p) : plugin (p)
    {
        for (auto param : plugin.getAutomatableParameters())
        {
            auto* row = rows.add (new Row (*param));
            addAndMakeVisible (row);
        }
        setSize (380, jmax (60, rows.size() * 34 + 16));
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
        Row (te::AutomatableParameter& p) : param (p)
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
        te::AutomatableParameter& param;
        Label label;
        Slider slider;
    };

    te::Plugin& plugin;
    OwnedArray<Row> rows;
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
        p.flushPluginStateToValueTree();
        return p.state.getProperty (te::IDs::state).toString();
    }
    inline bool save (te::ExternalPlugin& p, const File& f)
    {
        XmlElement x ("MAXPRESET");
        x.setAttribute ("plugin", p.getName());
        x.setAttribute ("state", stateOf (p));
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
        if (p.wetGain != nullptr && x->hasAttribute ("wet")) p.wetGain->setParameter ((float) x->getDoubleAttribute ("wet"), sendNotification);
        if (p.dryGain != nullptr && x->hasAttribute ("dry")) p.dryGain->setParameter ((float) x->getDoubleAttribute ("dry"), sendNotification);
        p.flushPluginStateToValueTree();
        return true;
    }
}

void showGenericControls (te::Plugin::Ptr plugin);     // (below, after GenericPluginPanel)

class PluginFrame : public Component, private Timer
{
public:
    static constexpr int headerH = 36;

    PluginFrame (te::Plugin& p, Component& ed) : plugin (p), editor (ed), ext (dynamic_cast<te::ExternalPlugin*> (&p))
    {
        addAndMakeVisible (editor);
        for (auto* b : { &power, &presetB, &prevB, &nextB, &aB, &bB, &scB, &moreB })
            addAndMakeVisible (b);
        moreB.onClick = [this] { showMoreMenu(); };
        moreB.setTooltip ("More: generic controls, randomize, rename, reload");
        power.onClick = [this] { plugin.setEnabled (! plugin.isEnabled()); repaint(); };
        power.setTooltip ("Bypass (the plugin is skipped)");
        presetB.onClick = [this] { showPresetMenu(); };
        presetB.setTooltip ("Presets: factory and your own, Save, Set as default (new instances open with it)");
        prevB.onClick = [this] { stepPreset (-1); };
        nextB.onClick = [this] { stepPreset (1); };
        prevB.setTooltip ("Previous preset"); nextB.setTooltip ("Next preset");
        aB.onClick = [this] { switchAB (0); };
        bB.onClick = [this] { switchAB (1); };
        aB.setTooltip ("A / B: compare two settings (the other one is remembered)"); bB.setTooltip (aB.getTooltip());
        scB.onClick = [this] { showSidechainMenu(); };
        scB.setVisible (plugin.canSidechain());
        scB.setTooltip ("Side chain: which track feeds the plugin's side-chain input");
        const bool hasPresets = ext != nullptr;
        for (auto* b : { &presetB, &prevB, &nextB, &aB, &bB }) b->setVisible (hasPresets);
        if (ext != nullptr && ! ext->isSynth() && ext->wetGain != nullptr && ext->dryGain != nullptr)
        {
            addAndMakeVisible (mix);
            mix.value = ext->wetGain->getCurrentValue();
            mix.onStart = [this] { plugin.edit.getUndoManager().beginNewTransaction (plugin.getName() + ": mix"); };
            mix.onChange = [this] (float m)
            {
                ext->wetGain->setParameter (m, sendNotification);
                ext->dryGain->setParameter (1.0f - m, sendNotification);
            };
            mix.setTooltip ("Dry / wet: drag or scroll (Shift = fine); double-click = 100% wet");
        }
        updateLabels();
        startTimerHz (4);
        setSize (jmax (editor.getWidth(), 520), editor.getHeight() + headerH);
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().removeFromTop (headerH).toFloat();
        auto& c = P();
        g.setGradientFill (ColourGradient (c.bg3.brighter (0.06f), 0, r.getY(), c.bg2.darker (0.15f), 0, r.getBottom(), false));
        g.fillRect (r);
        g.setColour (Colours::black.withAlpha (0.45f)); g.fillRect (r.removeFromBottom (1.0f));
        // PDC (latency) at the far right
        if (latencySamples > 0)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText ("PDC " + String (latencySamples), latencyArea, Justification::centredRight);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto h = r.removeFromTop (headerH).reduced (8, 6);
        power.setBounds (h.removeFromLeft (24)); h.removeFromLeft (8);
        if (presetB.isVisible())
        {
            presetB.setBounds (h.removeFromLeft (jmin (200, jmax (120, h.getWidth() / 3)))); h.removeFromLeft (3);
            prevB.setBounds (h.removeFromLeft (22)); h.removeFromLeft (2);
            nextB.setBounds (h.removeFromLeft (22)); h.removeFromLeft (10);
            aB.setBounds (h.removeFromLeft (26)); h.removeFromLeft (2); bB.setBounds (h.removeFromLeft (26)); h.removeFromLeft (10);
        }
        moreB.setBounds (h.removeFromRight (26)); h.removeFromRight (8);
        latencyArea = h.removeFromRight (latencySamples > 0 ? 64 : 0);
        if (mix.isVisible()) { mix.setBounds (h.removeFromRight (96)); h.removeFromRight (8); }
        if (scB.isVisible()) scB.setBounds (h.removeFromRight (jmin (190, jmax (110, h.getWidth()))));
        // the plugin's own GUI keeps its size, centred when the header is wider
        editor.setBounds (r.withSizeKeepingCentre (editor.getWidth(), r.getHeight()).withY (headerH));
    }

    void childBoundsChanged (Component* c) override
    {
        if (c == &editor)
        {
            auto w = jmax (editor.getWidth(), 520), hgt = editor.getHeight() + headerH;
            if (getWidth() != w || getHeight() != hgt) setSize (w, hgt);
        }
    }

private:
    // ---- small header buttons, drawn to match the app
    struct HeaderButton : public Button
    {
        enum Kind { power, text, arrowL, arrowR, ab, sidechain } kind;
        String label;
        std::function<bool()> lit;
        std::function<Colour()> dot;
        HeaderButton (Kind k, String l = {}) : Button (l), kind (k), label (std::move (l)) {}
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto& c = P();
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            bool on = lit && lit();
            if (kind == power)
            {
                auto col = on ? Colour (0xff3ddc84) : c.text3;          // green = running, grey = bypassed
                g.setColour (col.withAlpha (over ? 0.25f : 0.14f)); g.fillEllipse (r);
                auto ir = r.reduced (6.0f);
                Path p; p.addCentredArc (ir.getCentreX(), ir.getCentreY(), ir.getWidth() / 2, ir.getHeight() / 2, 0, 0.6f, MathConstants<float>::twoPi - 0.6f, true);
                g.setColour (col); g.strokePath (p, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
                g.drawLine (ir.getCentreX(), ir.getY() - 1.0f, ir.getCentreX(), ir.getCentreY(), 1.8f);
                return;
            }
            auto bg = on ? c.accent.withAlpha (0.85f) : c.bg0.withAlpha (over ? 0.9f : 0.7f);
            if (down) bg = bg.brighter (0.1f);
            g.setColour (bg); g.fillRoundedRectangle (r, 5.0f);
            g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (UI::crisp (r, 1.0f), 5.0f, 1.0f);
            g.setColour (on ? Colours::white : c.text);
            if (kind == arrowL || kind == arrowR)
            {
                auto cx = r.getCentreX(), cy = r.getCentreY();
                Path t; if (kind == arrowL) t.addTriangle (cx + 3, cy - 4.5f, cx + 3, cy + 4.5f, cx - 3.5f, cy);
                        else t.addTriangle (cx - 3, cy - 4.5f, cx - 3, cy + 4.5f, cx + 3.5f, cy);
                g.fillPath (t);
                return;
            }
            g.setFont (FontOptions (UI::fs (kind == ab ? 11.5f : 11.0f), Font::bold));
            auto tr = kind == ab ? r : r.reduced (8.0f, 0.0f);
            if (kind == sidechain)
            {
                auto d = tr.removeFromLeft (10.0f).withSizeKeepingCentre (8.0f, 8.0f);
                g.setColour (dot ? dot() : c.text3); g.fillEllipse (d);
                tr.removeFromLeft (6.0f);
                g.setColour (on ? Colours::white : c.text);
            }
            if (kind == text)
            {
                // a little chevron on the right: it is a menu
                auto ch = tr.removeFromRight (10.0f);
                Path t; t.addTriangle (ch.getX() + 1, ch.getCentreY() - 2, ch.getRight() - 1, ch.getCentreY() - 2, ch.getCentreX(), ch.getCentreY() + 3);
                g.setColour (c.text3); g.fillPath (t);
                g.setColour (c.text);
            }
            g.drawText (label, tr, kind == ab ? Justification::centred : Justification::centredLeft, true);
        }
    };

    te::Plugin& plugin;
    Component& editor;
    te::ExternalPlugin* ext = nullptr;
    HeaderButton power { HeaderButton::power }, presetB { HeaderButton::text, "Default" }, prevB { HeaderButton::arrowL }, nextB { HeaderButton::arrowR },
                 aB { HeaderButton::ab, "A" }, bB { HeaderButton::ab, "B" }, moreB { HeaderButton::ab, String (CharPointer_UTF8 ("\xe2\x8b\xaf")) }, scB { HeaderButton::sidechain, "Side chain: off" };
    // dry / wet: a pill that fills with the wet amount
    struct MixPill : public Component, public SettableTooltipClient
    {
        float value = 1.0f, startValue = 1.0f;
        std::function<void()> onStart;
        std::function<void (float)> onChange;
        void set (float v) { v = jlimit (0.0f, 1.0f, v); if (v != value) { value = v; if (onChange) onChange (v); repaint(); } }
        void paint (Graphics& g) override
        {
            auto& c = P();
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (c.bg0.withAlpha (0.8f)); g.fillRoundedRectangle (r, 5.0f);
            { Graphics::ScopedSaveState ss (g);
              Path clip; clip.addRoundedRectangle (r, 5.0f); g.reduceClipRegion (clip);
              g.setColour (c.accent.withAlpha (0.55f)); g.fillRect (r.withWidth (r.getWidth() * value)); }
            g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (UI::crisp (r, 1.0f), 5.0f, 1.0f);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
            g.drawText ("Mix " + String (roundToInt (value * 100.0f)) + "%", r, Justification::centred);
        }
        void mouseDown (const MouseEvent&) override { startValue = value; if (onStart) onStart(); }
        void mouseDrag (const MouseEvent& e) override
        {
            auto d = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / (e.mods.isShiftDown() ? 600.0f : 150.0f);
            set (startValue + d);
        }
        void mouseDoubleClick (const MouseEvent&) override { if (onStart) onStart(); set (1.0f); }
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override { set (value + (w.deltaY > 0 ? 0.05f : -0.05f)); }
    } mix;
    Rectangle<int> latencyArea;
    int latencySamples = 0;
    String presetName { "Default" };
    MemoryBlock abState[2];
    int abSlot = 0;

    void timerCallback() override
    {
        // follow changes made elsewhere (bypass from the mixer, latency, side chain)
        auto lat = ext != nullptr && ext->getAudioPluginInstance() != nullptr ? ext->getAudioPluginInstance()->getLatencySamples() : 0;
        if (lat != latencySamples) { latencySamples = lat; resized(); repaint(); }
        updateLabels();
        power.repaint();
    }

    void updateLabels()
    {
        power.lit = [this] { return plugin.isEnabled(); };
        aB.lit = [this] { return abSlot == 0; };
        bB.lit = [this] { return abSlot == 1; };
        presetB.label = presetName;
        if (plugin.canSidechain())
        {
            auto id = plugin.getSidechainSourceID();
            te::Track* src = nullptr;
            for (auto t : te::getAudioTracks (plugin.edit)) if (t->itemID == id) src = t;
            scB.label = src != nullptr ? "SC: " + src->getName() : String ("Side chain: off");
            scB.lit = [this] { return plugin.getSidechainSourceID().isValid(); };
            scB.dot = [this]
            {
                for (auto t : te::getAudioTracks (plugin.edit)) if (t->itemID == plugin.getSidechainSourceID()) return t->getColour().isTransparent() ? P().accent : t->getColour();
                return P().text3;
            };
            scB.repaint();
        }
        presetB.repaint();
    }

    // ---- presets
    void showPresetMenu()
    {
        if (ext == nullptr) return;
        PopupMenu m;
        auto& d = ext->desc;
        auto user = PluginPresets::list (d);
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
                                 [this, i] { plugin.edit.getUndoManager().beginNewTransaction (plugin.getName() + ": preset");
                                             ext->setCurrentProgram (i, true); presetName = ext->getProgramName (i); updateLabels(); });
            m.addSubMenu ("Factory presets", factory);
        }
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Save preset\xe2\x80\xa6")), [this] { savePresetAs(); });
        auto def = PluginPresets::defaultFile (d);
        m.addItem ("Set as default (new instances open like this)", [this, def] { PluginPresets::save (*ext, def); flash ("Default saved"); });
        m.addItem ("Clear the default", def.existsAsFile(), false, [def] { def.deleteFile(); });
        m.addItem ("Reset to factory settings", [this] { resetToFactory(); });
        m.addSeparator();
        m.addItem ("Copy settings", [this] { SystemClipboard::copyTextToClipboard ("MAXPLUGINSTATE:" + PluginPresets::stateOf (*ext)); });
        m.addItem ("Paste settings", [this]
        {
            auto t = SystemClipboard::getTextFromClipboard();
            if (! t.startsWith ("MAXPLUGINSTATE:")) return;
            MemoryBlock mb;
            if (mb.fromBase64Encoding (t.fromFirstOccurrenceOf (":", false, false)))
                if (auto* pi = ext->getAudioPluginInstance()) { pi->setStateInformation (mb.getData(), (int) mb.getSize()); ext->flushPluginStateToValueTree(); }
        });
        m.addItem ("Show presets folder", [d] { PluginPresets::dirFor (d).revealToUser(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presetB));
    }

    void loadPresetFile (const File& f)
    {
        plugin.edit.getUndoManager().beginNewTransaction (plugin.getName() + ": preset");
        if (PluginPresets::load (*ext, f)) { presetName = f.getFileNameWithoutExtension(); mix.value = ext->wetGain != nullptr ? ext->wetGain->getCurrentValue() : 1.0f; mix.repaint(); updateLabels(); }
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
                PluginPresets::save (*ext, PluginPresets::dirFor (ext->desc).getChildFile (name + ".maxpreset"));
                presetName = name; updateLabels();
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
            auto i = (ext->getCurrentProgram() + dir + n) % n;
            ext->setCurrentProgram (i, true);
            presetName = ext->getProgramName (i);
            updateLabels();
        }
    }

    void resetToFactory()
    {
        if (auto* pi = ext->getAudioPluginInstance())
        {
            plugin.edit.getUndoManager().beginNewTransaction (plugin.getName() + ": reset");
            for (auto* prm : pi->getParameters()) prm->setValueNotifyingHost (prm->getDefaultValue());
            ext->flushPluginStateToValueTree();
            presetName = "Default"; updateLabels();
        }
    }

    // A / B: the slot you leave keeps its settings, the slot you go to brings its own back
    void switchAB (int slot)
    {
        if (ext == nullptr || slot == abSlot) return;
        auto* pi = ext->getAudioPluginInstance();
        if (pi == nullptr) return;
        pi->getStateInformation (abState[abSlot]);
        if (abState[slot].getSize() > 0) pi->setStateInformation (abState[slot].getData(), (int) abState[slot].getSize());
        else abState[slot] = abState[abSlot];          // first time: B starts as a copy of A
        abSlot = slot;
        ext->flushPluginStateToValueTree();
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
        m.addItem ("Generic controls (every parameter as a slider)", [this] { showGenericControls (&plugin); });
        if (ext != nullptr)
            m.addItem ("Randomize settings", [this]
            {
                if (auto* pi = ext->getAudioPluginInstance())
                {
                    plugin.edit.getUndoManager().beginNewTransaction (plugin.getName() + ": randomize");
                    Random r;
                    for (auto* prm : pi->getParameters())
                        if (prm->isAutomatable() && ! prm->isMetaParameter() && prm->getName (32).containsIgnoreCase ("bypass") == false
                             && prm->getName (32).containsIgnoreCase ("volume") == false && prm->getName (32).containsIgnoreCase ("output") == false)
                            prm->setValueNotifyingHost (r.nextFloat());
                    ext->flushPluginStateToValueTree();
                    presetName = "Random"; updateLabels();
                }
            });
        m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this]
        {
            auto* aw = new AlertWindow ("Rename plugin", "A name for this plugin (empty = its own name):", MessageBoxIconType::NoIcon);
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
            m.addItem ("Reload plugin", [this] { ext->forceFullReinitialise(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&moreB));
    }

    void flash (const String& msg)
    {
        auto old = presetName;
        presetB.label = msg; presetB.repaint();
        Timer::callAfterDelay (1200, [sp = SafePointer<PluginFrame> (this), old] { if (sp != nullptr) { sp->presetB.label = old; sp->presetB.repaint(); } });
    }
};

//==============================================================================
// Cmd+Z for a plugin's own controls: every knob move in a plugin window (a "gesture") becomes one undo step
class PluginParamUndo : private AudioProcessorListener
{
public:
    explicit PluginParamUndo (te::ExternalPlugin& p) : plugin (&p)
    {
        if (auto* pi = p.getAudioPluginInstance()) { instance = pi; pi->addListener (this); }
    }
    ~PluginParamUndo() override { if (instance != nullptr) instance->removeListener (this); }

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
        MessageManager::callAsync ([pl = plugin, i, oldV, newV, name]
        {
            auto& um = pl->edit.getUndoManager();
            um.beginNewTransaction (pl->getName() + ": " + name);
            um.perform (new Change (pl, i, oldV, newV));
        });
    }
};

class PluginWindow : public DocumentWindow, private Timer
{
public:
    PluginWindow (te::Plugin& plug)
        : DocumentWindow (plug.getName(), P().bg1, DocumentWindow::closeButton, true),
          plugin (plug)
    {
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
        setResizeLimits (100, 50, 4000, 4000);
        setUsingNativeTitleBar (true);
        recreateEditor();
        setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
        updateStoredBounds = true;
        // a plugin window floats over the DAW (like Logic) until it is closed: clicking the arrange
        // or the mixer never hides it. It floats only while Max Studio is the active app, so it does
        // not sit over other programs.
        startTimer (250);
        timerCallback();
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin)) paramUndo = std::make_unique<PluginParamUndo> (*ext);
    }

    void timerCallback() override
    {
        // over Max Studio while it is in front (Settings > Plugins: can be switched off)
        auto front = Process::isForegroundProcess() && Settings::get().getBoolValue ("plugins.onTop", true);
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
    }

    ~PluginWindow() override
    {
        stopTimer();
        updateStoredBounds = false;
        plugin.edit.flushPluginStateIfNeeded (plugin);
        setEditor (nullptr);
    }

    static std::unique_ptr<Component> create (te::Plugin& plugin)
    {
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
            if (ext->getAudioPluginInstance() == nullptr)
                return nullptr;

        auto w = std::make_unique<PluginWindow> (plugin);
        if (w->getEditor() == nullptr)
            return {};

        w->setVisible (true);
        w->toFront (true);
        w->nudgeLater();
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

    void recreateEditor()
    {
        setEditor (nullptr);
        auto ed = plugin.createEditor();
        if (ed == nullptr && dynamic_cast<te::ExternalPlugin*> (&plugin) == nullptr)
            ed = std::make_unique<InternalPluginEditor> (plugin);
        setEditor (std::move (ed));
    }

    void recreateEditorAsync()
    {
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

inline void showGenericControls (te::Plugin::Ptr plugin)
{
    DialogWindow::LaunchOptions o;
    o.dialogTitle = plugin->getName() + " - controls";
    o.dialogBackgroundColour = P().bg1;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.content.setOwned (new GenericPluginPanel (plugin));
    o.launchAsync();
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
    // Reaper-like efficiency (Settings > Performance)
    bool enableReadAheadForTimeStretchNodes() override { return maxPerfFlag ("perf.readAhead", true); }
    bool shouldBypassedPluginsBeRemovedFromPlaybackGraph() override { return maxPerfFlag ("perf.dropBypassed", false); }
    // Settings > Performance > Audio threads (0 = every core)
    int getNumberOfCPUsToUseForAudio() override
    {
        auto n = Settings::get().getIntValue ("perf.cpus", 0);
        return n > 0 ? jlimit (1, SystemStats::getNumCpus(), n) : jmax (1, SystemStats::getNumCpus());
    }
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
        Runner r (job);
       #if JUCE_MODAL_LOOPS_PERMITTED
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
