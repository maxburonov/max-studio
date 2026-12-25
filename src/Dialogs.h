#pragma once
#include "Project.h"
#include "ControlSurface.h"
#include "KompleteKontrol.h"
#include "Glass.h"

//==============================================================================
// glass: this dialog's content paints its background with Glass::fillBackground, so it may be a glass window (Glass.h)
inline void showInWindow (const String& title, Component* content, Component* parent, bool resizable = false, bool glass = false)
{
    if (glass && Glass::enabled()) { new Glass::Dialog (title, content, parent, resizable); return; }
    DialogWindow::LaunchOptions o;
    o.dialogTitle = title;
    o.dialogBackgroundColour = P().bg2;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = resizable;
    o.componentToCentreAround = parent;
    o.content.setOwned (content);
    if (auto* w = o.launchAsync()) w->getProperties().set ("maxDialog", true);
}

// (0.1.6, user 23:50: "with the performance meter open I can't work in the arrange") a tool window that does not
// block the main window: the arrange, mixer and transport keep working while it is open. One per title (asking again
// brings it to the front); the main window's key commands still work while it has the focus (keys it does not use
// go on to them); closed with the project like the dialogs.
inline std::function<bool()>& toolWindowBlocker() { static std::function<bool()> f; return f; }
// (2026-12-26, render-settings-20) what an open tool window shows (nullptr: not open)
inline Component* toolWindowContent (const String& title)
{
    for (int i = TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
        if (auto* w = dynamic_cast<DocumentWindow*> (TopLevelWindow::getTopLevelWindow (i)); w != nullptr && w->getProperties()["maxTool"].toString() == title) return w->getContentComponent();
    return nullptr;
}
inline void showToolWindow (const String& title, Component* content, Component* parent, bool resizable = true, KeyListener* keys = nullptr)
{
    for (int i = TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
        if (auto* w = TopLevelWindow::getTopLevelWindow (i); w != nullptr && w->getProperties()["maxTool"].toString() == title)
        {
            delete content;
            w->setVisible (true);
            w->toFront (true);
            return;
        }
    struct ToolWindow : public DocumentWindow
    {
        ToolWindow (const String& t, KeyListener* k) : DocumentWindow (t, P().bg2, DocumentWindow::closeButton, true), keys (k)
        {
            if (keys != nullptr) addKeyListener (keys);
            esc.w = this; addKeyListener (&esc);        // (after the commands: asked before them)
        }
        ~ToolWindow() override { removeKeyListener (&esc); if (keys != nullptr) removeKeyListener (keys); }
        // (2026-12-23, found by tools/screencheck) Esc belongs to the window: the command "Close Plugin Windows" has the same key and took it
        // first, so Settings, Routing, Render ... never closed with Esc
        static bool closeBlocked() { return toolWindowBlocker() && toolWindowBlocker()(); }       // (a render is running: its window must stay)
        struct Esc : public KeyListener
        {
            ToolWindow* w = nullptr;
            bool keyPressed (const KeyPress& k, Component*) override { if (k != KeyPress::escapeKey) return false; w->closeButtonPressed(); return true; }
        } esc;
        void closeButtonPressed() override { if (closeBlocked()) return; MessageManager::callAsync ([sp = SafePointer<Component> (this)] { delete sp.getComponent(); }); }
        // the place and size it had last time
        void moved() override   { DocumentWindow::moved();   keep(); }
        void resized() override { DocumentWindow::resized(); keep(); }
        void keep() { if (placed && isVisible() && ! isMinimised()) Settings::get().setValue (key(), getBounds().toString()); }
        String key() const { return "toolWin." + getName().retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"); }
        bool placed = false;
        KeyListener* keys = nullptr;
    };
    auto* w = new ToolWindow (title, keys);
    w->setUsingNativeTitleBar (true);
    w->setContentOwned (content, true);
    w->setResizable (resizable, false);
    w->getProperties().set ("maxDialog", true);
    w->getProperties().set ("maxTool", title);
    if (parent != nullptr) w->centreAroundComponent (parent, w->getWidth(), w->getHeight());
    if (auto saved = Settings::get().getValue (w->key()); saved.isNotEmpty())
    {
        auto r = Rectangle<int>::fromString (saved);
        if (! resizable || title == "Settings") r = r.withSize (w->getWidth(), w->getHeight());
        if (r.getWidth() > 60 && r.getHeight() > 40 && placeOnScreen (r)) w->setBounds (r);
    }
    w->setVisible (true);
    w->placed = true;
    w->toFront (true);
}

// a project is closing / another one opens: the dialogs showing its clips and tracks close first
// (they hold its clips; released after the project is gone, they crash)
// a tool window that shows this project's tracks / clips is closed before the project goes (review A2, 2026-12-22:
// Track Manager, Chord Pads and Routing kept the old project's tracks alive - the same kind of crash as aiNewTrack)
inline void closeToolWindow (const String& title)
{
    for (int i = TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
        if (auto* w = TopLevelWindow::getTopLevelWindow (i); w != nullptr && w->getProperties()["maxTool"].toString() == title)
            delete w;
}

// (review A2) at a project change every tool window goes, except the ones that hold nothing of a project: a new window is
// closed on its own, nobody has to remember to add it to a list
inline void closeProjectToolWindows (const StringArray& keep)
{
    for (int i = TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
        if (auto* w = TopLevelWindow::getTopLevelWindow (i); w != nullptr && w->getProperties().contains ("maxTool")
              && ! keep.contains (w->getProperties()["maxTool"].toString()))
            delete w;
}

inline void closeAllDialogs()
{
    for (int i = TopLevelWindow::getNumTopLevelWindows(); --i >= 0;)
        if (auto* w = TopLevelWindow::getTopLevelWindow (i); w != nullptr && ! w->getProperties().contains ("maxTool")
              && (w->getProperties().contains ("maxDialog") || dynamic_cast<DialogWindow*> (w) != nullptr))      // (also those not opened by
                                                      // showInWindow: a plug-in's plain controls and Grid to Audio hold the project's objects)
            delete w;
}

//==============================================================================
// Clip properties (F1): position, gain, pitch, time-stretch mode, fades,
// external editor.
class ClipProperties : public Component
{
public:
    ClipProperties (Project& p, te::Clip& c) : project (p), clip (&c)
    {
        auto add = [this] (Component& comp) { addAndMakeVisible (comp); };
        for (auto* l : { &nameL, &gainL, &pitchL, &modeL, &fadeInL, &fadeOutL, &rateL })
            add (*l);
        add (name); add (gain); add (pitch); add (mode); add (fadeIn); add (fadeOut); add (keepPitch); add (reverse);
        add (rate); add (externalB); add (externalB2); add (okB);

        name.setText (clip->getName());
        name.onTextChange = [this] { clip->setName (name.getText()); };

        auto* ac = dynamic_cast<te::AudioClipBase*> (clip.get());
        for (auto* s : { &gain, &pitch, &fadeIn, &fadeOut, &rate })
        {
            s->setSliderStyle (Slider::LinearHorizontal);
            s->setTextBoxStyle (Slider::TextBoxRight, false, 70, 22);
            s->setEnabled (ac != nullptr);
        }
        gain.setRange (-48.0, 24.0, 0.1); gain.setTextValueSuffix (" dB");
        pitch.setRange (-24.0, 24.0, 0.01); pitch.setTextValueSuffix (" st");
        fadeIn.setRange (0.0, 4.0, 0.001); fadeIn.setTextValueSuffix (" s");
        fadeOut.setRange (0.0, 4.0, 0.001); fadeOut.setTextValueSuffix (" s");
        rate.setRange (0.25, 4.0, 0.001); rate.setTextValueSuffix ("x");

        mode.addItem (String (juce::CharPointer_UTF8 ("Soloist (voice)")), 1);
        mode.addItem (String (juce::CharPointer_UTF8 ("Polyphonic")), 2);
        mode.addItem (String (juce::CharPointer_UTF8 ("Beats")), 3);
        mode.addItem (String (juce::CharPointer_UTF8 ("Polyphonic light")), 4);
        mode.addItem ("Off", 5);
        mode.setTooltip ("Soloist: one voice, no phasiness. Polyphonic: pads, chords, mixes. Beats: drums, percussion. Light: less CPU. Off: resampling, pitch follows speed");

        if (ac != nullptr)
        {
            gain.setValue (ac->getGainDB(), dontSendNotification);
            pitch.setValue (ac->getPitchChange(), dontSendNotification);
            fadeIn.setValue (ac->getFadeIn().inSeconds(), dontSendNotification);
            fadeOut.setValue (ac->getFadeOut().inSeconds(), dontSendNotification);
            rate.setValue (ac->getSpeedRatio(), dontSendNotification);
            keepPitch.setToggleState (ac->getTimeStretchMode() != te::TimeStretcher::disabled, dontSendNotification);
            reverse.setToggleState (ac->getIsReversed(), dontSendNotification);
            auto m = ac->getTimeStretchMode();
            mode.setSelectedId (m == te::TimeStretcher::maxSoloist ? 1
                              : m == te::TimeStretcher::signalsmithDefault ? 2
                              : (m == te::TimeStretcher::soundtouchBetter || m == te::TimeStretcher::soundtouchNormal) ? 3
                              : m == te::TimeStretcher::signalsmithCheaper ? 4 : 5, dontSendNotification);

            gain.onValueChange = [this, ac] { ac->setGainDB ((float) gain.getValue()); };
            pitch.onValueChange = [this, ac] { ensureStretch (ac); ac->setPitchChange ((float) pitch.getValue()); };
            fadeIn.onValueChange = [this, ac] { ac->setFadeIn (te::TimeDuration::fromSeconds (fadeIn.getValue())); };
            fadeOut.onValueChange = [this, ac] { ac->setFadeOut (te::TimeDuration::fromSeconds (fadeOut.getValue())); };
            rate.onValueChange = [this, ac]
            {
                const double was = Tools::fileRate (*ac), off = ac->getPosition().getOffset().inSeconds();
                auto oldLen = ac->getPosition().getLength().inSeconds() * was;
                if (ac->getAutoTempo()) ac->setAutoTempo (false);
                ac->setSpeedRatio (rate.getValue());
                ac->setLength (te::TimeDuration::fromSeconds (oldLen / rate.getValue()), true);
                ac->setOffset (te::TimeDuration::fromSeconds (off * was / rate.getValue()));      // (2026-12-24: a trimmed clip keeps its place in the recording)
            };
            mode.onChange = [this, ac] { applyMode (ac); };
            keepPitch.onClick = [this, ac] { if (keepPitch.getToggleState() && mode.getSelectedId() == 5) mode.setSelectedId (1); else if (! keepPitch.getToggleState()) mode.setSelectedId (5); applyMode (ac); };
            reverse.onClick = [this, ac] { ac->setIsReversed (reverse.getToggleState()); };
        }

        externalB.onClick = [this] { openExternal (0); };
        externalB2.onClick = [this] { openExternal (1); };
        for (int i = 0; i < 2; ++i)                                     // the buttons name the chosen editors
            if (auto n = ExternalEditors::shortName (i); n.isNotEmpty())
                (i == 0 ? externalB : externalB2).setButtonText ("Open in " + n + String (juce::CharPointer_UTF8 ("\xe2\x80\xa6")));
        externalB.setEnabled (dynamic_cast<te::WaveAudioClip*> (clip.get()) != nullptr);
        externalB2.setEnabled (externalB.isEnabled());
        okB.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };

        UI::styleField (name);
        setSize (640, 306);
    }

    void paint (Graphics& g) override
    {
        Glass::fillBackground (g, *this, P().bg2);
        g.setColour (P().text3);
        g.setFont (FontOptions (UI::fs (10.0f)));
        g.drawText ("TIME STRETCH / PITCH SHIFT", stretchTitle, Justification::centredLeft);      // (2026-12-26, design-1: resized() gives the places)
        g.drawText ("EXTERNAL EDITOR", editorTitle, Justification::centredLeft);
    }
    Rectangle<int> stretchTitle, editorTitle;

    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 16);
        auto row = [&] (Label& l, Component& c) { auto rr = r.removeFromTop (28); l.setBounds (rr.removeFromLeft (110)); c.setBounds (rr); r.removeFromTop (6); };
        row (nameL, name);
        row (gainL, gain);
        { auto rr = r.removeFromTop (28); fadeInL.setBounds (rr.removeFromLeft (110)); fadeIn.setBounds (rr.removeFromLeft (rr.getWidth() / 2 - 8)); rr.removeFromLeft (16); fadeOutL.setBounds (rr.removeFromLeft (70)); fadeOut.setBounds (rr); r.removeFromTop (6); }
        stretchTitle = r.removeFromTop (22).withTrimmedTop (4).withHeight (14);
        row (modeL, mode);
        { auto rr = r.removeFromTop (28); pitchL.setBounds (rr.removeFromLeft (110)); pitch.setBounds (rr.removeFromLeft (rr.getWidth() / 2 - 8)); rr.removeFromLeft (16); rateL.setBounds (rr.removeFromLeft (50)); rate.setBounds (rr); r.removeFromTop (6); }
        { auto rr = r.removeFromTop (24); rr.removeFromLeft (110); keepPitch.setBounds (rr.removeFromLeft (260)); reverse.setBounds (rr); }
        editorTitle = r.removeFromTop (26).withTrimmedTop (7).withHeight (14);
        { auto rr = r.removeFromTop (28); externalB.setBounds (rr.removeFromLeft (220)); rr.removeFromLeft (8); externalB2.setBounds (rr.removeFromLeft (220)); okB.setBounds (rr.removeFromRight (80)); }
    }

    // Open a copy of the used part of the clip in an external editor (RX…).
    // When the editor saves (⌘S) the clip updates automatically.
    void openExternal (int which)
    {
        if (auto wac = dynamic_cast<te::WaveAudioClip*> (clip.get()))
            openInEditor (project, wac, which);
    }

    // safe to call from anywhere (no dialog needs to stay alive while the app is chosen)
    static void openInEditor (Project& project, te::WaveAudioClip::Ptr wac, int which)
    {
        if (wac == nullptr) return;
        auto key = String (which == 0 ? "externalEditor1" : "externalEditor2");
        File app (Settings::get().getValue (key));
        if (! app.exists())
        {
            auto fc = std::make_shared<FileChooser> ("Choose the external audio editor app (iZotope RX, Audition, SpectraLayers...)", File ("/Applications"), "*.app");
            fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                             [&project, wac, fc, key, which] (const FileChooser& c)
                             {
                                 if (c.getResult().exists()) { Settings::get().setValue (key, c.getResult().getFullPathName()); openInEditor (project, wac, which); }
                             });
            return;
        }
        ExternalEditWatcher::open (project, *wac, app);
    }

    //==============================================================================
    struct ExternalEditWatcher : private Timer
    {
        static Array<ExternalEditWatcher*>& all() { static Array<ExternalEditWatcher*> a; return a; }
        static void stopAll() { while (! all().isEmpty()) delete all().getLast(); }
        ~ExternalEditWatcher() override { all().removeFirstMatchingValue (this); }

        static void open (Project& p, te::WaveAudioClip& c, const File& app)
        {
            auto src = c.getSourceFileReference().getFile();
            auto dir = (p.hasFile() ? p.getFile().getParentDirectory() : Settings::userDir()).getChildFile ("Edits");
            dir.createDirectory();
            auto copy = dir.getNonexistentChildFile (src.getFileNameWithoutExtension() + "_edit", ".wav");
            // only the part the clip uses, with 1 s of handle on each side (a 4-minute file
            // for a 3-second fix opens instantly), as 32-bit float so nothing is lost
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (src));
            if (reader == nullptr) return;
            auto rate = reader->sampleRate;
            // (2026-12-26, ui-2) reversed (counted from the file's end), warped, looped or following the tempo (its beats are the whole
            // file's): the whole file is copied and the clip's place in it stays
            const bool whole = c.getIsReversed() || c.getWarpTime() || c.isLooping() || c.getAutoTempo();
            auto speed = Tools::fileRate (c);
            auto usedStart = c.getPosition().getOffset().inSeconds() * speed;
            auto usedLen = c.getPosition().getLength().inSeconds() * speed;
            auto handle = 1.0;
            auto from = jmax (0.0, usedStart - handle);
            auto to = jmin ((double) reader->lengthInSamples / rate, usedStart + usedLen + handle);
            auto s0 = whole ? (int64) 0 : (int64) (from * rate), n = whole ? reader->lengthInSamples : (int64) ((to - from) * rate);
            {
                std::unique_ptr<FileOutputStream> os (copy.createOutputStream());
                if (os == nullptr) return;
                WavAudioFormat wav;
                std::unique_ptr<AudioFormatWriter> wr (wav.createWriterFor (os.get(), rate, reader->numChannels, 32, {}, 0));
                if (wr == nullptr) return;
                (void) os.release();          // (the writer owns the stream now)
                wr->writeFromAudioReader (*reader, s0, n);
            }
            auto newOffset = whole ? c.getPosition().getOffset().inSeconds() : (usedStart - from) / speed;
            c.edit.getUndoManager().beginNewTransaction ("Open in external editor");
            c.getSourceFileReference().setToFile (copy, te::SourceFileReference::PathStyle::alwaysAbsolute, false); c.sourceMediaChanged();
            if (! whole) c.setOffset (te::TimeDuration::fromSeconds (newOffset));
            auto* w = new ExternalEditWatcher (p, c, copy);
            juce::ignoreUnused (w);
           #if JUCE_MAC
            ChildProcess cp; cp.start (StringArray { "open", "-a", app.getFullPathName(), copy.getFullPathName() });
           #else
            app.startAsProcess (copy.getFullPathName().quoted());
           #endif
        }

        // (2026-12-26, tools-62) a project opened again: the clips that play a file of the "Edits" folder follow its saves too (looked at
        // every 3 s; one watcher a file and clip)
        static void resume (Project& p)
        {
            if (p.getEditPtr() == nullptr) return;
            int n = 0;
            for (auto* t : te::getClipTracks (p.getEdit()))
                for (auto* c : t->getClips())
                    if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && n < 100)
                        if (const auto f = w->getSourceFileReference().getFile(); f.getParentDirectory().getFileName() == "Edits" && f.getFileNameWithoutExtension().contains ("_edit") && f.existsAsFile())
                        { (new ExternalEditWatcher (p, *w, f))->startTimer (3000); ++n; }
        }

        ExternalEditWatcher (Project& p, te::WaveAudioClip& c, const File& f) : project (p), clip (&c), file (f)
        {
            lastMod = file.getLastModificationTime();
            all().add (this);
            startTimer (700);
        }

        void timerCallback() override
        {
            if (clip == nullptr || clip->getTrack() == nullptr) { stopTimer(); delete this; return; }
            auto m = file.getLastModificationTime();
            if (m != lastMod)
            {
                lastMod = m;
                // reload: re-point the clip at the (re-written) file
                project.engine.getAudioFileManager().forceFileUpdate (te::AudioFile (project.engine, file));
                clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::alwaysAbsolute, false); clip->sourceMediaChanged();
                clip->changed();
            }
            if (++ticks > 6 * 60 * 60 * 2) { stopTimer(); delete this; }
        }

        Project& project;
        te::WaveAudioClip::Ptr clip;
        File file;
        Time lastMod;
        int ticks = 0;
    };

