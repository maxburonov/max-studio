#pragma once
// Max Plugin Lab: the window (design/plugin_lab_app.png). Plugins on the left, what to collect in the middle, the queue
// and the folder on the right. The measuring itself runs in helper processes (LabWorker.h).
#include "LabWorker.h"

namespace lab
{
namespace col
{
    const Colour bg0 (0xff121214), bg1 (0xff1b1b1e), bg2 (0xff242428), bg3 (0xff2f2f34), bg4 (0xff45454c), line (0xff2b2b30),
                 top (0xff19191c), foot (0xff18181b), sel (0xff1f2a44),
                 text (0xffececef), t2 (0xffb4b4bb), t3 (0xff83838c),
                 blue (0xff1f6bff), pink (0xffff2ec4), green (0xff00c853), red (0xffff3d2e), violet (0xff7c3aed),
                 cyan (0xff00b8d4), teal (0xff00bfa5), magenta (0xffe0249f), orange (0xffff5a1f);
}

inline Font font (float size, bool bold = false) { return Font (FontOptions (size, bold ? Font::bold : Font::plain)); }
inline Font heavy (float size) { return Font (FontOptions (size, Font::bold)).withExtraKerningFactor (0.06f); }
inline Font mono (float size) { return Font (FontOptions (Font::getDefaultMonospacedFontName(), size, Font::plain)); }

//==============================================================================
struct LabLook : LookAndFeel_V4
{
    LabLook()
    {
       #if JUCE_WINDOWS
        setDefaultSansSerifTypefaceName ("Segoe UI");
       #endif
        setColour (ResizableWindow::backgroundColourId, col::bg1);
        setColour (TextEditor::backgroundColourId, col::bg0);
        setColour (TextEditor::outlineColourId, col::bg4);
        setColour (TextEditor::focusedOutlineColourId, col::blue);
        setColour (TextEditor::textColourId, col::text);
        setColour (TextEditor::highlightColourId, col::blue.withAlpha (0.4f));
        setColour (CaretComponent::caretColourId, col::text);
        setColour (ComboBox::backgroundColourId, col::bg0);
        setColour (ComboBox::outlineColourId, col::bg4);
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::arrowColourId, col::t3);
        setColour (PopupMenu::backgroundColourId, col::bg2);
        setColour (PopupMenu::textColourId, col::text);
        setColour (PopupMenu::highlightedBackgroundColourId, col::blue);
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (ListBox::backgroundColourId, Colours::transparentBlack);
        setColour (ScrollBar::thumbColourId, col::bg4);
        setColour (TextButton::buttonColourId, col::bg3);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, col::text);
        setColour (AlertWindow::backgroundColourId, col::bg2);
        setColour (AlertWindow::textColourId, col::text);
        setColour (DocumentWindow::textColourId, col::t2);
        setColour (ToggleButton::textColourId, col::text);
        setColour (ToggleButton::tickColourId, col::blue);
    }
    void drawButtonBackground (Graphics& g, Button& b, const Colour& bgc, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool ghost = b.getProperties()["ghost"];
        const bool go = b.getProperties()["go"];
        Colour fill = go ? col::green : ghost ? Colours::transparentBlack : bgc;
        if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.4f);
        if (over) fill = ghost ? col::bg3.withAlpha (0.6f) : fill.brighter (0.08f);
        if (down) fill = fill.darker (0.1f);
        g.setColour (fill);
        g.fillRoundedRectangle (r, 7.0f);
        if (ghost) { g.setColour (col::bg4); g.drawRoundedRectangle (r, 7.0f, 1.0f); }
    }
    Font getTextButtonFont (TextButton& b, int) override { return font (b.getProperties()["go"] ? 13.5f : 12.5f, true); }
    void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour ((b.getProperties()["go"] ? Colours::white : col::text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), Justification::centred, 1);
    }
    void drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) override
    {
        auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (col::bg0); g.fillRoundedRectangle (r, 7.0f);
        g.setColour (box.hasKeyboardFocus (false) ? col::blue : col::bg4); g.drawRoundedRectangle (r, 7.0f, 1.0f);
        Path p; const float cx = (float) w - 15.0f, cy = (float) h * 0.5f;
        p.addTriangle (cx - 4.0f, cy - 2.0f, cx + 4.0f, cy - 2.0f, cx, cy + 3.0f);
        g.setColour (col::t3); g.fillPath (p);
    }
    Font getComboBoxFont (ComboBox&) override { return font (12.0f, true); }
    void positionComboBoxText (ComboBox& box, Label& l) override
    {
        l.setBounds (4, 1, box.getWidth() - 28, box.getHeight() - 2);
        l.setFont (getComboBoxFont (box));
    }
    void drawPopupMenuBackground (Graphics& g, int w, int h) override
    {
        g.fillAll (col::bg2);
        g.setColour (col::bg4); g.drawRect (0, 0, w, h);
    }
    Font getPopupMenuFont() override { return font (13.0f); }
    void drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& t) override
    {
        g.setColour (t.hasKeyboardFocus (true) ? col::blue : col::bg4);
        g.drawRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), 7.0f, 1.0f);
    }
    void fillTextEditorBackground (Graphics& g, int w, int h, TextEditor&) override
    {
        g.setColour (col::bg0); g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h), 7.0f);
    }
    void drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool) override
    {
        auto r = vertical ? Rectangle<int> (x + w / 2 - 2, thumbStart, 4, thumbSize) : Rectangle<int> (thumbStart, y + h / 2 - 2, thumbSize, 4);
        g.setColour (over ? col::t3 : col::bg4); g.fillRoundedRectangle (r.toFloat(), 2.0f);
    }
};

//==============================================================================
// a rounded chip (filter, sub option); "radio" chips of one group light one at a time
struct Chip : Button
{
    Chip (const String& t) : Button (t) { setClickingTogglesState (true); setMouseCursor (MouseCursor::PointingHandCursor); }
    float size = 11.0f;
    void paintButton (Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (getToggleState() ? col::blue : (over ? col::bg4 : col::bg3));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (getToggleState() ? Colours::white : col::t2);
        g.setFont (font (size, true));
        g.drawText (getButtonText(), getLocalBounds(), Justification::centred);
    }
    int idealWidth() const { return (int) GlyphArrangement::getStringWidth (font (size, true), getButtonText()) + 20; }
};

// the on / off switch of a card
struct Switch : ToggleButton
{
    Switch() { setMouseCursor (MouseCursor::PointingHandCursor); }
    void paintButton (Graphics& g, bool, bool) override
    {
        auto r = getLocalBounds().toFloat().withSizeKeepingCentre (34, 20);
        const bool on = getToggleState();
        g.setColour (on ? col::blue : col::bg4); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (on ? Colours::white : Colour (0xffd8d8dc));
        g.fillEllipse (on ? r.getRight() - 18.0f : r.getX() + 2.0f, r.getY() + 2.0f, 16.0f, 16.0f);
    }
};

