#pragma once
// Settings > Audio & Performance > Device (design/ds_fixes_2026-11-14.png, approved by the user 2026-11-14 10:55):
// our own rows instead of the stock device selector ("<< none >>", right-aligned labels, empty space):
//   a red banner when no output device runs, Output (with its state and a test tone), Input (with a level meter),
//   Sample rate and Buffer as chips (the buffer's time beside it), Channels (inputs / outputs menus).
// Every change goes through AudioDeviceManager::setAudioDeviceSetup, as the stock selector did (the engine follows it).
#include "Common.h"

class AudioDevicePanel : public Component, private ChangeListener, private Timer
{
public:
    explicit AudioDevicePanel (AudioDeviceManager& m) : dm (m)
    {
        for (auto* c : { &outBox, &inBox, &typeBox }) { addAndMakeVisible (*c); c->setJustificationType (Justification::centredLeft); }
        // (the test tone is the page's own "Test tone" row below)
        for (auto* b : { &inChB, &outChB }) addAndMakeVisible (*b);
        outBox.onChange = [this] { choose (true); };
        inBox.onChange = [this] { choose (false); };
        typeBox.onChange = [this]
        {
            const auto t = typeBox.getText();
            if (t.isNotEmpty() && t != dm.getCurrentAudioDeviceType()) dm.setCurrentAudioDeviceType (t, true);
        };
        inChB.onClick = [this] { channelMenu (true); };
        outChB.onClick = [this] { channelMenu (false); };
        dm.addChangeListener (this);
        refresh();
        startTimerHz (20);
    }
    ~AudioDevicePanel() override { dm.removeChangeListener (this); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto* d = dm.getCurrentAudioDevice();
        if (auto b = bannerR(); ! b.isEmpty())
        {
            g.setColour (UI::vivid (c.red).withAlpha (0.13f)); g.fillRoundedRectangle (b, 8.0f);
            g.setColour (UI::vivid (c.red).withAlpha (0.55f)); g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);
            g.setColour (c.redText); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));          // (2026-12-26, design-28)
            g.drawText (String (CharPointer_UTF8 ("\xe2\x9a\xa0  No output device: nothing will be heard. Choose one below.")),
                        b.reduced (12, 0), Justification::centredLeft);
        }
        auto card = cardR();
        g.setColour (c.bg2); g.fillRoundedRectangle (card, 10.0f);
        const char* labels[] = { "Driver", "Output", "Input", "Sample rate", "Buffer", "Channels" };
        const char* helps[] = { "The kind of audio device", "Where the mix plays", "What recording takes from (the same device, or another one)",
                                "The project plays at this rate; renders can use another",
                                "Smaller = less delay when playing live; bigger = more plug-ins before dropouts",
                                "Which inputs / outputs Max Studio uses" };
        for (int i = 0; i < numRows; ++i)
        {
            if (! rowShown (i)) continue;
            auto r = rowR (i);
            if (i != firstShownRow()) { g.setColour (c.bg0.withAlpha (0.6f)); g.fillRect (r.withHeight (1.0f).reduced (1, 0)); }
            auto l = r.reduced (14, 0).withRight (controlArea (i).getX() - 10.0f);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText (labels[i], l.withTrimmedBottom (r.getHeight() * 0.45f), Justification::bottomLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText (helps[i], l.withTrimmedTop (r.getHeight() * 0.55f).toNearestInt(), Justification::topLeft, 2, 0.9f);      // (2026-12-26, design-27: a long one breaks into two lines)
            if (d == nullptr && (i == rowRate || i == rowBuf)) g.drawText ("-", controlArea (i), Justification::centredLeft);
        }
        // Output: running state
        {
            auto s = stateR();
            const bool running = d != nullptr && d->isPlaying();
            g.setColour (running ? UI::vivid (c.green) : c.text3); g.fillEllipse (Rectangle<float> (9, 9).withCentre ({ s.getX() + 6, s.getCentreY() }));
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText (running ? "running" : "stopped", s.withTrimmedLeft (16), Justification::centredLeft);
        }
        // Input level
        {
            auto m = meterR();
            g.setColour (c.bg0); g.fillRoundedRectangle (m, 4.0f);
            g.setColour (UI::vivid (c.green)); g.fillRoundedRectangle (m.withWidth (m.getWidth() * inShown), 4.0f);
        }
        // chips
        g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        for (auto& ch : chips)
        {
            g.setColour (ch.on ? c.neutralOn : c.bg3); g.fillRoundedRectangle (ch.r, ch.r.getHeight() * 0.5f);      // (design-16)
            g.setColour (ch.on ? c.onNeutral() : c.text2); g.drawText (ch.label, ch.r, Justification::centred);
        }
        if (d != nullptr)
        {
            const double sr = jmax (1.0, d->getCurrentSampleRate());
            const int buf = d->getCurrentBufferSizeSamples();
            const double ms = 1000.0 * buf / sr, total = 1000.0 * (d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() + 2 * buf) / sr;
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (String (ms, 1) + " ms  (in + out " + String (total, 1) + " ms)", bufTextR(), Justification::centredLeft);
        }
    }

    void resized() override { layout(); }

    void mouseUp (const MouseEvent& e) override
    {
        for (auto& ch : chips)
            if (ch.r.contains (e.position))
            {
                auto setup = dm.getAudioDeviceSetup();
                if (ch.rate > 0) setup.sampleRate = ch.rate; else setup.bufferSize = ch.buffer;
                apply (setup);
                return;
            }
    }