private:
    Project& project;
    te::Clip::Ptr clip;
    Label nameL { {}, "Name" }, gainL { {}, "Gain" }, pitchL { {}, "Pitch" }, modeL { {}, "Mode" },
          fadeInL { {}, "Fade in" }, fadeOutL { {}, "Fade out" }, rateL { {}, "Rate" };
    TextEditor name;
    Slider gain, pitch, fadeIn, fadeOut, rate;
    ComboBox mode;
    ToggleButton keepPitch { "Preserve pitch when changing rate" }, reverse { "Reverse" };
    UI::FlatButton externalB { String (juce::CharPointer_UTF8 ("Open in external editor 1\xe2\x80\xa6")) }, externalB2 { String (juce::CharPointer_UTF8 ("Open in external editor 2\xe2\x80\xa6")) }, okB { "OK" };

    void ensureStretch (te::AudioClipBase* ac)
    {
        if (ac->getTimeStretchMode() == te::TimeStretcher::disabled)
            ac->setTimeStretchMode (StretchModes::preferredFor (*ac));
    }

    void applyMode (te::AudioClipBase* ac)
    {
        switch (mode.getSelectedId())
        {
            case 1: ac->setTimeStretchMode (te::TimeStretcher::maxSoloist); break;
            case 2: ac->setTimeStretchMode (te::TimeStretcher::signalsmithDefault); break;
            case 3: ac->setTimeStretchMode (te::TimeStretcher::soundtouchBetter); break;
            case 4: ac->setTimeStretchMode (te::TimeStretcher::signalsmithCheaper); break;
            default: ac->setTimeStretchMode (te::TimeStretcher::disabled); break;
        }
        keepPitch.setToggleState (mode.getSelectedId() != 5, dontSendNotification);
    }
};