//==============================================================================
// a "what to collect" card: colour mark, title, switch, the description, optional chips
struct Card : Component
{
    Colour mark; String title, text;
    Switch sw;
    OwnedArray<Chip> chips;
    std::function<void()> onChange;
    Card (Colour c, String t, String d) : mark (c), title (std::move (t)), text (std::move (d))
    {
        addAndMakeVisible (sw);
        sw.onClick = [this] { if (onChange) onChange(); repaint(); };
    }
    Chip& addChip (const String& t)
    {
        auto* c = chips.add (new Chip (t));
        addAndMakeVisible (c);
        return *c;
    }
    int textHeight (int w) const
    {
        AttributedString a; a.append (text, font (11.5f), col::t3); a.setWordWrap (AttributedString::byWord);
        TextLayout tl; tl.createLayout (a, (float) w);
        return (int) std::ceil (tl.getHeight());
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (col::bg2); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (sw.getToggleState() ? mark : mark.withAlpha (0.35f));
        g.fillRoundedRectangle (12.0f, 15.0f, 8.0f, 8.0f, 2.0f);
        g.setColour (sw.getToggleState() ? col::text : col::t2);
        g.setFont (font (13.5f, true));
        g.drawText (title, 27, 8, getWidth() - 80, 22, Justification::centredLeft);
        AttributedString a; a.append (text, font (11.5f), col::t3); a.setWordWrap (AttributedString::byWord);
        TextLayout tl; tl.createLayout (a, (float) getWidth() - 26.0f);
        tl.draw (g, Rectangle<float> (13.0f, 34.0f, (float) getWidth() - 26.0f, tl.getHeight()));
    }
    void resized() override
    {
        sw.setBounds (getWidth() - 50, 7, 42, 26);
        int x = 13, y = 36 + textHeight (getWidth() - 26) + 7;
        for (auto* c : chips)
        {
            const int w = c->idealWidth();
            if (x + w > getWidth() - 10 && x > 13) { x = 13; y += 28; }
            c->setBounds (x, y, w, 22);
            x += w + 6;
        }
    }
    int heightFor (int w)
    {
        int h = 36 + textHeight (w - 26) + 12;
        if (! chips.isEmpty())
        {
            int x = 13, rows = 1;
            for (auto* c : chips) { const int cw = c->idealWidth(); if (x + cw > w - 10 && x > 13) { x = 13; ++rows; } x += cw + 6; }
            h += rows * 28;
        }
        return jmax (88, h);
    }
};

// a small caption over a selector (RUN, MIX CONTROL, WHEN DONE)
struct OptBox : Component
{
    String caption; ComboBox box;
    OptBox (String c, StringArray items) : caption (std::move (c))
    {
        box.addItemList (items, 1);
        addAndMakeVisible (box);
    }
    void paint (Graphics& g) override
    {
        g.setColour (col::bg2); g.fillRoundedRectangle (getLocalBounds().toFloat(), 10.0f);
        g.setColour (col::t3); g.setFont (heavy (9.5f));
        g.drawText (caption, 12, 7, getWidth() - 20, 14, Justification::centredLeft);
    }
    void resized() override { box.setBounds (11, 25, getWidth() - 22, 30); }
};

//==============================================================================
struct QueueItem
{
    PluginDescription desc;
    String state = "waiting";          // waiting, running, done, error, stopped
    double frac = 0, estimate = 0;     // estimate: seconds
    String now, summary;
    int done = 0, total = 0;
    Time started;
    Array<Image> thumbs;
    File folder;
};

