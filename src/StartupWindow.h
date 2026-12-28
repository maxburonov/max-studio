#pragma once
// The Startup window (design/startup_window.png, approved 2026-11-09 14:16): what opens after the start-up screen.
//   left : MAX STUDIO, New Project with its tempo / signature / key (the new-project settings), Open, From Template,
//          and a place to drop a song or stems (a new project, each file on its own track, tempo and key read)
//   right: Recent / Templates / Backups as cards - the project's tempo, key, length and tracks (the facts a save
//          puts at the end of the file), search; a red bar when the app did not close
//          (Quick Look taken out 2026-11-11; 2026-11-12 23:49: a save the user makes keeps a small JPEG of the tracks again,
//          no sound, no Quick Look - an older project's
//          picture and 30 s preview still show until it is saved again)
//          normally last time (open the backup / as saved / safe mode)
//   below: the audio output now, "Show this window at startup", Settings
// Included from Main.cpp.

namespace StartupData
{
    // the facts and the picture a save puts at the end of a project file (<MAXPREVIEW tempo=".." key=".." image="base64"/>)
    struct Info { String tempo, key, sig; double length = 0; int tracks = 0; Image picture; MemoryBlock audio; bool read = false; };

    inline Info read (const File& f, bool withAudio)
    {
        Info out; out.read = true;
        FileInputStream in (f);
        if (! in.openedOk()) return out;
        const int64 size = in.getTotalLength();
        // the element is at the end: read the last part (pictures are a few hundred KB, the sound about 0.5 MB)
        const int64 want = jmin (size, (int64) 6 * 1024 * 1024);
        in.setPosition (size - want);
        MemoryBlock mb; in.readIntoMemoryBlock (mb, (ssize_t) want);
        const String text = String::createStringFromData (mb.getData(), (int) mb.getSize());
        const int at = text.lastIndexOf ("<MAXPREVIEW ");
        if (at < 0) return out;
        const int end = text.indexOf (at, "/>");
        const String el = text.substring (at, end < 0 ? text.length() : end);
        auto attr = [&] (const String& name) -> String
        {
            const int i = el.indexOf (" " + name + "=\"");
            if (i < 0) return {};
            const int s = i + name.length() + 3, e = el.indexOf (s, "\"");
            return e < 0 ? String() : el.substring (s, e).replace ("&quot;", "\"").replace ("&apos;", "'").replace ("&lt;", "<").replace ("&gt;", ">").replace ("&amp;", "&");
        };
        out.tempo = attr ("tempo"); out.key = attr ("key"); out.sig = attr ("sig");
        out.length = attr ("length").getDoubleValue(); out.tracks = attr ("tracks").getIntValue();
        if (auto b64 = attr ("image"); b64.isNotEmpty())
        {
            MemoryOutputStream png;
            if (Base64::convertFromBase64 (png, b64)) out.picture = ImageFileFormat::loadFrom (png.getData(), png.getDataSize());
        }
        if (withAudio)
            if (auto b64 = attr ("audio"); b64.isNotEmpty())
            {
                MemoryOutputStream a;
                if (Base64::convertFromBase64 (a, b64)) out.audio = a.getMemoryBlock();
            }
        return out;
    }

    inline String facts (const Info& i)
    {
        StringArray p;
        if (i.tempo.isNotEmpty()) p.add (i.tempo + " BPM");
        if (i.key.isNotEmpty()) p.add (i.key);
        if (i.length > 0) p.add (String ((int) (i.length / 60.0)) + ":" + String ((int) std::fmod (i.length, 60.0)).paddedLeft ('0', 2));
        return p.joinIntoString (String (CharPointer_UTF8 (" \xc2\xb7 ")));
    }
    inline String when (const File& f)
    {
        const auto t = f.getLastModificationTime(), now = Time::getCurrentTime();
        const auto days = (int) ((Time (now.getYear(), now.getMonth(), now.getDayOfMonth(), 0, 0).toMilliseconds() - Time (t.getYear(), t.getMonth(), t.getDayOfMonth(), 0, 0).toMilliseconds()) / 86400000);
        if (days <= 0) return "Today " + t.formatted ("%H:%M");
        if (days == 1) return "Yesterday";
        return t.formatted ("%d %b");
    }
}

class StartupWindow : public Component, public FileDragAndDropTarget, private Timer, private TextEditor::Listener
{
public:
    struct Actions
    {
        std::function<void()> newProject;                       // with the new-project settings
        std::function<void()> openDialog;                       // File > Open
        std::function<void (const File&)> open;                 // a project (recent or backup)
        std::function<void (const File&)> fromTemplate;         // a project template ("" = the built-in beat starter)
        std::function<void()> templateWindow;                  // the From Template tile: the cards window (when set; else the small menu)
        std::function<void (const StringArray&)> dropFiles;     // a song / stems: a new project with them
        std::function<void (int)> crash;                        // 1 = open the backup, 2 = open as saved, 3 = safe mode
        std::function<void()> audioSettings, settings;
        std::function<void()> close;                            // the window goes
    };