//==============================================================================
// Tempo Match — the improved "BPM Converter"
class TempoMatch : public Component, private ListBoxModel
{
public:
    struct Row { te::WaveAudioClip::Ptr clip; double bpm = 120; String from; bool sure = true; double bars = 0; };

    TempoMatch (Project& p, Array<te::WaveAudioClip*> clips) : project (p)
    {
        auto& ts = project.getEdit().tempoSequence;
        for (auto* c : clips)
        {
            Row r; r.clip = c;
            detect (r, ts);
            rows.add (r);
        }
        addAndMakeVisible (list); list.setModel (this); list.setRowHeight (34);
        for (auto* b : std::initializer_list<Component*> { &half, &dbl, &apply, &cancel, &stretch, &resample, &setProject, &trimBars })
            addAndMakeVisible (b);
        stretch.setRadioGroupId (1); resample.setRadioGroupId (1); setProject.setRadioGroupId (1);
        stretch.setToggleState (true, dontSendNotification);
        trimBars.setToggleState (true, dontSendNotification);
        half.onClick = [this] { scaleSelected (0.5); };
        dbl.onClick  = [this] { scaleSelected (2.0); };
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] { if (std::exchange (applied, true)) return; doApply(); close(); };
        apply.addShortcut (KeyPress (KeyPress::returnKey));           // (2026-12-26, tools-61: as its label says)
        setSize (760, 420);
    }

    void paint (Graphics& g) override
    {
        Glass::fillBackground (g, *this, P().bg2);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f)));
        auto h = getLocalBounds().reduced (16).removeFromTop (18);
        const char* cols[] = { "CLIP", "SOURCE BPM", "DETECTED FROM", "LENGTH", "\xe2\x86\x92 TARGET", "RATE" };
        int xs[] = { 0, 260, 360, 500, 590, 670 };
        for (int i = 0; i < 6; ++i) g.drawText (String (juce::CharPointer_UTF8 (cols[i])), h.getX() + xs[i], h.getY(), 120, 18, Justification::centredLeft);
        g.drawText (String (juce::CharPointer_UTF8 ("Each clip is detected on its own: filename \xe2\x86\x92 whole-bar length \xe2\x86\x92 guess. \xe2\x9a\xa0 = check it: \xc3\xb7" "2 / \xc3\x97" "2, or double-click to type the tempo.")),
                    16, list.getBottom() + 4, getWidth() - 32, 16, Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        r.removeFromTop (20);
        list.setBounds (r.removeFromTop (34 * jmax (3, jmin (6, rows.size()))));
        r.removeFromTop (28);
        auto row = r.removeFromTop (28);
        half.setBounds (row.removeFromLeft (60)); row.removeFromLeft (6); dbl.setBounds (row.removeFromLeft (60));
        r.removeFromTop (14);
        stretch.setBounds (r.removeFromTop (24));
        resample.setBounds (r.removeFromTop (24));
        setProject.setBounds (r.removeFromTop (24));
        trimBars.setBounds (r.removeFromTop (24));
        auto bottom = r.removeFromBottom (30);
        apply.setBounds (bottom.removeFromRight (96)); bottom.removeFromRight (8);       // (2026-12-26, design-26)
        cancel.setBounds (bottom.removeFromRight (96));
    }

    int getNumRows() override { return rows.size(); }

    void returnKeyPressed (int) override { apply.triggerClick(); }
    // (2026-12-26, tools-67) the tempo typed in: a detected 93 of a 92 loop could not be put right
    void listBoxItemDoubleClicked (int i, const MouseEvent&) override
    {
        if (! isPositiveAndBelow (i, rows.size())) return;
        auto area = list.localAreaToGlobal (list.getRowPosition (i, true).withTrimmedLeft (260).withWidth (80));
        UI::askValue (area, "Source tempo (BPM)", String (rows[i].bpm, 2), "92 = set   +1 / --1 = up / down by 1", [sp = Component::SafePointer<TempoMatch> (this), i] (const String& t)
        {
            if (sp == nullptr || ! isPositiveAndBelow (i, sp->rows.size())) return;
            auto& r = sp->rows.getReference (i);
            if (auto v = UI::parseValueEdit (t, r.bpm, 20.0, 400.0)) { r.bars *= *v / jmax (1.0, r.bpm); r.bpm = *v; r.from = "typed"; r.sure = true; sp->list.repaint(); }
        });
    }

    void paintListBoxItem (int i, Graphics& g, int w, int h, bool sel) override
    {
        auto& r = rows.getReference (i);
        if (sel) { g.setColour (P().accent.withAlpha (0.18f)); g.fillRect (0, 0, w, h); }
        if (! r.sure) { g.setColour (P().yellow.withAlpha (0.08f)); g.fillRect (0, 0, w, h); }
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (r.clip->getName(), 0, 0, 250, h, Justification::centredLeft, true);
        g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (String (r.bpm, 1), 260, 0, 90, h, Justification::centredLeft);
        g.setFont (FontOptions (UI::fs (11.5f)));
        g.setColour (r.sure ? P().green : P().yellow);
        g.fillEllipse (360.0f, h * 0.5f - 4, 8, 8);
        g.setColour (P().text2);
        g.drawText ((r.sure ? String() : String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0 "))) + r.from,      // (2026-12-26, design-7: one ?: made plain bytes of the sign)
 374, 0, 120, h, Justification::centredLeft);
        g.drawText (r.bars > 0 ? String (r.bars, r.bars == std::floor (r.bars) ? 0 : 1) + " bars" : "-", 500, 0, 80, h, Justification::centredLeft);
        auto target = project.getEdit().tempoSequence.getTempoAt (r.clip->getPosition().getStart()).getBpm();
        g.setColour (P().accent2); g.drawText (String (target, 1), 590, 0, 70, h, Justification::centredLeft);
        g.setColour (P().text2); g.drawText (String (target / r.bpm, 3) + "x", 670, 0, 70, h, Justification::centredLeft);
    }

private:
    Project& project;
    bool applied = false;
    Array<Row> rows;
    ListBox list;
    UI::FlatButton half { juce::CharPointer_UTF8 ("\xc3\xb7" "2") }, dbl { juce::CharPointer_UTF8 ("\xc3\x97" "2") }, apply { juce::CharPointer_UTF8 ("Apply \xe2\x86\xb5") }, cancel { "Cancel" };
    ToggleButton stretch { String (juce::CharPointer_UTF8 ("Stretch \xc2\xb7 keep pitch (uses the clip's stretch mode)")) },
                 resample { String (juce::CharPointer_UTF8 ("Resample \xc2\xb7 pitch follows (vinyl style)")) },
                 setProject { "Reverse: set the project tempo from the first clip" },
                 trimBars { "Trim length to whole bars" };

    static void detect (Row& r, const te::TempoSequence& ts)
    {
        auto file = r.clip->getOriginalFile();
        // 1. filename (e.g. Loop_Cm_92.wav, 140bpm)
        auto name = file.getFileNameWithoutExtension().toLowerCase().replace ("bpm", " ").replace ("_", " ").replace ("-", " ");
        for (auto tok : StringArray::fromTokens (name, " ", {}))
        {
            auto v = tok.getDoubleValue();
            if (tok.containsOnly ("0123456789.") && v >= 60 && v <= 200) { r.bpm = v; r.from = "filename"; r.sure = true; }
        }
        // 2. length = whole bars at a sensible tempo
        te::AudioFile af (r.clip->edit.engine, file);
        auto len = af.getLength();
        auto beatsPerBar = (double) ts.getTimeSig (0)->numerator.get() * 4.0 / ts.getTimeSig (0)->denominator.get();
        if (len > 0)
        {
            if (r.from.isEmpty())
            {
                // audio beat detection (onsets + whole-bar length check)
                auto info = Warp::analyse (r.clip->edit.engine, file);
                if (info.bpm > 0 && ! info.oneShot)
                {
                    r.bpm = info.bpm; r.from = "audio";
                    auto bars = len * r.bpm / 60.0 / beatsPerBar;
                    r.sure = std::abs (bars - std::round (bars)) < 0.03;
                    r.bars = bars;
                }
            }
            if (r.from.isEmpty())
            {
                double best = 0; double bestErr = 1e9; double bestBars = 0;
                for (int bars : { 1, 2, 4, 8, 16, 3, 6, 12, 32 })
                {
                    auto bpm = bars * beatsPerBar * 60.0 / len;
                    if (bpm < 70 || bpm > 180) continue;
                    auto err = std::abs (bpm - std::round (bpm));
                    if (err < bestErr) { bestErr = err; best = bpm; bestBars = bars; }
                }
                if (best > 0) { r.bpm = best; r.from = "length"; r.sure = bestErr < 0.05; r.bars = bestBars; }
                else { r.bpm = ts.getTempo (0)->getBpm(); r.from = "guess"; r.sure = false; }
            }
            if (r.bars == 0) r.bars = len * r.bpm / 60.0 / beatsPerBar;
            if (r.from == "filename" && std::abs (r.bars - std::round (r.bars)) < 0.02) r.from = "filename + length";
            else if (r.from == "filename" && std::abs (r.bars - std::round (r.bars)) > 0.06) r.sure = false;        // (tools-67: a number in the name that the length does not bear out)
            // what the clip shows of it (a trimmed loop, a piece of a recording)
            if (const double used = r.clip->getPosition().getLength().inSeconds() * Tools::fileRate (*r.clip); used > 0 && used < len - 0.02) r.bars = used * r.bpm / 60.0 / beatsPerBar;
        }
    }

    void scaleSelected (double f)
    {
        auto i = list.getSelectedRow();
        if (! isPositiveAndBelow (i, rows.size())) i = 0;
        rows.getReference (i).bpm *= f;
        rows.getReference (i).bars *= f;
        list.repaint();
    }

    void doApply()
    {
        auto& edit = project.getEdit();
        edit.getUndoManager().beginNewTransaction ("Tempo Match");     // (2026-11-14, review Q10: its own undo step)
        auto& ts = edit.tempoSequence;
        if (setProject.getToggleState() && ! rows.isEmpty())
        {
            TempoEdit::setBpm (edit, *ts.getTempo (0), rows[0].bpm);   // (review Q1)
            return;
        }
        for (auto& r : rows)
        {
            auto* c = r.clip.get();
            auto target = ts.getTempoAt (c->getPosition().getStart()).getBpm();
            auto ratio = target / r.bpm;
            te::AudioFile af (edit.engine, c->getOriginalFile());
            // (2026-12-26, tools-42) the part of the file the clip plays, not all that is left of the file: a trimmed clip grew over what follows it
            const double speed = Tools::fileRate (*c), srcOff = c->getPosition().getOffset().inSeconds() * speed;
            const double srcLen = jmin (c->getPosition().getLength().inSeconds() * speed, c->isLooping() ? 1.0e9 : jmax (0.01, af.getLength() - srcOff));
            if (c->getAutoTempo()) c->setAutoTempo (false);
            if (resample.getToggleState()) c->setTimeStretchMode (te::TimeStretcher::disabled);
            else if (c->getTimeStretchMode() == te::TimeStretcher::disabled) c->setTimeStretchMode (StretchModes::preferredFor (*c));
            c->setSpeedRatio (ratio);
            c->setOffset (te::TimeDuration::fromSeconds (srcOff / ratio));
            if (resample.getToggleState()) c->setPitchChange (0.0f);      // (without the stretcher the pitch goes with the speed; a pitch change here brought the stretcher back)
            auto newLen = srcLen / ratio;
            if (trimBars.getToggleState())
            {
                auto beats = newLen * target / 60.0;
                auto bpb = (double) ts.getTimeSig (0)->numerator.get() * 4.0 / ts.getTimeSig (0)->denominator.get();
                beats = jmax (bpb, std::round (beats / bpb) * bpb);
                newLen = beats * 60.0 / target;
            }
            c->setLength (te::TimeDuration::fromSeconds (newLen), true);
            // remember the BPM in the project for next time
            c->state.setProperty ("maxSourceBpm", r.bpm, nullptr);
        }
    }

    void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }
};