//==============================================================================
class MainComponent : public Component, private Timer, private ListBoxModel, private ChangeListener
{
public:
    MainComponent()
    {
        setLookAndFeel (&look);
        appDir = File::getSpecialLocation (File::userApplicationDataDirectory)
                   #if JUCE_MAC
                    .getChildFile ("Application Support")
                   #endif
                    .getChildFile ("Max Plugin Lab");
        appDir.createDirectory();
        PropertiesFile::Options po; po.applicationName = "settings"; po.filenameSuffix = ".xml"; po.folderName = appDir.getFullPathName();
        po.storageFormat = PropertiesFile::storeAsXML;
        props = std::make_unique<PropertiesFile> (appDir.getChildFile ("settings.xml"), po);

        outDir = File (props->getValue ("out", defaultOut().getFullPathName()));
        if (auto x = props->getXmlValue ("collect")) collect = Collect::fromXml (x.get());
        if (collect.materialDir.isEmpty()) collect.materialDir = outDir.getChildFile ("_material").getFullPathName();
        selected.addTokens (props->getValue ("selected"), "\n", "");
        selected.removeEmptyStrings();
        loadKnown();
        if (auto x = parseXML (appDir.getChildFile ("plugin_info.xml")))
            for (auto* e : x->getChildWithTagNameIterator ("plugin"))
                if (auto* ie = e->getChildByName ("info"); ie != nullptr && ie->hasAttribute ("filePresets")
                                                                                      && ie->getStringAttribute ("error").isEmpty())   // (one that failed: tried again)   // (an older lab's info has no preset files: read again)
                    infos[e->getStringAttribute ("id")] = PluginInfo::fromXml (ie);

        // top bar
        for (auto* b : { &rescanBtn, &changeBtn, &ifaceBtn, &openBtn, &stopBtn }) { b->getProperties().set ("ghost", true); addAndMakeVisible (b); }
        startBtn.getProperties().set ("go", true); addAndMakeVisible (startBtn);
        rescanBtn.onClick = [this] { startScan (ModifierKeys::currentModifiers.isShiftDown()); };
        changeBtn.onClick = [this] { chooseOut(); };
        ifaceBtn.onClick = [this] { showInterface(); };
        openBtn.onClick = [this] { outDir.createDirectory(); outDir.startAsProcess(); };
        stopBtn.onClick = [this] { stop(); };
        startBtn.onClick = [this] { start(); };
        rescanBtn.setTooltip ("Look for new plugins (Shift: scan everything again)");

        // the plugin list
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search name or maker", col::t3);
        search.setFont (font (13.0f));
        search.setIndents (32, 7);
        search.onTextChange = [this] { refilter(); };
        for (auto name : { "All", "Selected", "Dynamics", "EQ", "Saturation", "Reverb" })
        {
            auto* c = cats.add (new Chip (name));
            c->setRadioGroupId (101);
            c->onClick = [this, c] { category = c->getButtonText(); refilter(); };
            addAndMakeVisible (c);
        }
        cats[0]->setToggleState (true, dontSendNotification);
        list.setModel (this);
        list.setRowHeight (54);
        list.setOutlineThickness (0);
        addAndMakeVisible (list);

        // the cards
        auto card = [this] (Colour c, String t, String d, bool& flag) -> Card&
        {
            auto* k = cards.add (new Card (c, t, d));
            k->sw.setToggleState (flag, dontSendNotification);
            k->onChange = [this, k, &flag] { flag = k->sw.getToggleState(); changed(); };
            middle.addAndMakeVisible (k);
            return *k;
        };
        card (col::blue, "Levels", "1 kHz and 100 Hz, -48..0 dBFS in 3 dB steps: static curve, gain, compression.", collect.levels);
        card (col::cyan, "Sweep", "Log sweep 20 Hz-20 kHz at -30, -18, -12, -6 dBFS, and impulses: frequency response and distortion per level.", collect.sweep);
        card (col::violet, "Attack / release", "+20 dB and +10 dB steps, tone bursts of 5..300 ms and a drum loop: the timing.", collect.attRel);
        card (col::pink, "Harmonics", "Steady tones at 100 Hz, 1 kHz, 5 kHz (-24..0 dBFS), intermod (two tones) and the noise floor.", collect.harmonics);
        materialCard = &card (col::green, "Voice + mix", "Your vocal, drums, bass and mix files through it: the null tests.", collect.material);
        materialChip = &materialCard->addChip ("Material folder");
        materialChip->setClickingTogglesState (false);
        materialChip->onClick = [this] { chooseMaterial(); };
        {
            // (1.7) a plugin that learns from what it hears (e.g. a vocal chain that analyses the voice first)
            auto& learn = materialCard->addChip ("Learns: new instance per file");
            learn.setToggleState (collect.learns, dontSendNotification);
            learn.setTooltip ("Each material file in its own new instance: played once first (it listens), then rendered. "
                              "The parameters and the state after listening are saved next to it.");
            learn.onClick = [this, &learn] { collect.learns = learn.getToggleState(); changed(); };
            // (1.7.2) after listening: each module alone, and the test signals through the learnt chain
            auto& mods = materialCard->addChip ("+ modules one at a time");
            mods.setToggleState (collect.learnModules, dontSendNotification);
            mods.setTooltip ("With Learns: after it listened, the file again with only one module on (each \"<Module> On\" switch), and with all off.");
            mods.onClick = [this, &mods] { collect.learnModules = mods.getToggleState(); changed(); };
            auto& sigs = materialCard->addChip ("+ test signals through the learnt chain");
            sigs.setToggleState (collect.learnSignals, dontSendNotification);
            sigs.setTooltip ("With Learns: after it listened, the chosen test signals (levels, sweep, attack / release, harmonics) through it as it is now.");
            sigs.onClick = [this, &sigs] { collect.learnSignals = sigs.getToggleState(); changed(); };
        }
        auto& every = card (col::orange, "Every parameter", "Each control alone across its range: switches every step, knobs at even positions.", collect.everyParam);
        for (int n : { 9, 5, 17 })
        {
            auto& c = every.addChip (n == 9 ? "Knobs: 9 steps" : String (n));
            c.setRadioGroupId (202);
            c.setToggleState (collect.knobSteps == n, dontSendNotification);
            c.onClick = [this, n] { collect.knobSteps = n; changed(); };
        }
        auto& pairs = every.addChip ("+ pairs for dynamics");
        pairs.setToggleState (collect.dynPairs, dontSendNotification);
        pairs.onClick = [this, &pairs] { collect.dynPairs = pairs.getToggleState(); changed(); };
        {
            // (1.7.1) only some parameters (a plugin that sets itself: its macro controls)
            auto& only = every.addChip (collect.onlyParams.isEmpty() ? String ("Only: all parameters") : "Only: " + collect.onlyParams);
            only.setClickingTogglesState (false);
            only.setToggleState (collect.onlyParams.isNotEmpty(), dontSendNotification);
            only.setTooltip ("Sweep only the parameters named here (comma separated). Empty = every parameter.");
            only.onClick = [this, &only]
            {
                auto* w = new AlertWindow ("Only these parameters", "Names as the plugin shows them, separated by commas (empty = all):", MessageBoxIconType::NoIcon);
                w->addTextEditor ("names", collect.onlyParams);
                w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
                w->enterModalState (true, ModalCallbackFunction::create ([this, w, &only] (int r)
                {
                    if (r == 1)
                    {
                        collect.onlyParams = w->getTextEditorContents ("names").trim();
                        only.setButtonText (collect.onlyParams.isEmpty() ? String ("Only: all parameters") : "Only: " + collect.onlyParams);
                        only.setToggleState (collect.onlyParams.isNotEmpty(), dontSendNotification);
                        changed(); resized();
                    }
                }), true);
            };
        }
        auto& combos = every.addChip ("+ switch combinations");
        combos.setToggleState (collect.combos, dontSendNotification);
        combos.onClick = [this, &combos] { collect.combos = combos.getToggleState(); changed(); };
        presetCard = &card (col::magenta, "Presets", "Every factory preset: all parameter values (shown text and 0..1), the plugin's state, a picture of its panel, and a render. "
                                          "Also the maker's preset files from disk (.vstpreset, .epf, .preset, .fxp, .aupreset ...): copied, and each rendered with its values.", collect.presets);
        auto sub = [this] (Card& k, const String& t, bool& flag)
        {
            auto& c = k.addChip (t);
            c.setToggleState (flag, dontSendNotification);
            c.onClick = [this, &c, &flag] { flag = c.getToggleState(); changed(); };
        };
        sub (*presetCard, "Values", collect.pValues); sub (*presetCard, "State files", collect.pState); sub (*presetCard, "Panel picture", collect.pPanel);
        sub (*presetCard, "Render", collect.pRender); sub (*presetCard, "Preset files from disk", collect.pFiles);
        card (col::teal, "Plugin panel", "A picture of the panel at default, and of every switch step.", collect.panel);
        card (col::t3, "Checks", "Latency, default measured twice (must null), left-only input, sample rates 44.1 / 96 k.", collect.checks);
        middle.addAndMakeVisible (runBox); middle.addAndMakeVisible (mixBox); middle.addAndMakeVisible (doneBox);
        runBox.box.setSelectedItemIndex (collect.runMode, dontSendNotification);
        mixBox.box.setSelectedItemIndex (collect.mixMode, dontSendNotification);
        doneBox.box.setSelectedItemIndex (collect.whenDone, dontSendNotification);
        runBox.box.onChange = [this] { collect.runMode = runBox.box.getSelectedItemIndex(); changed(); };
        mixBox.box.onChange = [this] { collect.mixMode = mixBox.box.getSelectedItemIndex(); changed(); };
        doneBox.box.onChange = [this] { collect.whenDone = doneBox.box.getSelectedItemIndex(); changed(); };
        profile.addItemList ({ "Everything (for a model)", "Quick look", "Presets only", "Custom" }, 1);
        profile.setSelectedItemIndex (3, dontSendNotification);
        profile.onChange = [this] { applyProfile (profile.getSelectedItemIndex()); };
        addAndMakeVisible (profile);
        addAndMakeVisible (glass);
        midView.setViewedComponent (&middle, false);
        midView.setScrollBarsShown (true, false);
        midView.setScrollBarThickness (8);
        addAndMakeVisible (midView);
        addAndMakeVisible (queueView);
        queueView.setViewedComponent (&queuePanel, false);
        queueView.setScrollBarsShown (true, false);
        queueView.setScrollBarThickness (8);
        queuePanel.owner = this;

        // the interface (DSP-card plugins run at its sample rate)
        deviceManager.initialise (0, 2, props->getXmlValue ("device").get(), true);
        deviceManager.addChangeListener (this);
        updateInterface();

        refilter();
        updateMaterial();
        updateProfileBox();
        // (a test hook: MAXLAB_SELECT=<part of a name> ticks the plugins it names)
        if (auto pre = SystemStats::getEnvironmentVariable ("MAXLAB_SELECT", {}); pre.isNotEmpty())
            for (auto& d : effects()) if (d.name.containsIgnoreCase (pre)) { selected.addIfNotAlreadyThere (idOf (d)); infoWaiting.addIfNotAlreadyThere (idOf (d)); }
        refilter();
        {
            auto area = Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr
                      ? Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea : Rectangle<int> (0, 0, 1400, 900);
            setSize (jmin (1240, area.getWidth() - 40), jmin (900, area.getHeight() - 60));
        }
        startTimerHz (4);
        if (known.getNumTypes() == 0) startScan (false);
    }

    ~MainComponent() override
    {
        stopTimer();
        if (helper != nullptr && helper->isRunning()) helper->kill();
        if (zipper != nullptr) zipper->stopThread (4000);
        deviceManager.removeChangeListener (this);
        save();
        list.setModel (nullptr);
        setLookAndFeel (nullptr);
    }