    StartupWindow (te::Engine& e, StringArray recentFiles, bool crashed, Actions a)
        : engine (e), recent (std::move (recentFiles)), showCrash (crashed), act (std::move (a))
    {
        setSize (1100, 660);
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search projects", P().text3); UI::styleField (search);
        search.addListener (this);
        // (2026-12-26, session-25) the field kept both keys for itself
        search.onReturnKey = [this] { if (! cards.empty()) openCard (0); };
        search.onEscapeKey = [this] { if (search.isEmpty()) { if (act.close) act.close(); } else { search.clear(); rebuild(); repaint(); } };
        // the new-project settings (the same as Settings > General > New projects)
        tempo.setRange (30.0, 300.0, 1.0);
        tempo.setSliderStyle (Slider::LinearBarVertical);
        tempo.setTextValueSuffix (" BPM");
        // (independent UI test 2026-11-12: a grey bar over the number, no box like its neighbours) a field like the others:
        // drag up / down to change it, no fill bar
        tempo.setColour (Slider::trackColourId, Colours::transparentBlack);
        tempo.setColour (Slider::backgroundColourId, sig.findColour (ComboBox::backgroundColourId));
        tempo.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);      // (2026-12-26, design-38: paint() draws the round field, as the lists beside it)
        tempo.setValue (Prefs::number ("new.tempo"), dontSendNotification);
        tempo.onValueChange = [this] { Prefs::S().set ("new.tempo", tempo.getValue()); };
        sig.addItemList ({ "4/4", "3/4", "6/8", "2/4", "5/4", "7/8", "12/8" }, 1);
        sig.setSelectedItemIndex (Prefs::choice ("new.timeSig"), dontSendNotification);
        sig.onChange = [this] { Prefs::S().set ("new.timeSig", sig.getSelectedItemIndex()); };
        if (auto* d = Prefs::S().find ("new.key")) key.addItemList (d->choices, 1);
        key.setSelectedItemIndex (Prefs::choice ("new.key"), dontSendNotification);
        key.onChange = [this] { Prefs::S().set ("new.key", key.getSelectedItemIndex()); };
        startWith.addItem ("Empty", 1);
        startWith.addItem ("Beat Starter", 2);
        int id = 3;
        for (auto& f : Settings::templatesDir().findChildFiles (File::findFiles, false, "*.maxs")) { startWith.addItem (f.getFileNameWithoutExtension(), id++); templateFiles.add (f); }
        startWith.setSelectedId (1, dontSendNotification);
        if (auto* dev = engine.getDeviceManager().deviceManager.getCurrentAudioDevice())
        {
            for (auto r : dev->getAvailableSampleRates()) rate.addItem (String (r / 1000.0, std::fmod (r, 1000.0) == 0 ? 0 : 1) + " kHz", (int) r);
            rate.setSelectedId ((int) dev->getCurrentSampleRate(), dontSendNotification);
            rate.onChange = [this]
            {
                auto& dm = engine.getDeviceManager().deviceManager;
                auto setup = dm.getAudioDeviceSetup();
                setup.sampleRate = (double) rate.getSelectedId();
                dm.setAudioDeviceSetup (setup, true);
                // (session-25) what the device really runs at (it can refuse a rate)
                if (auto* now = dm.getCurrentAudioDevice()) rate.setSelectedId ((int) now->getCurrentSampleRate(), dontSendNotification);
                repaint();
            };
        }
        else { rate.addItem ("no device", 1); rate.setSelectedId (1); rate.setEnabled (false); }
        for (auto* c : std::initializer_list<Component*> { &tempo, &sig, &key, &startWith, &rate }) addAndMakeVisible (c);
        showAtStart.setButtonText ("Show this window at startup");
        showAtStart.setToggleState (Prefs::choice ("startup.mode") == 2, dontSendNotification);
        showAtStart.onClick = [this] { Prefs::S().set ("startup.mode", showAtStart.getToggleState() ? 2 : 0); };
        addAndMakeVisible (showAtStart);
        addAndMakeVisible (settingsB);
        settingsB.onClick = [this] { if (act.settings) act.settings(); };
        setWantsKeyboardFocus (true);
        rebuild();
        startTimerHz (20);
    }
    ~StartupWindow() override { ++*readGen; stopPreview(); stopTimer(); }

    // tests
    int numCards() const { return (int) cards.size(); }
    String cardText (int i) const { return isPositiveAndBelow (i, (int) cards.size()) ? cards[(size_t) i].file.getFileNameWithoutExtension() + " | " + StartupData::facts (cards[(size_t) i].info) : String(); }
    void setTab (int t) { tab = t; rebuild(); repaint(); }
    void readAllNow() { for (auto& c : cards) if (! c.info.read) c.info = StartupData::read (c.file, false); repaint(); }
    void press (const String& what)
    {
        if (what == "new") doNew();
        else if (what == "open") { if (act.openDialog) act.openDialog(); }
        else if (what == "first" && ! cards.empty()) openCard (0);
    }

    //==========================================================================
    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (Colour (0xff1b1b1b));
        auto r = getLocalBounds();
        auto foot = r.removeFromBottom (footH);
        auto left = r.removeFromLeft (leftW);
        // left column
        g.setGradientFill (ColourGradient (Colour (0xff171717), 0, 0, Colour (0xff121212), 0, (float) left.getBottom(), false));
        g.fillRect (left);
        g.setColour (Colour (0xff2c2c2c)); g.fillRect (left.getRight() - 1, 0, 1, left.getHeight());
        {
            Font bold (FontOptions (26.0f, Font::bold)), light (FontOptions (26.0f, Font::plain));
            const float w1 = GlyphArrangement::getStringWidth (bold, "MAX");
            g.setColour (Colours::white); g.setFont (bold); g.drawText ("MAX", 22, 22, (int) w1 + 4, 32, Justification::centredLeft);
            g.setFont (light); g.drawText (" STUDIO", 22 + (int) w1, 22, 160, 32, Justification::centredLeft);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText ("Version " + String (JUCE_APPLICATION_VERSION_STRING), 22, 52, 220, 16, Justification::centredLeft);
        }
        paintBig (g, newR, "+", "New Project", "Empty, with the settings below", String (CharPointer_UTF8 ("\xe2\x8c\x98N")), true);
        // the new-project settings box
        {
            g.setColour (c.bg2); g.fillRoundedRectangle (settingsR.toFloat(), 10.0f);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
            g.drawText ("New project", settingsR.getX() + 12, settingsR.getY() + 4, 200, 14, Justification::centredLeft);
            g.setColour (sig.findColour (ComboBox::backgroundColourId)); g.fillRoundedRectangle (tempo.getBounds().toFloat().reduced (0.5f), jmin (7.0f, tempo.getHeight() * 0.3f));
            g.setColour (c.text3);
            for (auto [comp, label] : { std::pair<Component*, const char*> { &tempo, "Tempo" }, { &sig, "Signature" }, { &key, "Key" }, { &startWith, "Start with" }, { &rate, "Sample rate" } })
                g.drawText (label, comp->getX(), comp->getY() - 14, comp->getWidth(), 12, Justification::centredLeft);
        }
        paintBig (g, openR, "folder", String (CharPointer_UTF8 ("Open\xe2\x80\xa6")), "A project from disk", String (CharPointer_UTF8 ("\xe2\x8c\x98O")), false);
        paintBig (g, templR, "page", "From Template", templateFiles.isEmpty() ? String ("Beat starter, your templates") : String (templateFiles.size()) + " templates + beat starter", {}, false);
        // the drop place
        {
            auto d = dropR.toFloat();
            Path p; p.addRoundedRectangle (d, 10.0f);
            PathStrokeType st (1.5f); float dash[] = { 5.0f, 4.0f };
            Path dashed; st.createDashedStroke (dashed, p, dash, 2);
            g.setColour (dragOver ? c.accent : Colour (0xff3e3e3e)); g.fillPath (dashed);
            if (dragOver) { g.setColour (c.accent.withAlpha (0.12f)); g.fillRoundedRectangle (d, 10.0f); }
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText ("Drop a song or stems here", dropR.withTrimmedTop (16).withHeight (18), Justification::centred);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawFittedText ("A new project is made with each file on its own track, the tempo and key read from the audio",
                              dropR.reduced (14, 0).withTrimmedTop (38).withHeight (40), Justification::centredTop, 3);
        }

        // right: tabs
        const char* tabs[] = { "Recent", "Templates", "Backups" };
        for (int i = 0; i < 3; ++i)
        {
            auto t = tabR (i);
            if (i == tab) { g.setColour (c.bg3); g.fillRoundedRectangle (t.toFloat(), 7.0f); }
            g.setColour (i == tab ? c.text : c.text2); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText (tabs[i], t, Justification::centred);
        }
        // the crash bar
        if (showCrash)
        {
            auto b = crashR.toFloat();
            g.setColour (Colour (0xffff3d2e).withAlpha (0.13f)); g.fillRoundedRectangle (b, 9.0f);
            g.setColour (Colour (0xffff3d2e).withAlpha (0.45f)); g.drawRoundedRectangle (b.reduced (0.5f), 9.0f, 1.0f);
            g.setColour (Colour (0xffff3d2e)); g.fillEllipse (b.getX() + 12.0f, b.getCentreY() - 4.0f, 8.0f, 8.0f);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText ("Max Studio closed unexpectedly last time.", crashR.withTrimmedLeft (28).withTrimmedTop (8).withHeight (16), Justification::centredLeft, true);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText ("Open the automatic backup, the project as it was saved, or in safe mode (its third-party plug-ins taken out)",
                        crashR.withTrimmedLeft (28).withTrimmedTop (26).withHeight (16).withTrimmedRight (330), Justification::centredLeft, true);
            for (int i = 0; i < 3; ++i)
            {
                const char* n[] = { "Open the backup", "Open as saved", "Safe mode" };
                auto br = crashBtn (i);
                g.setColour (i == 0 ? c.accent : c.bg3); g.fillRoundedRectangle (br.toFloat(), 6.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                g.drawText (n[i], br, Justification::centred);
            }
        }
        // cards
        for (size_t i = 0; i < cards.size() && i < cardRects.size(); ++i) if (! cardRects[i].isEmpty()) paintCard (g, cards[i], cardRects[i], (int) i == hoverCard);
        if (cards.empty())
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.5f)));
            g.drawText (tab == 0 ? (search.isEmpty() ? String ("No recent projects yet") : "Nothing matches \"" + search.getText() + "\"")
                                 : tab == 1 ? String ("No templates yet: File > Save as Template makes one") : String ("No backups of the recent projects"),
                        gridArea(), Justification::centred);
        }
        if (moreR.getWidth() > 0)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
            g.drawText ("Show all " + String (listCount) + String (CharPointer_UTF8 (" \xe2\x86\x92")), moreR, Justification::centred);
        }
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        const bool anyAudio = std::any_of (cards.begin(), cards.end(), [] (const Card& cd) { return cd.hasAudio; });      // (session-25: only old projects have it)
        g.drawText (String (CharPointer_UTF8 (anyAudio ? "Click: open  \xc2\xb7  \xe2\x96\xb6: hear its first 30 s  \xc2\xb7  right-click: Show in Finder"
                                                       : "Click: open  \xc2\xb7  right-click: Show in Finder")),
                    gridArea().removeFromBottom (18), Justification::centredLeft, true);

        // footer
        g.setColour (Colour (0xff181818)); g.fillRect (foot);
        g.setColour (Colour (0xff2c2c2c)); g.fillRect (foot.removeFromTop (1));
        auto* dev = engine.getDeviceManager().deviceManager.getCurrentAudioDevice();
        g.setColour (dev != nullptr ? Colour (0xff00c853) : Colour (0xffff3d2e));
        g.fillEllipse (18.0f, (float) foot.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
        String devText = dev == nullptr ? String ("No audio output") : "Output: " + dev->getName() + String (CharPointer_UTF8 (" \xc2\xb7 "))
                         + String (dev->getCurrentSampleRate() / 1000.0, 1) + String (CharPointer_UTF8 (" kHz \xc2\xb7 ")) + String (dev->getCurrentBufferSizeSamples())
                         + " samples (" + String (1000.0 * dev->getCurrentBufferSizeSamples() / jmax (1.0, dev->getCurrentSampleRate()), 1) + " ms)";
        const int tw = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), devText);
        g.drawText (devText, 32, foot.getY(), tw + 4, foot.getHeight(), Justification::centredLeft);
        changeR = { 32 + tw + 14, foot.getY(), 70, foot.getHeight() };
        g.setColour (c.accent2); g.drawText (String (CharPointer_UTF8 ("Change\xe2\x80\xa6")), changeR, Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto foot = r.removeFromBottom (footH).reduced (12, 7);
        settingsB.setBounds (foot.removeFromRight (100));
        foot.removeFromRight (12);
        showAtStart.setBounds (foot.removeFromRight (230));
        auto left = r.removeFromLeft (leftW).reduced (20, 0);
        left.removeFromTop (84);
        newR = left.removeFromTop (60); left.removeFromTop (10);
        settingsR = left.removeFromTop (124); left.removeFromTop (10);
        {
            auto s = settingsR.reduced (12, 0).withTrimmedTop (38);
            auto row1 = s.removeFromTop (30); s.removeFromTop (18);
            auto row2 = s.removeFromTop (30);
            const int w3 = (row1.getWidth() - 12) / 3;
            tempo.setBounds (row1.removeFromLeft (w3)); row1.removeFromLeft (6);
            sig.setBounds (row1.removeFromLeft (w3)); row1.removeFromLeft (6);
            key.setBounds (row1);
            const int w2 = (row2.getWidth() - 6) / 2;
            startWith.setBounds (row2.removeFromLeft (w2)); row2.removeFromLeft (6);
            rate.setBounds (row2);
        }
        openR = left.removeFromTop (56); left.removeFromTop (10);
        templR = left.removeFromTop (56);
        dropR = left.withTrimmedTop (14).withTrimmedBottom (16);
        auto right = r.reduced (22, 18);
        search.setBounds (right.getRight() - 250, right.getY(), 250, 30);
        layoutCards();
    }

    void mouseMove (const MouseEvent& e) override
    {
        int h = -1;
        for (size_t i = 0; i < cardRects.size(); ++i) if (cardRects[i].contains (e.getPosition())) h = (int) i;
        if (h != hoverCard) { hoverCard = h; repaint(); }
        setMouseCursor (h >= 0 || newR.contains (e.getPosition()) || openR.contains (e.getPosition()) || templR.contains (e.getPosition()) ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
    }
    void mouseExit (const MouseEvent&) override { hoverCard = -1; repaint(); }
    void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
    {
        if (lastFirstRow <= 0) return;
        wheel -= w.deltaY * 4.0f;
        const int steps = (int) wheel; wheel -= (float) steps;
        const int to = jlimit (0, lastFirstRow, firstRow + steps);
        if (to != firstRow) { firstRow = to; hoverCard = -1; layoutCards(); repaint(); }
    }
    int firstRow = 0, lastFirstRow = 0;
    float wheel = 0;

    void mouseUp (const MouseEvent& e) override
    {
        const auto p = e.getPosition();
        if (newR.contains (p)) { doNew(); return; }
        if (openR.contains (p)) { if (act.openDialog) act.openDialog(); return; }
        if (templR.contains (p)) { if (act.templateWindow) act.templateWindow(); else templateMenu(); return; }
        if (changeR.contains (p)) { if (act.audioSettings) act.audioSettings(); return; }
        for (int i = 0; i < 3; ++i) if (tabR (i).contains (p)) { tab = i; firstRow = 0; stopPreview(); rebuild(); repaint(); return; }
        if (showCrash) for (int i = 0; i < 3; ++i) if (crashBtn (i).contains (p)) { if (act.crash) act.crash (i + 1); return; }
        if (moreR.contains (p)) { showAll = true; rebuild(); repaint(); return; }
        for (size_t i = 0; i < cardRects.size(); ++i)
            if (cardRects[i].contains (p))
            {
                if (e.mods.isPopupMenu())
                {
                    PopupMenu m; auto f = cards[i].file;
                    m.addItem ("Show in Finder", [f] { f.revealToUser(); });
                    m.showMenuAsync (PopupMenu::Options().withMousePosition());
                    return;
                }
                if (playRect (cardRects[i]).contains (p) && cards[i].hasAudio) { togglePreview ((int) i); return; }
                openCard ((int) i);
                return;
            }
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::escapeKey) { if (act.close) act.close(); return true; }          // (session-25: it made a new project)
        if (k == KeyPress ('n', ModifierKeys::commandModifier, 0)) { doNew(); return true; }
        if (k == KeyPress ('o', ModifierKeys::commandModifier, 0)) { if (act.openDialog) act.openDialog(); return true; }
        if (k == KeyPress::returnKey && ! cards.empty()) { openCard (0); return true; }
        return false;
    }

    bool isInterestedInFileDrag (const StringArray& files) override
    {
        for (auto& f : files) if (File (f).hasFileExtension ("maxs;wav;aif;aiff;mp3;flac;m4a;ogg;caf") || File (f).isDirectory()) return true;
        return false;
    }
    void fileDragEnter (const StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const StringArray& files, int, int) override
    {
        dragOver = false;
        for (auto& f : files) if (File (f).hasFileExtension ("maxs")) { if (act.open) act.open (File (f)); return; }       // (session-25: a project was refused)
        // (2026-12-26, ideas-B 1) a song's folder goes in whole: its MIDI files were left out
        for (auto& f : files) if (File (f).isDirectory()) { if (act.dropFiles) act.dropFiles (files); return; }
        StringArray audio;
        for (auto& f : files)
        {
            File x (f);
            if (x.isDirectory()) { for (auto& c : x.findChildFiles (File::findFiles, false)) if (c.hasFileExtension ("wav;aif;aiff;mp3;flac;m4a;ogg;caf")) audio.add (c.getFullPathName()); }
            else if (x.hasFileExtension ("wav;aif;aiff;mp3;flac;m4a;ogg;caf")) audio.add (f);
        }
        if (! audio.isEmpty() && act.dropFiles) act.dropFiles (audio);
    }