//==============================================================================
class AboutBox : public Component
{
public:
    AboutBox()
    {
        int size = 0;
        if (auto d = MaxStudioData::getNamedResource ("Logo_png", size))
            logo = ImageFileFormat::loadFrom (d, (size_t) size);
        setSize (640, 470);
    }
    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff060606));          // (the logo picture's own edge colour)
        if (logo.isValid())
            g.drawImageWithin (logo, 0, 0, getWidth(), 420, RectanglePlacement::centred);
        g.setColour (Colour (0xff9e9e9e));
        g.setFont (FontOptions (UI::fs (12.0f)));
        g.drawText ("Version " + String (JUCE_APPLICATION_VERSION_STRING) + String (juce::CharPointer_UTF8 ("  \xc2\xb7  \xc2\xa9 2026 Max Buronov")),
                    getLocalBounds().removeFromBottom (44), Justification::centred);
    }
private:
    Image logo;
};

//==============================================================================
//==============================================================================
// Control surfaces: the FaderPort v2 (own driver, with a MIDI monitor) and the engine's generic ones (MCU etc.)
class ControllersPanel : public Component, private Timer
{
public:
    ControllersPanel (Project& p) : project (p)
    {
        fpOn.setButtonText ("FaderPort v2 (built-in driver)");
        fpOn.setToggleState (FaderPortDriver::enabledSetting(), dontSendNotification);
        fpOn.onClick = [this] { Prefs::S().set ("fp.on", fpOn.getToggleState()); reconnect(); };
        fillJuce (fpIn, true, Settings::get().getValue ("fp.in"));
        fillJuce (fpOut, false, Settings::get().getValue ("fp.out"));
        fpIn.onChange = [this] { Settings::get().setValue ("fp.in", fpIn.getSelectedId() > 1 ? fpIn.getText() : String()); reconnect(); };
        fpOut.onChange = [this] { Settings::get().setValue ("fp.out", fpOut.getSelectedId() > 1 ? fpOut.getText() : String()); reconnect(); };
        reconnectB.onClick = [this] { reconnect(); };
        for (auto* c : std::initializer_list<Component*> { &fpOn, &fpIn, &fpOut, &reconnectB }) addAndMakeVisible (c);
        kkOn.setButtonText ("Komplete Kontrol S MK2 / A / M (built-in)");
        kkOn.setToggleState (KompleteKontrolDriver::enabledSetting(), dontSendNotification);
        kkOn.onClick = [this] { Prefs::S().set ("kk.on", kkOn.getToggleState()); repaint(); };
        kkReconnect.onClick = [] { if (auto* d = KompleteKontrolDriver::current()) d->reconnect(); };
        addAndMakeVisible (kkOn); addAndMakeVisible (kkReconnect);

        auto& ecm = p.engine.getExternalControllerManager();
        for (auto* ctl : ecm.getControllers())
        {
            auto* row = rows.add (new Row());
            row->ctl = ctl;
            row->enabled.setButtonText (ctl->getName());
            row->enabled.setToggleState (ctl->isEnabled(), dontSendNotification);
            row->enabled.onClick = [ctl, r = row] { ctl->setEnabled (r->enabled.getToggleState()); };
            fillPorts (row->in, true, ctl->getMidiInputDevice (0));
            fillPorts (row->out, false, ctl->getBackChannelDevice (0));
            row->in.onChange = [ctl, r = row] { ctl->setMidiInputDevice (0, r->in.getSelectedId() > 1 ? r->in.getText() : String()); };
            row->out.onChange = [ctl, r = row] { ctl->setBackChannelDevice (0, r->out.getSelectedId() > 1 ? r->out.getText() : String()); };
            row->out.setEnabled (ctl->needsMidiBackChannel());
            for (auto* c : std::initializer_list<Component*> { &row->enabled, &row->in, &row->out }) addAndMakeVisible (c);
        }
        startTimerHz (10);
    }