    //==============================================================================
    void paint (Graphics& g) override
    {
        g.fillAll (col::bg1);
        auto r = getLocalBounds();
        g.setColour (col::top); g.fillRect (r.removeFromTop (topH));
        g.setColour (col::line); g.drawHorizontalLine (topH - 1, 0, (float) getWidth());
        auto f = getLocalBounds().removeFromBottom (footH);
        g.setColour (col::foot); g.fillRect (f);
        g.setColour (col::line); g.drawHorizontalLine (f.getY(), 0, (float) getWidth());
        // the save path box
        {
            auto p = pathBox.toFloat();
            g.setColour (col::bg0); g.fillRoundedRectangle (p, 7.0f);
            g.setColour (col::bg4); g.drawRoundedRectangle (p.reduced (0.5f), 7.0f, 1.0f);
            g.setFont (font (13.0f, true)); g.setColour (col::t2);
            g.drawText ("Save to", pathBox.reduced (12, 0), Justification::centredLeft);
            g.setColour (col::text);
            g.drawText (outDir.getFullPathName(), pathBox.reduced (12, 0).withTrimmedLeft (60), Justification::centredLeft, true);
        }
        // columns
        g.setColour (col::line);
        g.drawVerticalLine (leftCol.getRight(), (float) leftCol.getY(), (float) leftCol.getBottom());
        g.drawVerticalLine (rightCol.getX() - 1, (float) rightCol.getY(), (float) rightCol.getBottom());
        auto header = [&] (Rectangle<int> c, const String& a, const String& b)
        {
            auto h = c.reduced (14, 0).withHeight (18).translated (0, 13);
            g.setFont (heavy (10.0f)); g.setColour (col::t3);
            g.drawText (a, h, Justification::centredLeft);
            g.drawText (b, h, Justification::centredRight);
        };
        const int nSel = selectedDescs().size();
        header (leftCol, "PLUGINS  " + String (juce::CharPointer_UTF8 ("\xc2\xb7")) + "  " + (scanning ? "scanning " + String (known.getNumTypes()) + "..." : String (known.getNumTypes()) + " found"),
                String (nSel) + " selected");
        header (rightCol, "QUEUE", queueEta());
        header (midCol.withTrimmedRight (240), "WHAT TO COLLECT", {});
        if (scanning)
        {
            g.setFont (font (11.0f)); g.setColour (col::t3);
            g.drawText (scanNow, leftCol.reduced (14, 0).withY (leftCol.getBottom() - 22).withHeight (18), Justification::centredLeft, true);
        }
        // footer
        g.setFont (font (13.0f));
        AttributedString a;
        auto [first, rest] = footText();
        a.append (first, font (13.0f, true), col::text);
        a.append (rest, font (13.0f), col::t2);
        a.setJustification (Justification::centredLeft);
        a.draw (g, f.reduced (16, 0).withTrimmedRight (420).toFloat());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (topH).reduced (14, 10);
        rescanBtn.setBounds (top.removeFromLeft (140));
        top.removeFromLeft (10);
        ifaceBtn.setBounds (top.removeFromRight (230));
        top.removeFromRight (10);
        changeBtn.setBounds (top.removeFromRight (100));
        top.removeFromRight (10);
        pathBox = top;
        auto f = r.removeFromBottom (footH).reduced (14, 10);
        startBtn.setBounds (f.removeFromRight (96));
        f.removeFromRight (10);
        stopBtn.setBounds (f.removeFromRight (70));
        f.removeFromRight (10);
        openBtn.setBounds (f.removeFromRight (120));

        leftCol = r.removeFromLeft (330);
        rightCol = r.removeFromRight (330);
        midCol = r;
        auto lc = leftCol.reduced (14, 0).withTrimmedTop (40);
        search.setBounds (lc.removeFromTop (36));
        lc.removeFromTop (9);
        auto chipsRow = lc.removeFromTop (26);
        int x = chipsRow.getX(), y = chipsRow.getY();
        for (auto* c : cats)
        {
            const int w = c->idealWidth() + 4;
            if (x + w > lc.getRight()) { x = chipsRow.getX(); y += 31; lc.removeFromTop (31); }
            c->size = 12.0f;
            c->setBounds (x, y, w, 26);
            x += w + 6;
        }
        lc.removeFromTop (10);
        list.setBounds (lc.withTrimmedBottom (scanning ? 26 : 8));

        profile.setBounds (midCol.getRight() - 14 - 230, 9 + midCol.getY(), 230, 26);
        midView.setBounds (midCol.withTrimmedTop (42));
        glass.setBounds (search.getBounds().withWidth (32));
        layoutMiddle();
        queueView.setBounds (rightCol.withTrimmedTop (34));
        queuePanel.setSize (queueView.getWidth() - 8, jmax (queueView.getHeight(), queuePanel.neededHeight()));
    }

private:
    friend struct QueuePanel;
    LabLook look;
    static constexpr int topH = 56, footH = 58;
    File appDir, outDir;
    std::unique_ptr<PropertiesFile> props;
    Collect collect;
    KnownPluginList known;
    std::map<String, PluginInfo> infos;
    StringArray selected, infoWaiting;
    String category = "All";
    Array<PluginDescription> shown;
    AudioDeviceManager deviceManager;

    TextButton rescanBtn { "Rescan plugins" }, changeBtn { "Change..." }, ifaceBtn { "Interface" }, openBtn { "Open folder" }, stopBtn { "Stop" }, startBtn { "Start" };
    TextEditor search;
    OwnedArray<Chip> cats;
    ListBox list;
    Rectangle<int> pathBox, leftCol, midCol, rightCol;
    Component middle;
    Viewport midView, queueView;
    OwnedArray<Card> cards;
    Card* materialCard = nullptr; Card* presetCard = nullptr; Chip* materialChip = nullptr;
    ComboBox profile;
    OptBox runBox { "RUN", { "Auto (DSP cards in real time)", "Offline (fastest)", "Real time (everything)" } },
           mixBox { "MIX CONTROL", { "Fully wet when it has one", "As the plugin has it" } },
           doneBox { "WHEN DONE", { "Make a zip for Max Studio", "Only the folder" } };
    std::unique_ptr<FileChooser> chooser;

    // the helper process (one at a time: a scan, a plugin's info, or a measurement)
    enum class Job { none, scan, info, measure };
    Job job = Job::none;
    std::unique_ptr<ChildProcess> helper;
    File progressFile;
    String infoId;
    uint32 helperStarted = 0, lastProgressChange = 0;
    int64 lastProgressStamp = 0;
    bool scanning = false; int scanRestarts = 0; String scanNow;
    std::vector<QueueItem> queue;
    int running = -1;
    bool stopping = false;
    double offlineSpeed = 8.0;
    bool autoStarted = false;          // seconds of audio per second, offline (measured as the queue runs)

    //==============================================================================
    // the magnifier in the search box (drawn over it, clicks go through)
    struct Glass : Component
    {
        Glass() { setInterceptsMouseClicks (false, false); }
        void paint (Graphics& g) override
        {
            const float cx = 16.0f, cy = (float) getHeight() * 0.5f - 1.0f;
            g.setColour (col::t3);
            g.drawEllipse (cx - 5.0f, cy - 5.0f, 9.0f, 9.0f, 1.6f);
            g.drawLine (cx + 2.8f, cy + 2.8f, cx + 6.5f, cy + 6.5f, 1.8f);
        }
    };
    Glass glass;

    struct Zipper : Thread
    {
        Array<File> folders; File zip, root;
        std::atomic<double> frac { 0 };
        std::atomic<bool> finished { false };
        String result;
        Zipper() : Thread ("zip") {}
        void run() override
        {
            Array<File> files;
            int64 bytes = 0;
            for (auto& d : folders)
                for (const auto& e : RangedDirectoryIterator (d, true, "*", File::findFiles))
                {
                    files.add (e.getFile()); bytes += e.getFile().getSize();
                }
            // one zip up to 3.5 GB; past that a zip per plugin (the zip format without its 64-bit extension stops at 4 GB)
            std::vector<std::pair<File, Array<File>>> zips;
            if (bytes < (int64) 3500 * 1024 * 1024) zips.push_back ({ zip, files });
            else
                for (auto& d : folders)
                {
                    Array<File> part;
                    for (auto& f : files) if (f.isAChildOf (d)) part.add (f);
                    zips.push_back ({ zip.getSiblingFile (zip.getFileNameWithoutExtension() + " - " + d.getFileName() + ".zip"), part });
                }
            int64 doneBytes = 0;
            StringArray made;
            for (auto& [z, part] : zips)
            {
                ZipFile::Builder b;
                for (auto& f : part) b.addFile (f, f.hasFileExtension ("wav") ? 1 : 6, f.getRelativePathFrom (root).replaceCharacter ('\\', '/'));
                z.deleteFile();
                FileOutputStream os (z);
                if (! os.openedOk()) { result = "could not write " + z.getFullPathName(); finished = true; return; }
                double p = 0;
                int64 partBytes = 0; for (auto& f : part) partBytes += f.getSize();
                b.writeToStream (os, &p);
                doneBytes += partBytes;
                frac = (double) doneBytes / (double) jmax ((int64) 1, bytes);
                made.add (z.getFileName());
                if (threadShouldExit()) break;
            }
            result = made.joinIntoString (", ");
            finished = true;
        }
    };
    std::unique_ptr<Zipper> zipper;

