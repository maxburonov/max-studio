#pragma once
#include "ChannelStrip.h"

//==============================================================================
// Smart Controls: the selected track's main knobs in one bottom panel —
// volume, pan and the first parameters of a chosen plugin in its chain.
class SmartControls : public Component, private ChangeListener
{
public:
    SmartControls (Project& p) : project (p)
    {
        addAndMakeVisible (pluginBox);
        pluginBox.onChange = [this] { showPlugin (pluginBox.getSelectedItemIndex()); };
        addAndMakeVisible (openB);
        openB.onClick = [this] { if (current) current->showWindowExplicitly(); };
        addAndMakeVisible (volKnob);
        addAndMakeVisible (panKnob);
        project.selectionChanged.addChangeListener (this);
    }

    ~SmartControls() override { project.selectionChanged.removeChangeListener (this); }

    void releaseEdit()
    {
        knobs.clear(); names.clear();
        volKnob.bind (nullptr); panKnob.bind (nullptr);
        current = nullptr; plugins.clear(); track = nullptr;
        pluginBox.clear (dontSendNotification);
    }

    void refresh()
    {
        auto* t = project.selectedAudioTrack();
        track = t;
        plugins.clear();
        pluginBox.clear (dontSendNotification);
        volKnob.bind (nullptr); panKnob.bind (nullptr);
        if (t != nullptr)
        {
            if (auto vp = t->getVolumePlugin())
            {
                volKnob.bind (vp->volParam.get());
                panKnob.bind (vp->panParam.get());
            }
            for (auto pl : t->pluginList.getPlugins())
                if (TrackHelpers::isFxPlugin (*pl) || pl->isSynth())
                    plugins.add (pl);
            for (auto pl : plugins) pluginBox.addItem (pl->getName(), pluginBox.getNumItems() + 1);
        }
        pluginBox.setSelectedItemIndex (0, dontSendNotification);
        showPlugin (plugins.isEmpty() ? -1 : 0);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (0, 0, getWidth(), 1);
        g.setColour (c.text); g.setFont (FontOptions (13.0f, Font::bold));
        g.drawText (track ? track->getName() : String ("No track selected"), header.withWidth (220), Justification::centredLeft);
        g.setColour (c.text3); g.setFont (FontOptions (10.0f, Font::bold));
        g.drawText ("SMART CONTROLS", header.withTrimmedLeft (230).withWidth (140), Justification::centredLeft);

        g.setFont (FontOptions (10.5f));
        auto label = [&] (Component& k, const String& t)
        {
            g.setColour (c.text2);
            g.drawText (t, k.getBounds().withY (k.getBottom()).withHeight (16).expanded (14, 0), Justification::centredTop, true);
        };
        label (volKnob, "Volume");
        label (panKnob, "Pan");
        for (int i = 0; i < knobs.size(); ++i) label (*knobs[i], names[i]);
        if (track && plugins.isEmpty())
        {
            g.setColour (c.text3);
            g.drawText ("No plugins on this track yet", knobArea, Justification::centred);
        }
        g.setColour (c.line);
        g.fillRect (panKnob.getRight() + 18, header.getBottom() + 10, 1, getHeight() - header.getBottom() - 20);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 8);
        header = r.removeFromTop (24);
        auto h = header;
        openB.setBounds (h.removeFromRight (90));
        h.removeFromRight (6);
        pluginBox.setBounds (h.removeFromRight (220));
        r.removeFromTop (6);
        auto row = r.removeFromTop (jmin (70, r.getHeight() - 18));
        volKnob.setBounds (row.removeFromLeft (70).withSizeKeepingCentre (54, 54));
        panKnob.setBounds (row.removeFromLeft (70).withSizeKeepingCentre (54, 54));
        row.removeFromLeft (36);
        knobArea = row.withHeight (row.getHeight() + 18);
        for (auto* k : knobs)
            k->setBounds (row.removeFromLeft (78).withSizeKeepingCentre (54, 54));
    }

private:
    Project& project;
    te::AudioTrack::Ptr track;
    Array<te::Plugin::Ptr> plugins;
    te::Plugin::Ptr current;
    ComboBox pluginBox;
    UI::FlatButton openB { String (juce::CharPointer_UTF8 ("Open plugin\xe2\x80\xa6")) };
    ParamKnob volKnob, panKnob;
    OwnedArray<ParamKnob> knobs;
    StringArray names;
    Rectangle<int> header, knobArea;

    void showPlugin (int index)
    {
        knobs.clear(); names.clear();
        current = isPositiveAndBelow (index, plugins.size()) ? plugins[index] : nullptr;
        openB.setEnabled (current != nullptr);
        if (current != nullptr)
        {
            int n = 0;
            for (auto param : current->getAutomatableParameters())
            {
                if (n >= 12) break;
                auto* k = knobs.add (new ParamKnob());
                k->bind (param);
                addAndMakeVisible (k);
                names.add (param->getParameterShortName (12).isNotEmpty() ? param->getParameterShortName (12) : param->getParameterName());
                ++n;
            }
        }
        resized();
        repaint();
    }

    void changeListenerCallback (ChangeBroadcaster*) override { if (isShowing()) refresh(); }
};

//==============================================================================
// Toolbar: a second row of one-click edit commands under the control bar.
class ToolbarRow : public Component
{
public:
    ToolbarRow (ApplicationCommandManager& cm, Array<CommandID> ids) : commands (cm)
    {
        for (auto id : ids)
        {
            if (id == 0) { buttons.add (nullptr); continue; }   // separator
            auto* b = buttons.add (new UI::FlatButton (commands.getNameOfCommand (id)));
            auto key = commands.getKeyMappings()->getKeyPressesAssignedToCommand (id);
            b->setTooltip (commands.getNameOfCommand (id) + (key.isEmpty() ? String() : "  (" + key.getFirst().getTextDescriptionWithIcons() + ")"));
            b->onClick = [this, id] { commands.invokeDirectly (id, true); };
            addAndMakeVisible (b);
        }
    }

    void paint (Graphics& g) override
    {
        g.fillAll (ThemeManager::get().isLogicTheme() ? Colour (0xff8f8f8f) : P().bg1);
        g.setColour (P().line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14, 5);
        for (auto* b : buttons)
        {
            if (b == nullptr) { r.removeFromLeft (14); continue; }
            auto w = GlyphArrangement::getStringWidthInt (FontOptions (12.0f, Font::bold), b->getButtonText()) + 22;
            b->setBounds (r.removeFromLeft (w));
            r.removeFromLeft (4);
        }
    }

private:
    ApplicationCommandManager& commands;
    OwnedArray<UI::FlatButton> buttons;
};