    static constexpr int kkH = 118;     // the Komplete Kontrol block on top
    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        {
            auto* k = KompleteKontrolDriver::current();
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText ("KOMPLETE KONTROL", 16, 8, 220, 18, Justification::centredLeft);
            g.setFont (FontOptions (UI::fs (12.0f)));
            g.setColour (k != nullptr && k->isConnected() ? Colour (0xff00c853) : P().text2);
            g.drawText (k != nullptr ? k->getStatus() : String ("Driver not running"), 16, 60, getWidth() - 32, 18, Justification::centredLeft, true);
            auto msgs = k != nullptr ? k->recentMessages() : StringArray();
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText ("Last from the keyboard: " + (msgs.isEmpty() ? String ("nothing yet") : msgs.joinIntoString ("   ")), 16, 78, getWidth() - 32, 16, Justification::centredLeft, true);
            g.drawFittedText ("Transport, Loop, Metro, Undo / Redo, Quantize, Auto; 4D encoder = tracks / markers / bank; Mixer view = volume and pan of 8 tracks with names and meters; "
                              "on a track with the Komplete Kontrol plug-in the knobs, Light Guide and browser go to that plug-in.", 16, 94, getWidth() - 32, 22, Justification::topLeft, 2);
        }
        g.addTransform (AffineTransform::translation (0.0f, (float) kkH));
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText ("FADERPORT", 16, 8, 220, 18, Justification::centredLeft);
        g.drawText ("MIDI IN", 250, 8, 200, 18, Justification::centredLeft);
        g.drawText ("MIDI OUT (LEDs, motor fader)", 250 + portW() + 10, 8, 220, 18, Justification::centredLeft);
        auto* d = FaderPortDriver::current();
        g.setFont (FontOptions (UI::fs (12.0f)));
        g.setColour (d != nullptr && d->isConnected() ? Colour (0xff58c46a) : P().text2);
        g.drawText (d != nullptr ? d->getStatus() : String ("Driver not running"), 16, 64, getWidth() - 32, 18, Justification::centredLeft, true);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText ("LAST MESSAGES FROM THE FADERPORT (press a button to test)", 16, 88, 420, 16, Justification::centredLeft);
        g.setFont (FontOptions (UI::fs (12.0f)));
        g.setColour (P().text);
        auto msgs = d != nullptr ? d->recentMessages() : StringArray();
        if (msgs.isEmpty()) { g.setColour (P().text3); g.drawText ("nothing yet", 16, 106, 300, 18, Justification::centredLeft); }
        for (int i = 0; i < jmin (4, msgs.size()); ++i) g.drawText (msgs[i], 16 + (i % 2) * 230, 106 + (i / 2) * 18, 220, 18, Justification::centredLeft, true);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawFittedText ("Fader = selected track volume (Master button: master).  Knob = pan; Channel / Zoom / Scroll / Section / Marker change what it does, "
                          "push = reset.  Prev / Next = track (Shift: undo / redo).  Stop when stopped = go to start.  Shift + Marker = add marker.",
                          16, 146, getWidth() - 32, 30, Justification::topLeft, 2);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText ("OTHER CONTROL SURFACES (Mackie MCU and others)", 16, 186, 400, 18, Justification::centredLeft);
    }

    int portW() const { return jlimit (120, 210, (getWidth() - 16 - 224 - 10 - 90 - 10 - 10 - 16) / 2); }
    void resized() override
    {
        kkOn.setBounds (16, 30, 330, 24);
        kkReconnect.setBounds (360, 30, 90, 24);
        // (independent UI test 2026-11-12: Reconnect was cut off at the page's right edge) the two port boxes share what is
        // left of the width
        const int bw = portW();
        fpOn.setBounds (16, kkH + 30, 224, 24);
        fpIn.setBounds (250, kkH + 30, bw, 24);
        fpOut.setBounds (250 + bw + 10, kkH + 30, bw, 24);
        reconnectB.setBounds (250 + 2 * bw + 20, kkH + 30, 90, 24);
        int y = kkH + 208;
        for (auto* r : rows)
        {
            r->enabled.setBounds (16, y, 224, 24);
            r->in.setBounds (250, y, bw, 24);
            r->out.setBounds (250 + bw + 10, y, bw, 24);
            y += 30;
        }
    }