    //==============================================================================
    struct QueuePanel : Component
    {
        MainComponent* owner = nullptr;
        static int itemHeight (const QueueItem& q) { return 78 + (q.thumbs.isEmpty() ? 0 : 44) + (q.summary.isNotEmpty() && q.state != "running" ? 14 : 0); }
        int neededHeight() const
        {
            if (owner == nullptr) return 0;
            int h = 0;
            for (auto& q : owner->queue) h += itemHeight (q) + 8;
            return h + 34 + 170;
        }
        void paint (Graphics& g) override
        {
            if (owner == nullptr) return;
            int y = 0;
            const int w = getWidth() - 14;
            if (owner->queue.empty())
            {
                g.setFont (font (12.0f)); g.setColour (col::t3);
                g.drawFittedText ("Tick the plugins on the left, choose what to collect, then Start.", 14, 6, w - 14, 40, Justification::topLeft, 3);
                y = 48;
            }
            for (auto& q : owner->queue)
            {
                const int h = itemHeight (q);
                auto r = Rectangle<int> (14, y, w - 14, h);
                g.setColour (col::bg2); g.fillRoundedRectangle (r.toFloat(), 10.0f);
                auto in = r.reduced (13, 10);
                g.setFont (font (13.0f, true)); g.setColour (col::text);
                g.drawText (q.desc.name, in.removeFromTop (18).withTrimmedRight (96), Justification::centredLeft, true);
                String right = q.state == "running" ? String (q.done) + " of " + String (q.total)
                             : q.state == "done" ? "done " + String (CharPointer_UTF8 ("\xc2\xb7")) + " " + durationText (q.estimate)
                             : q.state;
                g.setFont (font (11.0f)); g.setColour (q.state == "error" ? col::red : col::t3);
                g.drawText (right, r.reduced (13, 10).removeFromTop (18), Justification::centredRight);
                in.removeFromTop (7);
                auto bar = in.removeFromTop (5).toFloat();
                g.setColour (col::bg4); g.fillRoundedRectangle (bar, 2.5f);
                const double fr = q.state == "done" ? 1.0 : q.frac;
                g.setColour (q.state == "done" ? col::green : q.state == "error" ? col::red : col::blue);
                if (fr > 0) g.fillRoundedRectangle (bar.withWidth (jmax (5.0f, bar.getWidth() * (float) fr)), 2.5f);
                in.removeFromTop (7);
                g.setFont (font (11.0f)); g.setColour (col::t3);
                String l1, l2;
                if (q.state == "running")
                {
                    l1 = "Now: " + q.now.fromFirstOccurrenceOf (": ", false, false);
                    const double el = (Time::getCurrentTime() - q.started).inSeconds();
                    l2 = (runsPaced (q.desc, owner->collect) ? "Real time (DSP card)" : "Offline")
                       + (q.frac > 0.02 ? ": about " + durationText (el / q.frac - el) + " left" : String());
                }
                else if (q.state == "waiting") l1 = q.estimate > 0 ? "about " + durationText (q.estimate) : "waiting";
                else l1 = q.summary;
                g.drawFittedText (l1, in.removeFromTop (15), Justification::centredLeft, 1);
                if (l2.isNotEmpty()) g.drawFittedText (l2, in.removeFromTop (15), Justification::centredLeft, 1);
                if (! q.thumbs.isEmpty())
                {
                    in.removeFromTop (6);
                    auto row = in.removeFromTop (36);
                    const int tw = (row.getWidth() - 15) / 4;
                    for (int i = 0; i < q.thumbs.size() && i < 4; ++i)
                    {
                        auto t = Rectangle<int> (row.getX() + i * (tw + 5), row.getY(), tw, 36);
                        g.saveState();
                        Path clip; clip.addRoundedRectangle (t.toFloat(), 4.0f);
                        g.reduceClipRegion (clip);
                        g.drawImage (q.thumbs[i], t.toFloat(), RectanglePlacement::fillDestination);
                        g.restoreState();
                        g.setColour (Colour (0xff3a3a40)); g.drawRoundedRectangle (t.toFloat(), 4.0f, 1.0f);
                    }
                }
                y += h + 8;
            }
            // the folder
            y += 8;
            g.setFont (heavy (10.0f)); g.setColour (col::t3);
            g.drawText ("FOLDER", 14, y, w, 16, Justification::centredLeft);
            y += 22;
            StringArray lines;
            lines.add (owner->outDir.getFileName() + File::getSeparatorString());
            int n = 0;
            for (auto& q : owner->queue)
                if (n++ < 2)
                {
                    lines.add (" " + safeName (q.desc.name) + File::getSeparatorString());
                    lines.add ("   plugin.txt  plugin.json  report.html");
                    lines.add ("   default" + File::getSeparatorString() + "  *.wav  settings.txt");
                    lines.add ("   presets" + File::getSeparatorString() + "  values, state, panel.png");
                }
            if (owner->queue.empty())
            {
                lines.add (" <plugin>" + File::getSeparatorString());
                lines.add ("   plugin.txt  plugin.json  report.html");
                lines.add ("   <setting>" + File::getSeparatorString() + "  *.wav  settings.txt");
                lines.add ("   presets" + File::getSeparatorString() + "  values, state, panel.png");
                lines.add ("   preset files" + File::getSeparatorString() + "  (from disk)");
            }
            lines.add (" _signals" + File::getSeparatorString() + "   _material" + File::getSeparatorString());
            auto box = Rectangle<int> (14, y, w - 14, 18 + lines.size() * 17);
            g.setColour (col::bg2); g.fillRoundedRectangle (box.toFloat(), 10.0f);
            g.setFont (mono (11.0f)); g.setColour (col::t2);
            for (int i = 0; i < lines.size(); ++i) g.drawText (lines[i], box.getX() + 13, box.getY() + 9 + i * 17, box.getWidth() - 20, 17, Justification::centredLeft, true);
        }
    };
    QueuePanel queuePanel;

    //==============================================================================
    static File defaultOut()
    {
        // the Max Studio drive, when there is one (a folder "Max Studio" at the top of any drive)
       #if JUCE_MAC
        if (File ("/Volumes/T9/Max Studio").isDirectory()) return File ("/Volumes/T9/Max Studio/Plugin Lab");
        for (auto& v : File ("/Volumes").findChildFiles (File::findDirectories, false))
            if (v.getChildFile ("Max Studio").isDirectory()) return v.getChildFile ("Max Studio/Plugin Lab");
       #else
        Array<File> roots; File::findFileSystemRoots (roots);
        for (auto& r : roots)
            if (r.getFullPathName().length() <= 3 && ! r.getFullPathName().startsWithIgnoreCase ("A:") && r.getChildFile ("Max Studio").isDirectory())
                return r.getChildFile ("Max Studio").getChildFile ("Plugin Lab");
       #endif
        return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Max Studio").getChildFile ("Plugin Lab");
    }

    void save()
    {
        props->setValue ("out", outDir.getFullPathName());
        props->setValue ("collect", collect.toXml().get());
        props->setValue ("selected", selected.joinIntoString ("\n"));
        if (auto x = deviceManager.createStateXml()) props->setValue ("device", x.get());
        props->saveIfNeeded();
    }
    void saveInfos()
    {
        XmlElement x ("infos");
        for (auto& [id, i] : infos) { auto* e = x.createNewChildElement ("plugin"); e->setAttribute ("id", id); e->addChildElement (i.toXml().release()); }
        x.writeTo (appDir.getChildFile ("plugin_info.xml"));
    }
    void loadKnown()
    {
        if (auto x = parseXML (appDir.getChildFile ("known_plugins.xml"))) known.recreateFromXml (*x);
    }

    static String idOf (const PluginDescription& d) { return d.createIdentifierString(); }