private:
    AudioDeviceManager& dm;
    ComboBox typeBox, outBox, inBox;
    TextButton inChB, outChB;
    struct Chip { Rectangle<float> r; String label; double rate = 0; int buffer = 0; bool on = false; };
    std::vector<Chip> chips;
    float inShown = 0; int tick = 0;
    AudioDeviceManager::LevelMeter::Ptr inLevel = dm.getInputLevelGetter();
    enum { rowType, rowOut, rowIn, rowRate, rowBuf, rowCh, numRows };

    bool noDevice() const { return dm.getCurrentAudioDevice() == nullptr; }
    bool rowShown (int i) const { return i != rowType || dm.getAvailableDeviceTypes().size() > 1; }
    int firstShownRow() const { return rowShown (rowType) ? rowType : rowOut; }
    Rectangle<float> bannerR() const  { return noDevice() ? Rectangle<float> (0, 0, (float) getWidth(), 44) : Rectangle<float>(); }
    Rectangle<float> sectionR() const { const float top = noDevice() ? 48.0f : 0.0f; return { 2, top, 300, 0 }; }
    Rectangle<float> cardR() const
    {
        int n = 0; for (int i = 0; i < numRows; ++i) if (rowShown (i)) ++n;
        return { 0, sectionR().getBottom() + 6, (float) getWidth(), n * 58.0f };
    }
    Rectangle<float> rowR (int i) const
    {
        int k = 0; for (int j = 0; j < i; ++j) if (rowShown (j)) ++k;
        auto c = cardR(); return { c.getX(), c.getY() + k * 58.0f, c.getWidth(), 58.0f };
    }
    Rectangle<float> controlArea (int i) const { auto r = rowR (i); return r.withTrimmedLeft (jmin (380.0f, r.getWidth() * 0.42f)).reduced (14, 13); }
    Rectangle<float> stateR() const { auto a = controlArea (rowOut); return a.removeFromRight (98).withTrimmedLeft (8); }
    Rectangle<float> meterR() const { auto a = controlArea (rowIn); return a.removeFromRight (180).withSizeKeepingCentre (180, 8); }
    Rectangle<float> bufTextR() const { auto r = rowR (rowBuf); return controlArea (rowBuf).withY (r.getY() + 35).withHeight (16); }      // (2026-12-26, render-settings-16: under the chips, beside them 1024 and 2048 had no room)

    void layout()
    {
        if (rowShown (rowType)) typeBox.setBounds (controlArea (rowType).withWidth (280).toNearestInt());
        typeBox.setVisible (rowShown (rowType));
        {
            auto a = controlArea (rowOut);
            a.removeFromRight (98);
            outBox.setBounds (a.toNearestInt());
        }
        { auto a = controlArea (rowIn); a.removeFromRight (196); inBox.setBounds (a.toNearestInt()); }
        { auto a = controlArea (rowCh); outChB.setBounds (a.removeFromRight (130).toNearestInt()); a.removeFromRight (10); inChB.setBounds (a.removeFromRight (130).toNearestInt()); }
        makeChips();
        repaint();
    }

    void makeChips()
    {
        chips.clear();
        auto* d = dm.getCurrentAudioDevice();
        if (d == nullptr) return;
        auto addRow = [this] (Rectangle<float> a, std::vector<Chip> list)
        {
            // (render-settings-16) none is left out: too many for the row = all a little narrower
            auto wide = [] (const Chip& ch) { return GlyphArrangement::getStringWidth (Font (FontOptions (UI::fs (11.5f), Font::bold)), ch.label) + 22.0f; };
            float total = -8.0f; for (auto& ch : list) total += wide (ch) + 8.0f;
            const float k = total > a.getWidth() ? a.getWidth() / total : 1.0f;
            float x = a.getX();
            for (auto& ch : list)
            {
                const float w = wide (ch) * k;
                ch.r = { x, a.getCentreY() - 12, w, 24 };
                x += w + 8.0f * k;
                chips.push_back (ch);
            }
        };
        std::vector<Chip> rates;
        for (auto r : d->getAvailableSampleRates())
            if (r >= 22050 && r <= 192000)
                rates.push_back ({ {}, std::fmod (r, 1000.0) == 0 ? String ((int) (r / 1000)) : String (r / 1000.0, 1), r, 0, std::abs (r - d->getCurrentSampleRate()) < 1 });
        if (! rates.empty()) rates.back().label << " kHz";
        addRow (controlArea (rowRate), rates);
        std::vector<Chip> bufs;
        for (auto b : d->getAvailableBufferSizes())
            if (b >= 32 && b <= 2048 && (b & (b - 1)) == 0)
                bufs.push_back ({ {}, String (b), 0, b, b == d->getCurrentBufferSizeSamples() });
        if (bufs.empty())    // a device that lists odd sizes: show them all
            for (auto b : d->getAvailableBufferSizes()) bufs.push_back ({ {}, String (b), 0, b, b == d->getCurrentBufferSizeSamples() });
        addRow (controlArea (rowBuf).withY (rowR (rowBuf).getY() + 7).withHeight (24), bufs);
    }

    void refresh()
    {
        typeBox.clear (dontSendNotification);
        int ti = 1;
        for (auto* t : dm.getAvailableDeviceTypes()) typeBox.addItem (t->getTypeName(), ti++);
        typeBox.setText (dm.getCurrentAudioDeviceType(), dontSendNotification);
        outBox.clear (dontSendNotification); inBox.clear (dontSendNotification);
        if (auto* type = dm.getCurrentDeviceTypeObject())
        {
            type->scanForDevices();
            int i = 1;
            for (auto& n : type->getDeviceNames (false)) outBox.addItem (n, i++);
            inBox.addItem ("None (no recording)", 1000);
            i = 1;
            for (auto& n : type->getDeviceNames (true)) inBox.addItem (n, i++);
        }
        const auto setup = dm.getAudioDeviceSetup();
        outBox.setText (setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName : String(), dontSendNotification);
        if (setup.outputDeviceName.isEmpty()) outBox.setTextWhenNothingSelected ("Choose an output");
        inBox.setTextWhenNothingSelected ("Choose an input");
        if (setup.inputDeviceName.isEmpty()) inBox.setSelectedId (1000, dontSendNotification);
        else inBox.setText (setup.inputDeviceName, dontSendNotification);
        auto* d = dm.getCurrentAudioDevice();
        auto count = [] (const BigInteger& b) { return b.countNumberOfSetBits(); };
        inChB.setButtonText (d != nullptr ? "Inputs " + String (count (d->getActiveInputChannels())) + String (CharPointer_UTF8 (" \xe2\x96\xbe")) : String ("Inputs"));
        outChB.setButtonText (d != nullptr ? "Outputs " + String (count (d->getActiveOutputChannels())) + String (CharPointer_UTF8 (" \xe2\x96\xbe")) : String ("Outputs"));
        for (auto* b : { &inChB, &outChB }) b->setEnabled (d != nullptr);
        layout();
    }

    void choose (bool output)
    {
        auto setup = dm.getAudioDeviceSetup();
        if (output) setup.outputDeviceName = outBox.getText();
        else setup.inputDeviceName = inBox.getSelectedId() == 1000 ? String() : inBox.getText();
        (output ? setup.useDefaultOutputChannels : setup.useDefaultInputChannels) = true;      // (2026-12-26, render-settings-44: the other side keeps its channels)
        apply (setup);
    }

    // (2026-12-26, render-settings-44) a channel in the menu: a click ticks it and the menu stays open; index -1 = all, -2 = none
    struct ChannelItem : public PopupMenu::CustomComponent
    {
        ChannelItem (const String& n, std::shared_ptr<BigInteger> b, int i, int num) : PopupMenu::CustomComponent (false), name (n), bits (std::move (b)), index (i), count (num) {}
        String name; std::shared_ptr<BigInteger> bits; int index, count;
        void getIdealSize (int& w, int& h) override { w = GlyphArrangement::getStringWidthInt (Font (FontOptions (UI::fs (13.0f))), name) + 60; h = 22; }
        void paint (Graphics& g) override
        {
            auto r = getLocalBounds();
            if (isItemHighlighted()) { g.setColour (P().text.withAlpha (0.10f)); g.fillRect (r); }
            g.setColour (P().text);
            if (index >= 0 && (*bits)[index]) { const auto tick = getLookAndFeel().getTickShape (1.0f); g.fillPath (tick, tick.getTransformToScaleToFit (r.removeFromLeft (26).toFloat().reduced (8, 6), true)); }
            g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (name, getLocalBounds().withTrimmedLeft (28), Justification::centredLeft, true);
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (! getLocalBounds().contains (e.getPosition())) return;
            if (index >= 0) bits->setBit (index, ! (*bits)[index]);
            else { bits->clear(); if (index == -1) bits->setRange (0, count, true); }
            if (auto* p = getParentComponent()) p->repaint();
        }
    };

    void apply (const AudioDeviceManager::AudioDeviceSetup& setup)
    {
        const auto err = dm.setAudioDeviceSetup (setup, true);
        if (err.isNotEmpty())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Audio device", "The device could not be set up:\n" + err);
        refresh();
    }

    void channelMenu (bool inputs)
    {
        auto* d = dm.getCurrentAudioDevice();
        if (d == nullptr) return;
        const auto names = inputs ? d->getInputChannelNames() : d->getOutputChannelNames();
        const auto active = inputs ? d->getActiveInputChannels() : d->getActiveOutputChannels();
        PopupMenu m;
        m.addSectionHeader (inputs ? "Inputs Max Studio uses" : "Outputs Max Studio uses");
        // (2026-12-26, render-settings-44) tick as many as needed: the device starts again once, when the menu closes
        auto bits = std::make_shared<BigInteger> (active);
        const auto device = d->getName();
        m.addCustomItem (names.size() + 1, std::make_unique<ChannelItem> ("All", bits, -1, names.size()), nullptr, "All");
        m.addCustomItem (names.size() + 2, std::make_unique<ChannelItem> ("None", bits, -2, names.size()), nullptr, "None");
        m.addSeparator();
        for (int i = 0; i < names.size(); ++i)
            m.addCustomItem (i + 1, std::make_unique<ChannelItem> (names[i], bits, i, names.size()), nullptr, names[i]);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (inputs ? &inChB : &outChB), [sp = SafePointer<AudioDevicePanel> (this), inputs, bits, active, device] (int)
        {
            if (sp == nullptr || *bits == active) return;
            if (auto* now = sp->dm.getCurrentAudioDevice(); now == nullptr || now->getName() != device) return;      // (another device meanwhile)
            auto setup = sp->dm.getAudioDeviceSetup();
            (inputs ? setup.inputChannels : setup.outputChannels) = *bits;
            (inputs ? setup.useDefaultInputChannels : setup.useDefaultOutputChannels) = false;
            sp->apply (setup);
        });
    }

    void changeListenerCallback (ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override
    {
        const float lvl = inLevel != nullptr ? (float) inLevel->getCurrentLevel() : 0.0f;
        const float v = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (lvl, -60.0f) + 60.0f) / 60.0f);
        if (std::abs (v - inShown) > 0.004f) { inShown = v > inShown ? v : inShown + (v - inShown) * 0.25f; repaint (meterR().expanded (2).toNearestInt()); }
        if (++tick % 10 == 0) repaint (stateR().expanded (14, 4).toNearestInt());
    }
};