private:
    Project& project;
    struct Row { te::ExternalController* ctl = nullptr; ToggleButton enabled; ComboBox in, out; };
    OwnedArray<Row> rows;
    ToggleButton fpOn;
    ComboBox fpIn, fpOut;
    UI::FlatButton reconnectB { "Reconnect" };
    ToggleButton kkOn;
    UI::FlatButton kkReconnect { "Reconnect" };

    void timerCallback() override { repaint (0, 56, getWidth(), 40); repaint (0, kkH + 60, getWidth(), 70); }

    void reconnect()
    {
        if (auto* d = FaderPortDriver::current()) d->reconnect();
        for (auto* r : rows) r->enabled.setToggleState (r->ctl->isEnabled(), dontSendNotification);
        repaint();
    }

    static void fillJuce (ComboBox& box, bool inputs, const String& current)
    {
        box.addItem ("(automatic: find the FaderPort)", 1);
        int id = 2;
        for (auto& d : inputs ? MidiInput::getAvailableDevices() : MidiOutput::getAvailableDevices())
        {
            box.addItem (d.name, id);
            if (d.name == current) box.setSelectedId (id, dontSendNotification);
            ++id;
        }
        if (box.getSelectedId() == 0) box.setSelectedId (1, dontSendNotification);
    }

    void fillPorts (ComboBox& box, bool inputs, const String& current)
    {
        auto& dm = project.engine.getDeviceManager();
        box.addItem ("(none)", 1);
        int id = 2;
        if (inputs)
        {
            for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
                if (auto d = dm.getMidiInDevice (i)) { box.addItem (d->getName(), id); if (d->getName() == current) box.setSelectedId (id, dontSendNotification); ++id; }
        }
        else
        {
            for (int i = 0; i < dm.getNumMidiOutDevices(); ++i)
                if (auto d = dm.getMidiOutDevice (i)) { box.addItem (d->getName(), id); if (d->getName() == current) box.setSelectedId (id, dontSendNotification); ++id; }
        }
        if (box.getSelectedId() == 0) box.setSelectedId (1, dontSendNotification);
    }
};