    Array<PluginDescription> effects() const
    {
        Array<PluginDescription> out;
        for (auto& d : known.getTypes()) if (! d.isInstrument) out.add (d);
        std::sort (out.begin(), out.end(), [] (const PluginDescription& a, const PluginDescription& b)
        {
            const int c = a.name.compareIgnoreCase (b.name);
            return c != 0 ? c < 0 : a.pluginFormatName < b.pluginFormatName;
        });
        return out;
    }
    Array<PluginDescription> selectedDescs() const
    {
        Array<PluginDescription> out;
        for (auto& d : effects()) if (selected.contains (idOf (d))) out.add (d);
        return out;
    }
    static bool inCategory (const PluginDescription& d, const String& cat)
    {
        const auto c = (d.category + " " + d.name).toLowerCase();
        if (cat == "Dynamics") return c.contains ("dynamic") || c.contains ("comp") || c.contains ("limit") || c.contains ("gate") || c.contains ("bus");
        if (cat == "EQ") return c.contains ("eq") || c.contains ("filter");
        if (cat == "Saturation") return c.contains ("distort") || c.contains ("satur") || c.contains ("tape") || c.contains ("amp") || c.contains ("enhanc") || c.contains ("exciter");
        if (cat == "Reverb") return c.contains ("reverb") || c.contains ("delay") || c.contains ("spatial") || c.contains ("room") || c.contains ("plate") || c.contains ("echo");
        return true;
    }
    void refilter()
    {
        shown.clearQuick();
        const auto q = search.getText().trim();
        for (auto& d : effects())
        {
            if (q.isNotEmpty() && ! d.name.containsIgnoreCase (q) && ! d.manufacturerName.containsIgnoreCase (q)) continue;
            if (category == "Selected" && ! selected.contains (idOf (d))) continue;
            if (category != "All" && category != "Selected" && ! inCategory (d, category)) continue;
            shown.add (d);
        }
        list.updateContent();
        list.repaint();
        repaint();
    }