private:
    te::Engine& engine;
    StringArray recent;
    bool showCrash = false;
    Actions act;
    TextEditor search;
    Slider tempo;
    ComboBox sig, key, startWith, rate;
    ToggleButton showAtStart;
    TextButton settingsB { String (CharPointer_UTF8 ("Settings\xe2\x80\xa6")) };
    Array<File> templateFiles;
    static constexpr int leftW = 300, footH = 46;
    Rectangle<int> newR, settingsR, openR, templR, dropR, changeR, moreR;
    int tab = 0, hoverCard = -1, listCount = 0;
    bool showAll = false, dragOver = false;

    struct Card { File file; StartupData::Info info; bool hasAudio = false, away = false; };      // away: its drive is not plugged in (session-25)
    static bool driveAway (const File& f)
    {
        const auto p = f.getFullPathName();
        return p.startsWith ("/Volumes/") && ! File ("/Volumes/" + driveOf (f)).isDirectory();
    }
    static String driveOf (const File& f) { return f.getFullPathName().fromFirstOccurrenceOf ("/Volumes/", false, false).upToFirstOccurrenceOf ("/", false, false); }
    std::vector<Card> cards;
    std::vector<Rectangle<int>> cardRects;
    std::unique_ptr<Thread> reader;

    // the preview player
    AudioFormatManager formats;
    std::unique_ptr<AudioFormatReaderSource> previewSource;
    AudioTransportSource transport;
    AudioSourcePlayer player;
    int playing = -1;
    bool playerOn = false;

    Rectangle<int> tabR (int i) const { const int x0 = leftW + 22; const int w[] = { 78, 100, 88 }; int x = x0; for (int k = 0; k < i; ++k) x += w[k] + 4; return { x, 18, w[i], 30 }; }
    Rectangle<int> crashR { 0, 0, 0, 0 };
    Rectangle<int> crashBtn (int i) const
    {
        // right-aligned: [Open the backup] [Open as saved] [Safe mode]
        const int w[] = { 128, 110, 90 };
        int x = crashR.getRight() - 12;
        for (int k = 2; k >= i; --k) { x -= w[k]; if (k > i) x -= 6; }
        return { x, crashR.getY() + 13, w[i], 28 };
    }
    Rectangle<int> gridArea() const
    {
        auto r = getLocalBounds().withTrimmedBottom (footH).withTrimmedLeft (leftW).reduced (22, 18);
        r.removeFromTop (44);
        if (showCrash) r.removeFromTop (66);
        return r;
    }
    static Rectangle<int> playRect (Rectangle<int> card) { return { card.getX() + 8, card.getY() + 64, 24, 24 }; }

    void paintBig (Graphics& g, Rectangle<int> r, const String& icon, const String& title, const String& sub, const String& keyText, bool accent)
    {
        auto& c = P();
        const bool hot = r.contains (getMouseXYRelative());
        g.setColour (accent ? (hot ? c.accent.brighter (0.1f) : c.accent) : (hot ? c.bg3 : c.bg2)); g.fillRoundedRectangle (r.toFloat(), 10.0f);
        auto ic = Rectangle<int> (r.getX() + 12, r.getCentreY() - 15, 30, 30);
        g.setColour (Colours::white.withAlpha (0.12f)); g.fillRoundedRectangle (ic.toFloat(), 8.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (15.0f), Font::bold));
        if (const auto sign = UI::menuGlyph (icon); ! sign.isEmpty())        // (design-38: the drawn folder and page, as in the menus)
            g.strokePath (sign, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation ((float) ic.getCentreX() - 8.0f, (float) ic.getCentreY() - 8.0f));
        else g.drawText (icon, ic, Justification::centred);
        g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (title, r.getX() + 54, r.getY() + 8, r.getWidth() - 110, 22, Justification::centredLeft, true);
        g.setColour (Colours::white.withAlpha (accent ? 0.85f : 0.6f)); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (sub, r.getX() + 54, r.getY() + 28, r.getWidth() - 70, 18, Justification::centredLeft, true);
        if (keyText.isNotEmpty()) { g.setFont (FontOptions (UI::fs (10.5f), Font::bold)); g.drawText (keyText, r.withTrimmedRight (14), Justification::centredRight); }
    }

    void paintCard (Graphics& g, const Card& cd, Rectangle<int> r, bool hot)
    {
        auto& c = P();
        g.setColour (c.bg2); g.fillRoundedRectangle (r.toFloat(), 10.0f);
        auto thumb = r.withHeight (96);
        g.saveState();
        Path clip; { auto tf = thumb.toFloat(); clip.addRoundedRectangle (tf.getX(), tf.getY(), tf.getWidth(), tf.getHeight(), 10.0f, 10.0f, true, true, false, false); }
        g.reduceClipRegion (clip);
        g.setColour (Colour (0xff0e0e0e)); g.fillRect (thumb);
        if (cd.info.picture.isValid()) g.drawImage (cd.info.picture, thumb.toFloat(), RectanglePlacement::fillDestination | RectanglePlacement::xLeft | RectanglePlacement::yTop);
        else if (cd.info.read && cd.info.tracks > 0)
        {
            g.setColour (c.text3.withAlpha (0.7f)); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (String (cd.info.tracks) + (cd.info.tracks == 1 ? " track" : " tracks"), thumb, Justification::centred);
        }
        g.restoreState();
        if (cd.hasAudio)
        {
            auto pr = playRect (r).toFloat();
            g.setColour (Colours::white.withAlpha (0.92f)); g.fillEllipse (pr);
            g.setColour (Colour (0xff111111));
            Path tri;
            if (playing >= 0 && &cards[(size_t) playing] == &cd) { g.fillRect (pr.getCentreX() - 4.0f, pr.getCentreY() - 5.0f, 3.0f, 10.0f); g.fillRect (pr.getCentreX() + 1.0f, pr.getCentreY() - 5.0f, 3.0f, 10.0f); }
            else { tri.addTriangle (pr.getCentreX() - 3.0f, pr.getCentreY() - 5.0f, pr.getCentreX() - 3.0f, pr.getCentreY() + 5.0f, pr.getCentreX() + 5.0f, pr.getCentreY()); g.fillPath (tri); }
        }
        if (hot) { g.setColour (c.accent); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.0f, 2.0f); }
        if (cd.away)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText ("\"" + driveOf (cd.file) + "\" is not plugged in", thumb.reduced (8, 0), Justification::centred, true);
        }
        g.setColour (cd.away ? c.text3 : c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText (cd.file.getFileNameWithoutExtension(), r.getX() + 10, thumb.getBottom() + 6, r.getWidth() - 20, 18, Justification::centredLeft, true);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        if (cd.away) return;
        auto bottom = Rectangle<int> (r.getX() + 10, thumb.getBottom() + 26, r.getWidth() - 20, 16);
        g.drawText (StartupData::when (cd.file), bottom, Justification::centredRight, true);
        g.drawText (cd.info.read ? StartupData::facts (cd.info) : String (CharPointer_UTF8 ("\xe2\x80\xa6")), bottom.withTrimmedRight (70), Justification::centredLeft, true);
    }

    void layoutCards()
    {
        cardRects.clear(); moreR = {};
        auto a = gridArea();
        crashR = showCrash ? Rectangle<int> (a.getX(), getLocalBounds().withTrimmedLeft (leftW).reduced (22, 18).getY() + 44, a.getWidth(), 54) : Rectangle<int>();
        a.removeFromBottom (24);
        const int cols = 3, gap = 12, cw = (a.getWidth() - gap * (cols - 1)) / cols, ch = 150;
        const int rows = jmax (1, (a.getHeight() + gap) / (ch + gap));
        const int fit = cols * rows;
        const int n = (int) cards.size();
        const bool more = ! showAll && n > fit;
        lastFirstRow = more ? 0 : jmax (0, (n + cols - 1) / cols - rows);
        firstRow = jlimit (0, lastFirstRow, firstRow);
        for (int i = 0; i < jmin (n, more ? fit - 1 : n); ++i)
        {
            // (2026-12-24) the wheel moves the rows; a card above or below the window has no place
            const int row = i / cols - firstRow;
            cardRects.push_back (row < 0 || row >= rows ? Rectangle<int>() : Rectangle<int> (a.getX() + (i % cols) * (cw + gap), a.getY() + row * (ch + gap), cw, ch));
        }
        if (more) { const int i = fit - 1; moreR = { a.getX() + (i % cols) * (cw + gap), a.getY() + (i / cols) * (ch + gap), cw, ch }; }
        listCount = n;
    }

    void rebuild()
    {
        stopPreview();
        cards.clear();
        Array<File> files;
        if (tab == 0) for (auto& r : recent) { File f (r); if (f.existsAsFile() || driveAway (f)) files.add (f); }
        if (tab == 1) for (auto& f : Settings::templatesDir().findChildFiles (File::findFiles, false, "*.maxs")) files.add (f);
        if (tab == 2)
        {
            for (auto& r : recent)
                for (auto& f : File (r).getParentDirectory().getChildFile ("Backups").findChildFiles (File::findFiles, false, "*.maxs")) files.addIfNotAlreadyThere (f);
            for (auto& f : Settings::unsavedBackupDir().findChildFiles (File::findFiles, false, "*.maxs")) files.addIfNotAlreadyThere (f);      // (2026-12-26, session-24: songs never saved)
            std::sort (files.begin(), files.end(), [] (const File& x, const File& y) { return x.getLastModificationTime() > y.getLastModificationTime(); });
            files.removeRange (40, files.size());
        }
        const auto q = search.getText().trim();
        for (auto& f : files) if (q.isEmpty() || f.getFileNameWithoutExtension().containsIgnoreCase (q)) cards.push_back ({ f, {}, false, tab == 0 && ! f.existsAsFile() });
        layoutCards();
        // the pictures and facts, read in the background (a project file can be large)
        std::vector<File> toRead; for (auto& c : cards) toRead.push_back (c.file);
        SafePointer<StartupWindow> sp (this);
        const int gen = ++*readGen;
        Thread::launch ([toRead, sp, gen, now = readGen]
        {
            for (auto& f : toRead)
            {
                if (*now != gen) return;                      // (2026-12-26, main-33: another letter was typed, or the window is gone)
                auto info = StartupData::read (f, true);
                const bool hasAudio = info.audio.getSize() > 0;
                info.audio.reset();
                MessageManager::callAsync ([sp, gen, f, info, hasAudio]
                {
                    if (sp == nullptr || *sp->readGen != gen) return;
                    for (auto& c : sp->cards) if (c.file == f) { c.info = info; c.hasAudio = hasAudio; }
                    sp->repaint();
                });
            }
        });
    }
    std::shared_ptr<std::atomic<int>> readGen = std::make_shared<std::atomic<int>> (0);

    void openCard (int i)
    {
        if (! isPositiveAndBelow (i, (int) cards.size())) return;
        stopPreview();
        const auto f = cards[(size_t) i].file;
        if (cards[(size_t) i].away && ! f.existsAsFile())        // (the window stays)
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Max Studio", "\"" + f.getFileNameWithoutExtension() + "\" is on \"" + driveOf (f) + "\", which is not plugged in. Plug it in, then click it again.", {}, this);
            return;
        }
        if (tab == 1) { if (act.fromTemplate) act.fromTemplate (f); }
        else if (act.open) act.open (f);
    }

    void doNew()
    {
        stopPreview();
        const int id = startWith.getSelectedId();
        if (id == 1) { if (act.newProject) act.newProject(); }
        else if (id == 2) { if (act.fromTemplate) act.fromTemplate (File()); }
        else if (act.fromTemplate) act.fromTemplate (templateFiles[id - 3]);
    }

    void templateMenu()
    {
        PopupMenu m;
        m.addItem ("Beat Starter (drums, 808, synth, vocals)", [this] { if (act.fromTemplate) act.fromTemplate (File()); });
        if (! templateFiles.isEmpty()) m.addSeparator();
        for (auto& f : templateFiles) m.addItem (f.getFileNameWithoutExtension(), [this, f] { if (act.fromTemplate) act.fromTemplate (f); });
        m.addSeparator();
        m.addItem ("Show the Templates", [this] { tab = 1; rebuild(); repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (templR)));
    }

    void togglePreview (int i)
    {
        const bool same = playing == i;
        stopPreview();
        if (same) return;
        auto info = StartupData::read (cards[(size_t) i].file, true);
        if (info.audio.getSize() == 0) return;
        if (formats.getNumKnownFormats() == 0) formats.registerBasicFormats();
        auto* r = formats.createReaderFor (std::make_unique<MemoryInputStream> (info.audio, true));
        if (r == nullptr) return;
        previewSource = std::make_unique<AudioFormatReaderSource> (r, true);
        transport.setSource (previewSource.get(), 0, nullptr, r->sampleRate, 2);
        player.setSource (&transport);
        engine.getDeviceManager().deviceManager.addAudioCallback (&player);
        playerOn = true;
        transport.setPosition (0.0);
        transport.start();
        playing = i;
        repaint();
    }
    void stopPreview()
    {
        if (playerOn) { transport.stop(); engine.getDeviceManager().deviceManager.removeAudioCallback (&player); player.setSource (nullptr); playerOn = false; }
        transport.setSource (nullptr);
        previewSource.reset();
        if (playing >= 0) { playing = -1; repaint(); }
    }

    void timerCallback() override
    {
        if (playerOn && ! transport.isPlaying()) stopPreview();
        static int tick = 0;
        if (++tick % 10 == 0) repaint (0, getHeight() - footH, getWidth(), footH);      // the device line
    }
    void textEditorTextChanged (TextEditor&) override { rebuild(); repaint(); }
};