// a page of settings: on / off switches and choices, each stored in the settings file right away
class OptionsPage : public Component
{
public:
    struct Opt { String key, label, help; StringArray choices; int defaultValue; };   // no choices = on / off

    OptionsPage (String title, std::vector<Opt> opts) : heading (std::move (title)), options (std::move (opts))
    {
        for (auto& o : options)
        {
            if (o.choices.isEmpty())
            {
                auto* t = toggles.add (new ToggleButton (o.label));
                t->setToggleState (Settings::get().getBoolValue (o.key, o.defaultValue != 0), dontSendNotification);
                t->setTooltip (o.help);
                auto key = o.key;
                t->onClick = [t, key] { Settings::get().setValue (key, t->getToggleState()); Settings::get().saveIfNeeded(); };
                addAndMakeVisible (t);
                boxes.add (nullptr);
            }
            else
            {
                toggles.add (nullptr);
                auto* b = boxes.add (new ComboBox());
                for (int i = 0; i < o.choices.size(); ++i) b->addItem (o.choices[i], i + 1);
                b->setSelectedId (jlimit (0, o.choices.size() - 1, Settings::get().getIntValue (o.key, o.defaultValue)) + 1, dontSendNotification);
                b->setTooltip (o.help);
                auto key = o.key;
                b->onChange = [b, key] { Settings::get().setValue (key, b->getSelectedId() - 1); Settings::get().saveIfNeeded(); };
                addAndMakeVisible (b);
            }
        }
    }
    void paint (Graphics& g) override
    {
        g.fillAll (P().bg2);
        g.setColour (P().text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
        g.drawText (heading, 24, 14, getWidth() - 48, 22, Justification::centredLeft);
        g.setFont (FontOptions (UI::fs (12.5f)));
        int y = 48;
        for (size_t i = 0; i < options.size(); ++i, y += rowH)
        {
            if (! options[i].choices.isEmpty())
            {
                g.setColour (P().text);
                g.drawText (options[i].label, 24, y, 330, 24, Justification::centredLeft, true);
            }
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
            g.drawText (options[i].help, 48, y + 22, getWidth() - 72, 14, Justification::centredLeft, true);
            g.setFont (FontOptions (UI::fs (12.5f)));
        }
    }
    void resized() override
    {
        int y = 48;
        for (int i = 0; i < (int) options.size(); ++i, y += rowH)
        {
            if (auto* t = toggles[i]) t->setBounds (20, y, getWidth() - 40, 24);
            if (auto* b = boxes[i]) b->setBounds (360, y, jmin (300, getWidth() - 384), 24);
        }
    }
private:
    static constexpr int rowH = 44;
    String heading;
    std::vector<Opt> options;
    OwnedArray<ToggleButton> toggles;
    OwnedArray<ComboBox> boxes;
};

class SettingsPanel : public Component
{
public:
    SettingsPanel (Project& p) : project (p)
    {
        addAndMakeVisible (tabs);
        tabs.setTabBarDepth (34);
        tabs.addTab ("General", P().bg2, new OptionsPage ("General", {
            { "returnOnStop", "Return to Start Position on Stop", "On Stop (Space, the Stop button, FaderPort, a keyboard controller) the playhead goes back to where play started", {}, 1 },
            { "clickRecordOnly", "Metronome only while recording", "The click stays silent during playback", {}, 0 },
            { "masterVisible", "Show the master channel (F4)", "Hide it e.g. while its analyser is shown on another device", {}, 1 },
            { "tempoAtBottom", "Tempo / signature lane under the tracks", "Off = above the tracks", {}, 1 },
        }), true);
        tabs.addTab ("Editing", P().bg2, new OptionsPage ("Editing", {
            { "smartTool", "Smart Tool", "The place on a clip decides the job: fades at the top corners, trim at the edges, select in the middle", {}, 1 },
            { "rippleMode", "Ripple edit", "Deleting closes the gap (Option+P cycles)", { "Off", "Per track", "All tracks" }, 0 },
            { "dropMulti", "Several files dropped at once", "The last choice of the Insert Multiple Media Items question", { "Separate tracks", "One after another on a track", "Takes (lanes) on one track" }, 0 },
            { "defaultEqOnNewTracks", "Channel EQ on every new track", "Flat, so it costs nothing to the sound until you use it", {}, 1 },
            { "lowLatencyMs", "Low Latency bypasses plug-ins that delay more than", "The Low Latency button in the control bar", { "1 ms", "3 ms", "5 ms", "10 ms", "20 ms" }, 1 },
        }), true);
        tabs.addTab ("Audio files", P().bg2, new OptionsPage ("Audio files & AI", {
            { "followOnDrop", "Dropped loops follow the project tempo and key", "Loops with a tempo snap to the song; one-shots stay as they are", {}, 1 },
            { "followChordsOnDrop", "...and the chord track, when there is one", "A loop is cut at the chord changes and follows them", {}, 1 },
            { "ai.nameOnDrop", "AI names, icons and colours new tracks from their sound", "Kick, Snare, Vocals, Bass... when an audio file is dropped on empty space", {}, 1 },
        }), true);
        tabs.addTab ("Performance", P().bg2, new OptionsPage ("Performance (applies when the project is reopened)", {
            { "perf.readAhead", "Read stretched / warped audio ahead on a background thread", "A media buffer: less work on the audio thread for time-stretched clips", {}, 1 },
            { "perf.dropBypassed", "Bypassed plug-ins use no CPU at all", "They are taken out of the audio graph (switching bypass rebuilds it, which can click once)", {}, 0 },
            { "animateWindows", "Windows fade in", "Turn off for the snappiest feel", {}, 0 },
        }), true);
        tabs.addTab ("Appearance", P().bg2, new Appearance (p), true);
        tabs.addTab ("Audio", P().bg2, new AudioDeviceSelectorComponent (p.engine.getDeviceManager().deviceManager, 0, 64, 0, 64, true, true, true, false), true);
        tabs.addTab ("Plug-ins", P().bg2, new PluginListComponent (p.engine.getPluginManager().pluginFormatManager,
                                                                   p.engine.getPluginManager().knownPluginList,
                                                                   p.engine.getTemporaryFileManager().getTempFile ("PluginScanDeadMansPedal"),
                                                                   std::addressof (p.engine.getPropertyStorage().getPropertiesFile())), true);
        tabs.addTab ("Backups", P().bg2, new Backups (p), true);
        tabs.addTab ("Controllers", P().bg2, new ControllersPanel (p), true);
        setSize (760, 560);
    }
    void resized() override { tabs.setBounds (getLocalBounds()); }

private:
    Project& project;
    TabbedComponent tabs { TabbedButtonBar::TabsAtTop };
public:
    struct Appearance : public Component
    {
        Appearance (Project&)
        {
            for (auto* b : { &sys, &dark, &logic }) { addAndMakeVisible (b); b->setRadioGroupId (7); }
            auto m = ThemeManager::get().getMode();
            sys.setToggleState (m == ThemeManager::Mode::system, dontSendNotification);
            dark.setToggleState (m == ThemeManager::Mode::dark, dontSendNotification);
            logic.setToggleState (m == ThemeManager::Mode::logic || m == ThemeManager::Mode::aurora, dontSendNotification);
            sys.onClick   = [] { set (ThemeManager::Mode::system); };
            dark.onClick  = [] { set (ThemeManager::Mode::dark); };
            logic.onClick = [] { set (ThemeManager::Mode::logic); };
        }
        static void set (ThemeManager::Mode m)
        {
            ThemeManager::get().setMode (m);
            Settings::get().setValue ("theme2", (int) m);
            Settings::get().saveIfNeeded();
        }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
            g.drawText ("Theme", 24, 18, 200, 20, Justification::centredLeft);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (String (juce::CharPointer_UTF8 ("Match system: macOS Light \xe2\x86\x92 Studio Grey, macOS Dark \xe2\x86\x92 Dark.  Quick toggle: \xe2\x8c\xa5\xe2\x8c\x98T")), 24, 178, 600, 20, Justification::centredLeft);
        }
        void resized() override
        {
            logic.setBounds (24, 48, 400, 26); sys.setBounds (24, 78, 400, 26); dark.setBounds (24, 108, 400, 26);
        }
        ToggleButton sys { "Match system" }, dark { String (juce::CharPointer_UTF8 ("Dark \xc2\xb7 neutral charcoal")) }, logic { String (juce::CharPointer_UTF8 ("Studio Grey \xc2\xb7 light grey, blue accent (default)")) };
    };