    // ListBoxModel
    int getNumRows() override { return shown.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool) override
    {
        if (! isPositiveAndBelow (row, shown.size())) return;
        const auto& d = shown.getReference (row);
        const bool on = selected.contains (idOf (d));
        auto r = Rectangle<int> (0, 0, w, h).reduced (0, 2).toFloat();
        if (on) { g.setColour (col::sel); g.fillRoundedRectangle (r, 8.0f); }
        auto cb = Rectangle<float> (10.0f, (float) h * 0.5f - 7.0f, 14.0f, 14.0f);
        if (on)
        {
            g.setColour (col::blue); g.fillRoundedRectangle (cb, 4.0f);
            Path tick; tick.startNewSubPath (cb.getX() + 3.2f, cb.getCentreY()); tick.lineTo (cb.getX() + 6.0f, cb.getBottom() - 3.5f); tick.lineTo (cb.getRight() - 3.0f, cb.getY() + 3.5f);
            g.setColour (Colours::white); g.strokePath (tick, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        else { g.setColour (col::bg4); g.drawRoundedRectangle (cb.reduced (0.75f), 4.0f, 1.5f); }
        const bool dsp = isDspCard (d);
        const String tag = dsp ? "DSP" : "native";
        g.setFont (heavy (10.0f));
        const int tw = (int) GlyphArrangement::getStringWidth (heavy (10.0f), tag) + 12;
        auto tr = Rectangle<float> ((float) (w - tw - 10), (float) h * 0.5f - 9.0f, (float) tw, 18.0f);
        g.setColour (dsp ? col::pink.withAlpha (0.18f) : col::bg3); g.fillRoundedRectangle (tr, 5.0f);
        g.setColour (dsp ? Colour (0xffff7ad9) : col::t2); g.drawText (tag, tr, Justification::centred);
        const int tx = 34, textW = w - tx - tw - 18;
        g.setFont (font (13.0f, true)); g.setColour (col::text);
        g.drawText (d.name, tx, 8, textW, 18, Justification::centredLeft, true);
        String sub = d.manufacturerName + "  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + d.pluginFormatName;
        if (auto it = infos.find (idOf (d)); it != infos.end())
        {
            if (it->second.error.isNotEmpty()) sub << "  " << String (CharPointer_UTF8 ("\xc2\xb7")) << "  will not open";
            else
            {
                sub << "  " << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String ((int) it->second.params.size()) << " params";
                if (it->second.programs + it->second.filePresets > 0) sub << "  " << String (CharPointer_UTF8 ("\xc2\xb7")) << "  " << String (it->second.programs + it->second.filePresets) << " presets";
            }
        }
        else if (infoWaiting.contains (idOf (d)) || infoId == idOf (d)) sub << "  " << String (CharPointer_UTF8 ("\xc2\xb7")) << "  reading...";
        g.setFont (font (11.5f)); g.setColour (col::t3);
        g.drawText (sub, tx, 27, textW, 16, Justification::centredLeft, true);
    }
    void listBoxItemClicked (int row, const MouseEvent&) override
    {
        if (! isPositiveAndBelow (row, shown.size())) return;
        const auto id = idOf (shown.getReference (row));
        if (selected.contains (id)) selected.removeString (id);
        else
        {
            selected.add (id);
            if (infos.find (id) == infos.end()) infoWaiting.addIfNotAlreadyThere (id);
        }
        save();
        if (category == "Selected") refilter(); else list.repaintRow (row);
        repaint();
    }

    //==============================================================================
    void changed()
    {
        save();
        updateProfileBox();
        updateMaterial();
        for (auto* c : cards) c->repaint();
        layoutMiddle();
        updateEstimates();
        repaint();
    }
    void applyProfile (int p)
    {
        if (p == 3) return;
        Collect c = collect;
        const bool every = p == 0, quick = p == 1;
        c.levels = c.sweep = (every || quick); c.attRel = c.harmonics = every; c.material = every || quick; c.everyParam = every;
        c.presets = every || p == 2; c.panel = every || p == 2; c.checks = every || quick;
        c.pValues = c.pState = c.pPanel = c.pFiles = true; c.pRender = every;
        collect = c;
        bool* flags[] = { &collect.levels, &collect.sweep, &collect.attRel, &collect.harmonics, &collect.material, &collect.everyParam, &collect.presets, &collect.panel, &collect.checks };
        for (int i = 0; i < cards.size(); ++i) cards[i]->sw.setToggleState (*flags[i], dontSendNotification);
        for (auto* ch : presetCard->chips)
        {
            const auto t = ch->getButtonText();
            ch->setToggleState (t == "Values" ? collect.pValues : t == "State files" ? collect.pState : t == "Panel picture" ? collect.pPanel
                                : t == "Render" ? collect.pRender : collect.pFiles, dontSendNotification);
        }
        changed();
    }
    void updateProfileBox()
    {
        auto is = [this] (int p)
        {
            Collect c = collect;
            const bool every = p == 0, quick = p == 1;
            return c.levels == (every || quick) && c.sweep == (every || quick) && c.attRel == every && c.harmonics == every && c.material == (every || quick)
                && c.everyParam == every && c.presets == (every || p == 2) && c.panel == (every || p == 2) && c.checks == (every || quick)
                && c.pValues && c.pState && c.pPanel && c.pFiles && c.pRender == every;
        };
        int p = 3;
        for (int k = 0; k < 3; ++k) if (is (k)) p = k;
        profile.setSelectedItemIndex (p, dontSendNotification);
    }
    void layoutMiddle()
    {
        const int w = jmax (420, midView.getWidth() - 10);
        const int gap = 9, half = (w - 28 - gap) / 2;
        int y = 4;
        y += 2;
        auto place = [&] (Card* a, Card* b)
        {
            const int h = b != nullptr ? jmax (a->heightFor (half), b->heightFor (half)) : a->heightFor (w - 28);
            if (b != nullptr) { a->setBounds (14, y, half, h); b->setBounds (14 + half + gap, y, half, h); }
            else a->setBounds (14, y, w - 28, h);
            y += h + gap;
        };
        place (cards[0], cards[1]); place (cards[2], cards[3]); place (cards[4], cards[5]); place (cards[6], nullptr); place (cards[7], cards[8]);
        y += 2;
        const int ow = (w - 28 - 2 * gap) / 3;
        runBox.setBounds (14, y, ow, 64); mixBox.setBounds (14 + ow + gap, y, ow, 64); doneBox.setBounds (14 + 2 * (ow + gap), y, ow, 64);
        y += 64 + 14;
        middle.setSize (w, y);
        middleHeaderY = 4;
    }
    int middleHeaderY = 4;

    void updateMaterial()
    {
        if (materialChip == nullptr) return;
        const auto files = materialFiles (collect.materialDir);
        File d (collect.materialDir);
        materialChip->setButtonText ("Material: " + d.getFileName() + "  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  " + String (files.size()) + (files.size() == 1 ? " file" : " files"));
        materialChip->setToggleState (files.size() > 0, dontSendNotification);
        StringArray names; for (auto& f : files) names.add (f.getFileName());
        materialCard->text = files.isEmpty() ? "Your vocal, drums, bass and mix through it (the null tests). Put WAV files into the material folder: vocal.wav, drums.wav, bass.wav, mix.wav."
                                             : "Through it for the null tests: " + names.joinIntoString (", ") + " (up to 30 s each).";
        materialCard->resized();
        materialCard->repaint();
    }
    void chooseMaterial()
    {
        File d (collect.materialDir);
        d.createDirectory();
        chooser = std::make_unique<FileChooser> ("Material folder (vocal, drums, bass, mix WAVs)", d);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            if (fc.getResult() != File()) { collect.materialDir = fc.getResult().getFullPathName(); changed(); }
        });
    }
    void chooseOut()
    {
        chooser = std::make_unique<FileChooser> ("Where the measurements go", outDir.exists() ? outDir : outDir.getParentDirectory());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            if (fc.getResult() == File()) return;
            const bool materialWasDefault = File (collect.materialDir) == outDir.getChildFile ("_material");
            outDir = fc.getResult();
            if (materialWasDefault) collect.materialDir = outDir.getChildFile ("_material").getFullPathName();
            changed();
        });
    }

    // the interface: DSP-card plugins run at its sample rate
    void changeListenerCallback (ChangeBroadcaster*) override { updateInterface(); save(); }
    void updateInterface()
    {
        String t = "Interface: ";
        if (auto* dev = deviceManager.getCurrentAudioDevice())
        {
            collect.deviceRate = dev->getCurrentSampleRate() > 0 ? dev->getCurrentSampleRate() : 48000.0;
            t << dev->getTypeName() << " " << String (CharPointer_UTF8 ("\xc2\xb7")) << " " << String (collect.deviceRate / 1000.0, 1).trimCharactersAtEnd (".0") << " kHz";
            ifaceBtn.setTooltip (dev->getName());
        }
        else { collect.deviceRate = 48000.0; t << "none " << String (CharPointer_UTF8 ("\xc2\xb7")) << " 48 kHz"; }
        ifaceBtn.setButtonText (t);
        updateEstimates();
    }
    void showInterface()
    {
        auto* sel = new AudioDeviceSelectorComponent (deviceManager, 0, 0, 0, 2, false, false, false, false);
        sel->setSize (520, 360);
        DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "Interface (DSP-card plugins run at its sample rate)";
        o.dialogBackgroundColour = col::bg2;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }

    //==============================================================================
    // estimates: settings, presets, time, disk
    struct Estimate { int plugins = 0, settings = 0, presets = 0, unknown = 0; double seconds = 0, bytes = 0; };
    Estimate estimateFor (const PluginDescription& d) const
    {
        Estimate e; e.plugins = 1;
        auto it = infos.find (idOf (d));
        if (it == infos.end() || it->second.error.isNotEmpty()) { e.unknown = 1; return e; }
        const bool paced = runsPaced (d, collect);
        auto st = plan (it->second, collect, paced);
        const auto sig = signalsFor (collect, paced);
        double audio = 0;
        for (auto& s : st) audio += secondsFor (sig, s) + learnExtraFor (sig, s, collect, it->second);
        const double rate = paced ? collect.deviceRate : 48000.0;
        e.settings = (int) st.size();
        e.presets = collect.presets ? it->second.programs + it->second.filePresets : 0;
        e.seconds = (paced ? audio : audio / offlineSpeed) + 3.0 * e.settings
                  + ((collect.panel ? 1.5 : 0.0) * (double) std::count_if (st.begin(), st.end(), [] (auto& s) { return s.panel; }))
                  + (collect.presets && collect.pPanel ? 1.5 * it->second.programs : 0.0);
        e.bytes = audio * rate * 2.0 * 4.0;
        return e;
    }
    Estimate totalEstimate() const
    {
        Estimate t;
        for (auto& d : selectedDescs())
        {
            auto e = estimateFor (d);
            t.plugins += 1; t.settings += e.settings; t.presets += e.presets; t.seconds += e.seconds; t.bytes += e.bytes; t.unknown += e.unknown;
        }
        return t;
    }
    void updateEstimates()
    {
        for (auto& q : queue) if (q.state == "waiting") q.estimate = estimateFor (q.desc).seconds;
        queuePanel.repaint();
    }
    String queueEta() const
    {
        double left = 0;
        for (auto& q : queue)
        {
            if (q.state == "waiting") left += q.estimate;
            if (q.state == "running")
            {
                const double el = (Time::getCurrentTime() - q.started).inSeconds();
                left += q.frac > 0.02 ? el / q.frac - el : q.estimate;
            }
        }
        if (zipper != nullptr && ! zipper->finished) return "making the zip " + String (roundToInt (zipper->frac * 100.0)) + " %";
        return left > 0 ? "about " + durationText (left) : String();
    }
    std::pair<String, String> footText() const
    {
        const String dot = "  " + String (CharPointer_UTF8 ("\xc2\xb7")) + "  ";
        if (zipper != nullptr && zipper->finished && zipper->result.isNotEmpty() && running < 0) return { "Done", dot + "zip: " + zipper->result };
        auto e = totalEstimate();
        if (e.plugins == 0) return { "No plugin selected", dot + "tick the plugins to measure on the left" };
        String rest = dot + String (e.settings) + " settings" + dot + String (e.presets) + " presets";
        if (e.unknown > 0) rest << dot << "reading " << String (e.unknown) << (e.unknown == 1 ? " plugin" : " plugins");
        else rest << dot << "about " << durationText (e.seconds) << dot << String (e.bytes / 1.0e9, 1) << " GB free needed";
        const auto free = (double) outDir.getParentDirectory().getBytesFreeOnVolume();
        if (free > 0 && e.bytes > free) rest << dot << "only " << String (free / 1.0e9, 1) << " GB free";
        return { String (e.plugins) + (e.plugins == 1 ? " plugin" : " plugins"), rest };
    }

    //==============================================================================
    // helpers
    bool startHelper (Job j, StringArray args)
    {
        progressFile = appDir.getChildFile ("progress_" + String ((int) j) + ".txt");
        progressFile.deleteFile();
        args.insert (0, File::getSpecialLocation (File::currentExecutableFile).getFullPathName());
        args.add ("--progress"); args.add (progressFile.getFullPathName());
        helper = std::make_unique<ChildProcess>();
        if (! helper->start (args, 0)) { helper.reset(); return false; }
        job = j;
        helperStarted = lastProgressChange = Time::getMillisecondCounter();
        lastProgressStamp = 0;
        return true;
    }
    void startScan (bool full)
    {
        if (job == Job::measure) return;
        if (helper != nullptr && helper->isRunning()) { if (job == Job::scan) return; helper->kill(); }
        if (full) { appDir.getChildFile ("known_plugins.xml").deleteFile(); known.clear(); }
        scanning = true; scanRestarts = 0; scanNow = "starting";
        resized();
        launchScan();
    }
    void launchScan()
    {
        startHelper (Job::scan, { "--scan", appDir.getChildFile ("known_plugins.xml").getFullPathName(), appDir.getChildFile ("scan_pedal.txt").getFullPathName() });
    }
    void startInfo (const String& id)
    {
        PluginDescription d;
        for (auto& k : known.getTypes()) if (idOf (k) == id) d = k;
        if (d.name.isEmpty()) return;
        auto descFile = appDir.getChildFile ("info_desc.xml");
        d.createXml()->writeTo (descFile);
        infoId = id;
        startHelper (Job::info, { "--info", descFile.getFullPathName(), appDir.getChildFile ("info_out.xml").getFullPathName() });
    }

    void start()
    {
        if (job == Job::measure || (zipper != nullptr && ! zipper->finished)) return;
        auto sel = selectedDescs();
        if (sel.isEmpty())
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Max Plugin Lab", "Tick the plugins to measure in the list on the left first.");
            return;
        }
        if (! outDir.createDirectory())
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Plugin Lab", "Cannot write to " + outDir.getFullPathName());
            return;
        }
        if (helper != nullptr && helper->isRunning()) { helper->kill(); helper.reset(); job = Job::none; scanning = false; }
        File (collect.materialDir).createDirectory();
        queue.clear();
        for (auto& d : sel) { QueueItem q; q.desc = d; q.estimate = estimateFor (d).seconds; queue.push_back (q); }
        zipper.reset();
        stopping = false;
        running = -1;
        nextInQueue();
        resized();
        repaint();
    }
    void stop()
    {
        stopping = true;
        if (job == Job::measure && helper != nullptr) helper->kill();
        for (auto& q : queue) if (q.state == "waiting") q.state = "stopped";
        if (zipper != nullptr) zipper->signalThreadShouldExit();
    }
    void nextInQueue()
    {
        running = -1;
        for (int i = 0; i < (int) queue.size(); ++i)
            if (queue[(size_t) i].state == "waiting") { running = i; break; }
        if (running < 0) { finishedQueue(); return; }
        auto& q = queue[(size_t) running];
        XmlElement x ("job");
        x.setAttribute ("out", outDir.getFullPathName());
        auto pf = appDir.getChildFile ("progress_measure.txt");
        x.setAttribute ("progress", pf.getFullPathName());
        x.addChildElement (q.desc.createXml().release());
        x.addChildElement (collect.toXml().release());
        auto jf = appDir.getChildFile ("job.xml");
        x.writeTo (jf);
        q.state = "running"; q.started = Time::getCurrentTime(); q.frac = 0;
        q.folder = outDir.getChildFile (safeName (q.desc.name));
        if (! startHelper (Job::measure, { "--measure", jf.getFullPathName() })) { q.state = "error"; q.summary = "could not start the helper"; nextInQueue(); return; }
        progressFile = pf;
        progressFile.deleteFile();
    }
    void finishedQueue()
    {
        job = Job::none;
        Array<File> folders;
        for (auto& q : queue) if (q.state == "done" && q.folder.isDirectory()) folders.add (q.folder);
        if (! stopping && collect.whenDone == 0 && ! folders.isEmpty())
        {
            if (outDir.getChildFile ("_signals").isDirectory()) folders.add (outDir.getChildFile ("_signals"));
            zipper = std::make_unique<Zipper>();
            zipper->folders = folders;
            zipper->root = outDir;
            zipper->zip = outDir.getChildFile ("Max Plugin Lab " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M") + ".zip");
            zipper->startThread();
        }
        repaint();
    }
    void loadThumbs (QueueItem& q)
    {
        q.thumbs.clear();
        Array<File> pics;
        if (q.folder.getChildFile ("default").getChildFile ("panel.png").existsAsFile()) pics.add (q.folder.getChildFile ("default").getChildFile ("panel.png"));
        for (const auto& e : RangedDirectoryIterator (q.folder.getChildFile ("presets"), true, "panel.png", File::findFiles))
        {
            if (pics.size() >= 4) break;
            pics.add (e.getFile());
        }
        for (auto& f : pics)
        {
            auto img = ImageFileFormat::loadFrom (f);
            if (img.isValid()) q.thumbs.add (img.rescaled (jmax (1, img.getWidth() / 4), jmax (1, img.getHeight() / 4)));
        }
    }

    void timerCallback() override
    {
        // the helper
        if (helper != nullptr)
        {
            const bool alive = helper->isRunning();
            const auto st = Progress::read (progressFile);
            const auto stamp = progressFile.getLastModificationTime().toMilliseconds();
            if (stamp != lastProgressStamp) { lastProgressStamp = stamp; lastProgressChange = Time::getMillisecondCounter(); }
            const uint32 quiet = Time::getMillisecondCounter() - lastProgressChange;
            if (job == Job::scan)
            {
                scanNow = st.now;
                if (st.done > 0 && st.done != known.getNumTypes()) { loadKnown(); refilter(); }
                if (alive && quiet > 180000) helper->kill();              // a plugin that hangs the scan: it is on the pedal
                if (! alive)
                {
                    helper.reset(); job = Job::none;
                    loadKnown();
                    if (st.state != "done" && ++scanRestarts < 60) { launchScan(); }      // it crashed on a plugin: go on without it
                    else { scanning = false; resized(); }
                    refilter();
                }
            }
            else if (job == Job::info)
            {
                if (alive && Time::getMillisecondCounter() - helperStarted > 90000) helper->kill();
                if (! alive)
                {
                    helper.reset(); job = Job::none;
                    auto x = parseXML (appDir.getChildFile ("info_out.xml"));
                    PluginInfo i = x != nullptr ? PluginInfo::fromXml (x.get()) : PluginInfo();
                    if (x == nullptr) i.error = "the plugin crashed the helper";
                    appDir.getChildFile ("info_out.xml").deleteFile();
                    infos[infoId] = i;
                    infoId = {};
                    saveInfos();
                    updateEstimates();
                    list.repaint(); repaint();
                }
            }
            else if (job == Job::measure && isPositiveAndBelow (running, (int) queue.size()))
            {
                auto& q = queue[(size_t) running];
                if (st.state.isNotEmpty()) { q.frac = st.frac; q.now = st.now; q.done = st.done; q.total = st.total; }
                if (alive && quiet > 20 * 60 * 1000) helper->kill();     // nothing for 20 minutes: it hangs
                if (! alive)
                {
                    helper.reset(); job = Job::none;
                    const auto fin = Progress::read (progressFile);
                    if (fin.state == "done") { q.state = "done"; q.summary = fin.summary; }
                    else if (stopping) { q.state = "stopped"; q.summary = "stopped at " + q.now.fromFirstOccurrenceOf (": ", false, false); }
                    else { q.state = "error"; q.summary = fin.state == "error" ? fin.summary : "the plugin crashed the helper at " + q.now.fromFirstOccurrenceOf (": ", false, false); }
                    q.estimate = (Time::getCurrentTime() - q.started).inSeconds();
                    // how fast offline rendering went (for the estimates of the next ones)
                    if (q.state == "done" && ! runsPaced (q.desc, collect))
                    {
                        auto e = estimateFor (q.desc);
                        if (e.seconds > 0 && q.estimate > 10)
                        {
                            const double audio = (e.seconds - 3.0 * e.settings) * offlineSpeed;
                            if (audio > 0) offlineSpeed = jlimit (0.5, 200.0, audio / jmax (1.0, q.estimate - 3.0 * e.settings));
                        }
                    }
                    loadThumbs (q);
                    nextInQueue();
                    updateEstimates();
                }
            }
        }
        // the next plugin's parameter list, when nothing else runs
        if (helper == nullptr && job == Job::none && ! infoWaiting.isEmpty())
        {
            const auto id = infoWaiting[0];
            infoWaiting.remove (0);
            if (infos.find (id) == infos.end()) startInfo (id);
        }
        if (helper == nullptr && job == Job::none)
            for (auto& id : selected) if (infos.find (id) == infos.end() && ! infoWaiting.contains (id) && infoId != id) infoWaiting.add (id);
        // (a test hook: MAXLAB_AUTOSTART=1 starts once every ticked plugin has been read)
        if (! autoStarted && helper == nullptr && job == Job::none && infoWaiting.isEmpty() && infoId.isEmpty() && ! selected.isEmpty()
            && SystemStats::getEnvironmentVariable ("MAXLAB_AUTOSTART", {}) == "1")
        { autoStarted = true; start(); }
        startBtn.setEnabled (job != Job::measure && (zipper == nullptr || zipper->finished.load()));
        stopBtn.setEnabled (job == Job::measure || (zipper != nullptr && ! zipper->finished));
        rescanBtn.setEnabled (job != Job::measure);
        queuePanel.setSize (queueView.getWidth() - 8, jmax (queueView.getHeight(), queuePanel.neededHeight()));
        queuePanel.repaint();
        repaint (leftCol.withHeight (40)); repaint (rightCol.withHeight (40));
        repaint (getLocalBounds().removeFromBottom (footH));
        if (scanning) repaint (leftCol.withTop (leftCol.getBottom() - 26));
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
}