    struct Backups : public Component
    {
        Backups (Project& p) : project (p)
        {
            addAndMakeVisible (minutes);
            minutes.setRange (1, 60, 1);
            minutes.setTextValueSuffix (" min");
            minutes.setSliderStyle (Slider::LinearHorizontal);
            minutes.setTextBoxStyle (Slider::TextBoxRight, false, 70, 22);
            minutes.setValue (project.backupMinutes(), dontSendNotification);
            minutes.onValueChange = [this] { project.setBackupMinutes ((int) minutes.getValue()); };
            addAndMakeVisible (openFolder);
            openFolder.onClick = [this] { project.backupDirForProject().revealToUser(); };
        }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
            g.drawText ("Automatic backups", 24, 18, 300, 20, Justification::centredLeft);
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawMultiLineText ("Saved projects: a Backups folder next to the project file.\n"
                                 "Unsaved projects: ~/Music/Max Studio/Unsaved Backups, named Title_dd.mm.yyyy_HH-MM-SS.maxs\n"
                                 "A crash-recovery copy is kept and offered on the next launch.", 24, 120, getWidth() - 48);
        }
        void resized() override { minutes.setBounds (24, 50, 400, 28); openFolder.setBounds (24, 200, 220, 28); }
        Project& project;
        Slider minutes;
        UI::FlatButton openFolder { "Open backups folder" };
    };
};
