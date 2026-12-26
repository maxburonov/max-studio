#pragma once
// The Settings window (Max Studio menu > Settings..., Cmd+,): the pages as icons on top, tabs, compact rows
// (design/settings_v2_general.png, _header.png).
// The settings themselves are described in SettingsCatalogue.h (Prefs::Store, SettingsCore.h).
#include "SettingsCore.h"

namespace PrefsUI
{
    inline Font font (float size, bool bold = false) { return Font (FontOptions (UI::fs (size), bold ? Font::bold : Font::plain)); }

    // on / off: a tick box (the name stands on its right)
    struct Switch : public ToggleButton
    {
        Switch() { setClickingTogglesState (true); }
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (15.0f, 15.0f);
            const bool on = getToggleState();
            g.setColour ((on ? P().accent : P().headerSel).brighter (over && isEnabled() ? 0.10f : 0.0f).withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f));
            g.fillRoundedRectangle (r, 4.0f);
            if (! on)       // (2026-12-26, design-27: an empty box could hardly be seen) the thin frame it has in the other windows
            {
                g.setColour (Colour (0xff707070).withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f)); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
                return;
            }
            Path t; t.startNewSubPath (r.getX() + 3.6f, r.getY() + 7.8f); t.lineTo (r.getX() + 6.3f, r.getY() + 10.5f); t.lineTo (r.getX() + 11.4f, r.getY() + 4.6f);
            g.setColour (Colours::white.withAlpha (isEnabled() ? 1.0f : 0.5f)); g.strokePath (t, PathStrokeType (1.9f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    };

    // 2-4 choices side by side
    struct Segmented : public Component
    {
        std::function<void (int)> onChange;
        Segmented (const StringArray& c) : choices (c) { setRepaintsOnMouseActivity (true); }
        void setIndex (int i) { if (i != index) { index = i; repaint(); } }
        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (P().bg4.interpolatedWith (P().bg2, 0.3f)); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (P().line2); g.drawRoundedRectangle (UI::crisp (r, 1.0f), 7.0f, 1.0f);
            const float w = r.getWidth() / (float) jmax (1, choices.size());
            for (int i = 0; i < choices.size(); ++i)
            {
                auto cell = Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced (2.0f);
                if (i == index) { g.setColour (P().neutralOn); g.fillRoundedRectangle (cell, 5.5f); }       // (2026-12-26, design-16)
                g.setColour (i == index ? P().onNeutral() : P().text.withAlpha (isEnabled() ? 0.9f : 0.4f));
                g.setFont (font (12.0f, i == index));
                g.drawFittedText (choices[i], cell.toNearestInt().reduced (4, 0), Justification::centred, 1, 0.8f);
            }
        }
        void mouseDown (const MouseEvent& e) override
        {
            if (! isEnabled()) return;
            auto i = jlimit (0, choices.size() - 1, (int) (e.position.x / (getWidth() / (float) jmax (1, choices.size()))));
            setIndex (i);
            if (onChange) onChange (i);
        }
        StringArray choices;
        int index = 0;
    };

    // the little round "reset to default" button
    struct ResetDot : public Button
    {
        ResetDot() : Button ("reset") { setTooltip ("Back to the default"); }
        void paintButton (Graphics& g, bool over, bool) override
        {
            const float cy = (float) getHeight() * 0.5f;
            g.setColour (P().text); g.fillEllipse (4.0f, cy - 3.0f, 6.0f, 6.0f);
            Path p = Drawable::parseSVGPath ("M3 5.5h5.5a3 3 0 0 1 0 6H5M5.5 3L3 5.5 5.5 8");
            g.setColour (over ? P().text : P().text2);
            g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation (15.0f, cy - 7.5f));
        }
    };

    //==============================================================================
    // (user 2026-12-22 13:29 / 14:13, design/settings_v2_general.png, _header.png) the pages as a row of icons on top, the
    // parts of a page as tabs under them, and compact form rows: the name on the left of the middle, the control on its
    // right. The explanation of the row under the mouse is in the bottom line, so the page itself stays quiet.
    inline String shortName (const String& s)
    {
        if (s == "Playback & Playhead") return "Playback";
        if (s == "Audio & Performance") return "Audio";
        if (s == "MIDI & Controllers") return "MIDI";
        if (s == "Files & Render") return "Files";
        if (s == "Keyboard Shortcuts") return "Shortcuts";
        return s;
    }

    // (2026-12-26, design-32) as it is written on the screen (the names inside stay: settings remember them)
    inline String spelled (const String& s) { return s.replace ("Plugin", "Plug-in").replace ("plugin", "plug-in"); }

    // the tabs of a page and the groups on each (a page with one tab shows none)
    struct Tab { String name; StringArray groups; };
    inline const std::vector<Tab>& tabsOf (const String& page)
    {
        static const std::map<String, std::vector<Tab>> m {
            { "General", { { "Project", { "Startup", "Saving", "While you work" } }, { "New projects", { "New projects" } }, { "Backups", { "Backups" } } } },
            { "Recording", { { "Recording", { "Metronome", "Count-in", "Recording files", "Low Latency" } } } },
            { "Playback & Playhead", { { "Playback", { "Play starts from", "Stop", "Playhead" } } } },
            { "Editing", { { "Tools and grid", { "Tools", "Grid", "Navigation", "Undo" } }, { "Clips and tracks", { "Clips", "Tracks", "Automation", "Auto FX" } },
                           { "MIDI", { "Piano roll", "Audio to MIDI" } } } },
            { "Mixing", { { "Tracks", { "New tracks", "Panning", "Sends" } }, { "Meters", { "Meters", "Loudness" } } } },
            { "Audio & Performance", { { "Device", { "Device", "Latency" } }, { "Engine", { "Engine", "Stem Splitter" } } } },
            { "MIDI & Controllers", { { "Control surfaces", { "Control surfaces" } }, { "MIDI inputs", { "MIDI inputs" } } } },
            { "Plugins", { { "New plug-ins", { "New plug-ins", "Intel plugins" } }, { "Installed", { "Plugin list" } }, { "Windows", { "Plugin windows", "Quick FX" } } } },
            { "Files & Render", { { "Render", { "Render" } }, { "Bounce and stretch", { "Bounce in Place", "Time stretch" } }, { "Import", { "Dropping files", "Library" } } } },
            { "Appearance", { { "Theme", { "Theme", "Text", "Display" } }, { "Track headers", { "Track Header" } }, { "Colours and grid", { "Track colours", "Waveforms", "Grid lines" } },
                              { "Windows", { "Windows", "Plugin windows" } } } },
            { "Max AI", { { "Assistant", { "Brain", "Knowledge" } }, { "Account", { "Sign in", "API key" } } } },
            { "Advanced", { { "System", { "Drawing", "AI", "Storage", "Diagnostics" } }, { "Settings file", { "Settings file" } } } } };
        static const std::vector<Tab> one { { "All", {} } };
        auto it = m.find (page);
        return it != m.end() ? it->second : one;
    }

    // one line icon per page, all in one colour (drawn in a 22 x 22 box)
    inline void drawPageIcon (Graphics& g, Rectangle<float> box, const String& page, Colour col)
    {
        static const std::map<String, const char*> lines {
            { "General", "M11 2.5v3M11 16.5v3M2.5 11h3M16.5 11h3M5 5l2.1 2.1M14.9 14.9L17 17M17 5l-2.1 2.1M7.1 14.9L5 17" },
            { "Playback", "M6 4l11 7-11 7z" }, { "Editing", "M7.5 14L15 3M14.5 14L7 3" }, { "Mixing", "M5 3v9M5 16v3M11 3v3M11 10v9M17 3v10M17 17v2" },
            { "Audio", "M3 9v4M7 6v10M11 3v16M15 7v8M19 9.5v3" }, { "MIDI", "M8 5v7M14 5v7M8 12v5M14 12v5" },
            { "Plugins", "M8 3v5M14 3v5M5.5 8h11v3a5.5 5.5 0 0 1 -11 0zM11 16.5V20" }, { "Files", "M3 6h6l2 2.5h8V18H3z" },
            { "Shortcuts", "M6 9h.2M10 9h.2M14 9h.2M7 13h8" }, { "Max AI", "M3 16V7l4.5 6L12 5l3 11 4-9" }, { "Advanced", "M7.5 6L3 11l4.5 5M14.5 6L19 11l-4.5 5" } };
        const auto s = shortName (page);
        Path p, fill;
        if (auto it = lines.find (s); it != lines.end()) p = Drawable::parseSVGPath (it->second);
        auto ring = [&] (float cx, float cy, float r) { p.addEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r); };
        if (s == "General") ring (11, 11, 3);
        if (s == "Recording") { ring (11, 11, 8); fill.addEllipse (7.5f, 7.5f, 7.0f, 7.0f); }
        if (s == "Editing") { ring (6, 16, 2.5f); ring (16, 16, 2.5f); }
        if (s == "Mixing") { ring (5, 14, 2); ring (11, 8, 2); ring (17, 15, 2); }
        if (s == "MIDI") p.addRoundedRectangle (2.5f, 5.0f, 17.0f, 12.0f, 2.0f);
        if (s == "Shortcuts") p.addRoundedRectangle (2.5f, 5.5f, 17.0f, 11.0f, 2.0f);
        if (s == "Appearance") { ring (11, 11, 8); fill.addPieSegment (3.0f, 3.0f, 16.0f, 16.0f, 0.0f, MathConstants<float>::pi, 0.0f); }
        const auto t = AffineTransform::scale (box.getWidth() / 22.0f).translated (box.getX(), box.getY());
        g.setColour (col);
        g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded), t);
        g.fillPath (fill, t);
    }

    //==============================================================================
    // a number: click the arrows or roll the wheel to step, drag up / down, click the value to type it
    class NumberField : public Component
    {
    public:
        std::function<void (double)> onChange;
        NumberField (double mn, double mx, double st, String u) : lo (mn), hi (mx), step (st > 0 ? st : 1.0), unit (std::move (u))
        {
            addAndMakeVisible (label);
            label.setEditable (true, true, false);
            label.setFont (font (12.5f));
            label.onEditorShow = [this] { if (auto* ed = label.getCurrentTextEditor()) { ed->setText (number(), false); ed->selectAll(); } };
            label.onTextChange = [this] { if (label.getText().containsAnyOf ("0123456789")) take (label.getText().replaceCharacter (',', '.').getDoubleValue()); show(); };
        }
        void setValue (double v) { value = v; show(); }
        void paint (Graphics& g) override
        {
            g.setColour (P().bg3.brighter (isMouseOver (true) && isEnabled() ? 0.06f : 0.0f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
            const float cx = (float) getWidth() - 12.0f, cy = (float) getHeight() * 0.5f;
            Path p; p.startNewSubPath (cx - 3, cy - 2.5f); p.lineTo (cx, cy - 5.5f); p.lineTo (cx + 3, cy - 2.5f);
            p.startNewSubPath (cx - 3, cy + 2.5f); p.lineTo (cx, cy + 5.5f); p.lineTo (cx + 3, cy + 2.5f);
            g.setColour (P().text2.withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f)); g.strokePath (p, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        void resized() override { label.setBorderSize ({ 0, 8, 0, 0 }); label.setBounds (getLocalBounds().withTrimmedRight (22)); }      // (2026-12-26, design-27: every field's text 8 px inside)
        void enablementChanged() override { label.setAlpha (isEnabled() ? 1.0f : 0.4f); }
        void mouseEnter (const MouseEvent&) override { repaint(); }
        void mouseExit (const MouseEvent&) override { repaint(); }
        void mouseDown (const MouseEvent& e) override { from = value; if (isEnabled() && e.x > getWidth() - 24) { take (value + (e.y < getHeight() / 2 ? step : -step)); from = value; } }
        void mouseDrag (const MouseEvent& e) override { if (isEnabled() && std::abs (e.getDistanceFromDragStartY()) > 3) take (from - step * std::round (e.getDistanceFromDragStartY() / 4.0)); }
    private:
        double lo, hi, step, value = 0, from = 0;
        String unit;
        Label label;
        String number() const { return step >= 1.0 ? String (roundToInt (value)) : String (value, step >= 0.1 ? 1 : 2); }
        void show() { label.setText (number() + (unit.isNotEmpty() ? " " + unit : String()), dontSendNotification); }
        void take (double v)
        {
            v = jlimit (lo, hi, lo + step * std::round ((v - lo) / step));
            if (std::abs (v - value) < 1.0e-9) return;
            value = v; show(); if (onChange) onChange (v);
        }
    };

    //==============================================================================
    // one setting
    class Row : public Component
    {
    public:
        std::function<void (const String&)> onHover;
        Row (const Prefs::Def& d) : def (d)
        {
            switch (def.type)
            {
                case Prefs::Type::toggle:
                {
                    auto* s = new Switch();
                    s->onClick = [this, s] { setValue (s->getToggleState()); };
                    control.reset (s);
                    break;
                }
                case Prefs::Type::choice:
                {
                    auto* b = new ComboBox();
                    b->getProperties().set ("field", true);          // (design-27: the look and feel gives it the same text place and size)
                    b->addItemList (def.choices, 1);
                    b->onChange = [this, b] { setValue (b->getSelectedId() - 1); };
                    control.reset (b);
                    break;
                }
                case Prefs::Type::number:
                {
                    auto* n = new NumberField (def.min, def.max, def.step, def.unit);
                    n->onChange = [this] (double v) { setValue (v); };
                    control.reset (n);
                    break;
                }
                case Prefs::Type::text:
                {
                    auto* t = new TextEditor();
                    t->setFont (font (12.5f));
                    if (def.secret) t->setPasswordCharacter ((juce_wchar) 0x2022);
                    t->onReturnKey = [this, t] { setValue (t->getText()); };
                    t->onFocusLost = [this, t] { if (t->getText() != Prefs::S().getString (def.key)) setValue (t->getText()); };
                    control.reset (t);
                    break;
                }
                case Prefs::Type::folder:
                {
                    auto* b = new TextButton();
                    b->onClick = [this]
                    {
                        chooser = std::make_unique<FileChooser> ("Choose a folder", File (Prefs::S().getString (def.key)));
                        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                                              [sp = SafePointer<Row> (this)] (const FileChooser& fc)
                                              {
                                                  if (sp != nullptr && fc.getResult().isDirectory()) sp->setValue (fc.getResult().getFullPathName());
                                              });
                    };
                    control.reset (b);
                    break;
                }
                case Prefs::Type::action:
                {
                    auto* b = new TextButton (def.buttonText.isNotEmpty() ? def.buttonText : def.label);
                    b->onClick = [this] { if (def.run) def.run(); };
                    control.reset (b);
                    break;
                }
                case Prefs::Type::embed:
                    if (def.make) control = def.make();
                    break;
                case Prefs::Type::colour: break;
            }
            if (auto* field = dynamic_cast<TextEditor*> (control.get())) UI::styleField (*field);        // (2026-12-26, design-27)
            if (control != nullptr) addAndMakeVisible (*control);
            if (def.type != Prefs::Type::action && def.type != Prefs::Type::embed)
            {
                addChildComponent (reset);
                reset.onClick = [this] { Prefs::S().reset (def.key); };
            }
            if (hasScopeButton()) { addAndMakeVisible (scopeB); scopeB.onClick = [this] { scopeMenu(); }; }
            if (def.type != Prefs::Type::embed) addMouseListener (this, true);       // (also over the control: its explanation)
            refresh();
        }
        ~Row() override { if (def.type != Prefs::Type::embed) removeMouseListener (this); }

        static int middle (int width) { return jmax (200, (int) (width * 0.40f)); }
        int preferredHeight (int) const
        {
            if (def.type == Prefs::Type::embed) return def.height + 30;
            return 31 + (noteText().isNotEmpty() ? 17 : 0);
        }
        bool inGrid = false;                         // in the track header's three columns: only the box and its name

        void refresh()
        {
            auto& st = Prefs::S();
            auto v = st.get (def.key);
            if (auto* s = dynamic_cast<Switch*> (control.get())) s->setToggleState ((bool) v, dontSendNotification);
            else if (auto* cb = dynamic_cast<ComboBox*> (control.get())) cb->setSelectedId ((int) v + 1, dontSendNotification);
            else if (auto* n = dynamic_cast<NumberField*> (control.get())) n->setValue ((double) v);
            else if (auto* te = dynamic_cast<TextEditor*> (control.get())) { if (! te->hasKeyboardFocus (true)) te->setText (v.toString(), false); }
            else if (def.type == Prefs::Type::folder)
                if (auto* b = dynamic_cast<TextButton*> (control.get()))
                    b->setButtonText (v.toString().isEmpty() ? String (juce::CharPointer_UTF8 ("Choose\xe2\x80\xa6")) : File (v.toString()).getFileName());

            const auto why = def.unavailable ? def.unavailable() : String();
            if (control != nullptr && def.type != Prefs::Type::embed) control->setEnabled (why.isEmpty());
            reset.setVisible (! st.isDefault (def.key) && ! inGrid);
            scopeB.setButtonText (st.hasProjectValue (def.key) ? "Project" : "Global");
            repaint();
        }

        void paint (Graphics& g) override
        {
            const int mid = middle (getWidth());
            const bool on = control == nullptr || control->isEnabled();
            g.setFont (font (12.5f));
            if (inGrid)
            {
                g.setColour (P().text); g.drawText (def.label.upToLastOccurrenceOf (" button", false, false).isNotEmpty() ? def.label.upToLastOccurrenceOf (" button", false, false) : def.label,
                                                    getLocalBounds().withTrimmedLeft (24), Justification::centredLeft, true);
                return;
            }
            if (def.type == Prefs::Type::embed)
            {
                g.setColour (P().text2); g.drawText (def.label, 22, 0, getWidth() - 44, 26, Justification::centredLeft, true);
                return;
            }
            if (def.type == Prefs::Type::toggle)
            {
                g.setColour (P().text.withMultipliedAlpha (on ? 1.0f : 0.45f));
                g.drawText (def.label, mid + 24, 0, jmax (40, rightOf - mid - 24), 31, Justification::centredLeft, true);
            }
            else
            {
                // (names as bright as the values, as measured beside the other app: grey names made the page look empty)
                g.setColour (P().text.withMultipliedAlpha (on ? 1.0f : 0.45f));
                g.drawFittedText (def.label + ":", 12, 0, mid - 22, 31, Justification::centredRight, 1, 0.8f);
            }
            if (def.restart) { g.setColour (P().text3); g.setFont (font (11.0f)); g.drawText ("after a restart", rightOf + (reset.isVisible() ? 38 : 8), 0, 90, 31, Justification::centredLeft); }
            if (auto w = noteText(); w.isNotEmpty())
            {
                const bool plain = w.startsWith ("i:");
                g.setColour (plain ? P().text3 : Colour (0xffff5a3c)); g.setFont (font (11.0f));
                g.drawText (plain ? w.substring (2).trimStart() : String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0 ")) + w,
                            Rectangle<int> (mid, 30, getWidth() - mid - 16, 15), Justification::centredLeft, true);
            }
        }

        void resized() override
        {
            if (inGrid) { if (control != nullptr) control->setBounds (0, 4, 18, 20); return; }
            if (def.type == Prefs::Type::embed) { if (control != nullptr) control->setBounds (getLocalBounds().reduced (22, 0).withTrimmedTop (28).withTrimmedBottom (2)); return; }
            const int mid = middle (getWidth()), room = getWidth() - mid - 16;
            int w = 200;
            switch (def.type)
            {
                case Prefs::Type::toggle: w = 24 + GlyphArrangement::getStringWidthInt (font (12.5f), def.label) + 4; break;
                case Prefs::Type::choice: { int t = 0; for (auto& c : def.choices) t = jmax (t, GlyphArrangement::getStringWidthInt (font (12.5f), c)); w = t + 46 <= 226 ? 226 : 312; break; }           // (two widths only: the right edges stand in line)
                case Prefs::Type::number: w = 112; break;
                case Prefs::Type::text:   w = 312; break;
                case Prefs::Type::folder: w = 226; break;
                default: w = jmax (108, GlyphArrangement::getStringWidthInt (font (12.5f), def.buttonText) + 34); break;
            }
            const int after = 36 + (hasScopeButton() ? 62 : 0);
            w = jmin (w, jmax (80, room - after));
            rightOf = mid + w;
            if (control != nullptr) control->setBounds (def.type == Prefs::Type::toggle ? Rectangle<int> (mid, 5, 18, 20) : Rectangle<int> (mid, 4, w, 24));
            reset.setBounds (rightOf + 6, 5, 32, 20);
            if (hasScopeButton()) scopeB.setBounds (rightOf + 40, 6, 56, 19);
        }
        void mouseEnter (const MouseEvent&) override { if (onHover) onHover (helpText()); }
        // a click on the name of a box ticks it too
        void mouseUp (const MouseEvent& e) override
        {
            if (e.eventComponent != this || ! e.mouseWasClicked()) return;
            if (auto* s = dynamic_cast<Switch*> (control.get()); s != nullptr && s->isEnabled() && e.x > s->getX() && (inGrid || e.x < rightOf)) s->triggerClick();
        }

        const Prefs::Def& def;

    private:
        std::unique_ptr<Component> control;
        ResetDot reset;
        TextButton scopeB;
        std::unique_ptr<FileChooser> chooser;
        int rightOf = 0;

        // the explanation, and where else the setting is in the app ("Also: View > Follow Playhead (F)")
        String helpText() const { return def.inPlace.isEmpty() ? def.help : def.help + (def.help.isNotEmpty() ? ".  " : "") + "Also: " + def.inPlace; }
        // why it cannot be changed here, or a warning about the value now ("i:" = plain information)
        String noteText() const
        {
            if (const auto why = def.unavailable ? def.unavailable() : String(); why.isNotEmpty()) return "i:" + why;
            return def.warning ? def.warning (Prefs::S().get (def.key)) : String();
        }
        void setValue (const var& v) { Prefs::S().set (def.key, v, Prefs::S().hasProjectValue (def.key)); }
        bool hasScopeButton() const { return def.scope == Prefs::Scope::project && ! Prefs::Store::onlyInProject (def.key); }
        void scopeMenu()
        {
            auto& st = Prefs::S();
            PopupMenu m;
            m.addSectionHeader ("Where this setting applies");
            m.addItem ("Global (every project that has no own value)", true, ! st.hasProjectValue (def.key), [this] { Prefs::S().clearProjectValue (def.key); });
            m.addItem ("This project only (saved with the project)", st.hasProject(), st.hasProjectValue (def.key),
                       [this] { Prefs::S().set (def.key, Prefs::S().get (def.key), true); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&scopeB));
        }
    };

    //==============================================================================
    // a track header as the boxes under it make it
    inline void paintHeaderPreview (Graphics& g, Rectangle<float> r)
    {
        auto& c = P();
        const auto col = TrackPalette::instrument();
        g.setColour (c.lane); g.fillRoundedRectangle (r, 8.0f);
        auto head = r.removeFromLeft (r.getWidth() * 0.55f);
        g.setColour (c.header); g.fillRoundedRectangle (head, 8.0f);
        g.setColour (col); g.fillRect (head.getX(), head.getY(), Prefs::flag ("th.colourBar") ? 20.0f : 4.0f, head.getHeight());
        g.setFont (font (11.0f));
        if (Prefs::flag ("th.numbers")) { g.setColour (Prefs::flag ("th.colourBar") ? Colours::white : c.text2); g.drawText ("5", Rectangle<float> (head.getX(), head.getY(), 22.0f, head.getHeight()), Justification::centred); }
        float x = head.getX() + 30.0f;
        if (Prefs::flag ("th.icons"))
        {
            TrackIcons::draw (g, "keys", { x, head.getCentreY() - 15.0f, 30.0f, 30.0f }, col);
            x += 5.0f;
            x += 34.0f;
        }
        g.setColour (c.text); g.setFont (font (12.5f, true)); g.drawText ("E-Piano", Rectangle<float> (x, head.getY() + 10.0f, 120.0f, 16.0f), Justification::centredLeft);
        if (Prefs::flag ("th.instrument")) { g.setColour (c.text3); g.setFont (font (10.5f)); g.drawText ("Synth", head.withTrimmedRight (12.0f).withTrimmedTop (10.0f).withHeight (16.0f), Justification::centredRight); }
        const float y = head.getY() + 34.0f;
        g.setFont (font (10.5f, true));
        auto group = [&] (std::initializer_list<std::pair<const char*, const char*>> bs)
        {
            int n = 0; for (auto& b : bs) if (Prefs::flag (b.first)) ++n;
            if (n == 0) return;
            g.setColour (Colour (0xff353535)); g.fillRoundedRectangle (x, y, 22.0f * (float) n, 20.0f, 5.0f);
            g.setColour (c.text);
            for (auto& b : bs) if (Prefs::flag (b.first)) { g.drawText (String (CharPointer_UTF8 (b.second)), Rectangle<float> (x, y, 22.0f, 20.0f), Justification::centred); x += 22.0f; }
            x += 6.0f;
        };
        group ({ { "th.onoff", "\xe2\x8f\xbb" } }); group ({ { "th.mute", "M" }, { "th.solo", "S" }, { "th.phase", "\xc3\x98" } });
        group ({ { "th.freeze", "\xe2\x9d\x84" } }); group ({ { "th.record", "R" }, { "th.input", "I" }, { "th.automation", "A" } });
        float right = head.getRight() - 12.0f;
        if (Prefs::flag ("th.pan")) { g.setColour (c.text2); g.drawEllipse (right - 16.0f, y + 2.0f, 16.0f, 16.0f, 1.5f); g.fillRect (right - 8.7f, y + 3.0f, 1.5f, 6.0f); right -= 24.0f; }
        if (Prefs::flag ("th.volume") && right - x > 30.0f) { g.setColour (c.bg0); g.fillRoundedRectangle (x, y + 3.0f, right - x, 14.0f, 7.0f); g.setColour (Colour (0xffc4c4c4)); g.fillEllipse (x + (right - x) * 0.7f, y + 4.0f, 12.0f, 12.0f); }
        auto clip = r.reduced (6.0f, 4.0f).withTrimmedRight (r.getWidth() * 0.2f);
        g.setColour (col); g.fillRoundedRectangle (clip, 5.0f);
        g.setColour (Colours::white); g.setFont (font (10.0f, true)); g.drawText ("Chords", clip.reduced (6.0f, 2.0f), Justification::topLeft);
        g.setColour (Colour (0xffa3f7aa));
        for (int i = 0; i < 4; ++i) for (int k = 0; k < 2; ++k) g.fillRect (clip.getX() + 8.0f + clip.getWidth() * 0.23f * (float) i, clip.getY() + 24.0f + 14.0f * (float) k + 5.0f * (float) (i % 3), clip.getWidth() * 0.18f, 2.5f);
    }

    // the rows of one group under its name
    class Card : public Component
    {
    public:
        Card (String title, String group) : heading (std::move (title)), groupName (std::move (group)) {}
        OwnedArray<Row> rows;
        String heading, groupName;
        bool grid() const { return heading == "Track Header"; }
        bool embedOnly() const { return rows.size() == 1 && rows[0]->def.type == Prefs::Type::embed; }
        int layout (int width)
        {
            int y = 36;
            if (grid())
            {
                y += 86;
                const int colW = jmin (200, (width - 80) / 3), x0 = (width - colW * 3) / 2;
                for (int i = 0; i < rows.size(); ++i) { rows[i]->inGrid = true; rows[i]->setBounds (x0 + (i % 3) * colW, y + (i / 3) * 28, colW, 28); rows[i]->resized(); }
                y += ((rows.size() + 2) / 3) * 28;
            }
            else for (auto* r : rows) { auto h = r->preferredHeight (width); r->setBounds (0, y, width, h); y += h; }
            setSize (width, y + 12);
            return getHeight();
        }
        void paint (Graphics& g) override
        {
            g.setColour (P().text); g.setFont (font (12.5f, true));
            g.drawText (spelled (heading), 22, 10, getWidth() - 44, 22, Justification::centredLeft);
            if (grid()) paintHeaderPreview (g, Rectangle<float> ((float) getWidth() * 0.5f - 310.0f, 38.0f, 620.0f, 70.0f).getIntersection (getLocalBounds().toFloat().reduced (30.0f, 0.0f)));
            if (! last) { g.setColour (P().bg3); g.fillRect (22, getHeight() - 1, getWidth() - 44, 1); }
        }
        bool last = false;
    };

    //==============================================================================
    class SettingsWindow : public Component, private ChangeListener, private TextEditor::Listener
    {
    public:
        // (2026-12-26, app-8-3) opens ready to type: a typed word ran as shortcuts on the song
        void parentHierarchyChanged() override { if (isShowing()) MessageManager::callAsync ([sp = SafePointer<SettingsWindow> (this)] { if (sp != nullptr && sp->isShowing()) sp->search.grabKeyboardFocus(); }); }
        SettingsWindow()
        {
            addAndMakeVisible (search);
            search.setTextToShowWhenEmpty ("Search all settings", P().text3);
            search.setFont (font (12.5f));
            search.setIndents (24, 0);
            search.setJustification (Justification::centredLeft);
            search.setColour (TextEditor::backgroundColourId, Colour (0x00000000));
            search.addListener (this);
            search.setWantsKeyboardFocus (true);
            sections = Prefs::S().sections();
            current = Settings::get().getValue ("prefsWin.section", sections[0]);
            // pages that were renamed or folded into others (2026-11-09)
            static const std::map<String, String> renamed { { "Playback", "Playback & Playhead" }, { "Audio", "Audio & Performance" },
                { "Audio files", "Files & Render" }, { "Controllers", "MIDI & Controllers" }, { "Backups", "General" }, { "Performance", "Audio & Performance" } };
            if (auto it = renamed.find (current); it != renamed.end()) current = it->second;
            if (! sections.contains (current)) current = sections[0];
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (resetB);
            resetB.onClick = [this] { resetPage(); };
            Prefs::S().addChangeListener (this);
            setWantsKeyboardFocus (true);
            lastHidden = Prefs::S().getBool ("prefs.showHidden");
            setSize (jlimit (900, 1400, Settings::get().getIntValue ("prefsWin.w4", 900)), 560);
            build();
        }
        ~SettingsWindow() override { Prefs::S().removeChangeListener (this); }

        void paint (Graphics& g) override
        {
            auto& c = P();
            g.fillAll (Colour (0xff1b1b1b));
            g.setColour (Colour (0xff232323)); g.fillRect (0, 0, getWidth(), catH);
            // the page stands on a panel of its own; the tabs sit on its upper edge
            {
                auto p = UI::crisp (panelArea().toFloat(), 1.0f);
                g.setColour (Colour (0xff232323)); g.fillRoundedRectangle (p, 6.0f);
                g.setColour (Colour (0xff3a3a3a)); g.drawRoundedRectangle (p, 6.0f, 1.0f);
            }
            g.setColour (c.bg0); g.fillRect (0, catH - 1, getWidth(), 1);
            for (int i = 0; i < sections.size(); ++i)
            {
                auto r = catRect (i);
                const bool sel = sections[i] == current && search.isEmpty();
                if (sel || i == hover) { g.setColour (sel ? Colour (0xff3c3c3c) : c.bg3); g.fillRoundedRectangle (r.toFloat(), 7.0f); }
                const auto ink = sel ? Colours::white : i == hover ? c.text : c.text2;
                drawPageIcon (g, Rectangle<float> (22.0f, 22.0f).withCentre ({ (float) r.getCentreX(), (float) r.getY() + 20.0f }), sections[i], ink);
                g.setColour (ink); g.setFont (font (11.0f));
                g.drawFittedText (spelled (shortName (sections[i])), r.withTrimmedTop (36).withHeight (16), Justification::centred, 1, 0.8f);
                // a problem on the page (a missing device, crashed plugins): a red mark at the icon
                if (const auto problem = Prefs::ctx().problems ? Prefs::ctx().problems (sections[i]) : String(); problem.isNotEmpty())
                { g.setColour (c.red); g.fillEllipse ((float) r.getCentreX() + 10.0f, (float) r.getY() + 7.0f, 7.0f, 7.0f); }
            }
            // the tabs
            tabRects.clear();
            if (auto& t = tabsOf (current); search.isEmpty() && t.size() > 1)
            {
                g.setFont (font (12.0f, true));
                int total = 4; std::vector<int> ws;
                for (auto& x : t) { ws.push_back (GlyphArrangement::getStringWidthInt (font (12.0f, true), x.name) + 32); total += ws.back(); }
                int x = jmax (12, (getWidth() - total) / 2);
                g.setColour (Colour (0xff303030)); g.fillRoundedRectangle ((float) x, (float) catH + 11.0f, (float) total, 26.0f, 7.0f);
                x += 2;
                for (size_t i = 0; i < t.size(); ++i)
                {
                    Rectangle<int> r (x, catH + 13, ws[i], 22);
                    tabRects.push_back (r);
                    const bool sel = (int) i == tab;
                    if (sel) { g.setColour (Colour (0xff595959)); g.fillRoundedRectangle (r.toFloat(), 5.5f); }
                    g.setColour (sel ? Colours::white : c.text); g.drawText (t[i].name, r, Justification::centred);
                    x += ws[i];
                }
            }
            // the bottom line: what the setting under the mouse does
            auto foot = getLocalBounds().removeFromBottom (footH);
            g.setColour (c.text2); g.setFont (font (12.0f));
            g.drawFittedText (help.isNotEmpty() ? help : String ("Changes apply at once, unless \"after a restart\" is beside them. A dot marks what differs from the default; the arrow puts it back."),
                              foot.withTrimmedLeft (20).withTrimmedRight (376), Justification::centredLeft, 2, 0.85f);
            // a lens in the search field
            { const auto sr = search.getBounds().toFloat(); const float lx = sr.getX() + 12.0f, ly = sr.getCentreY() - 1.0f;
              g.setColour (c.text3); g.drawEllipse (lx - 4.0f, ly - 4.0f, 8.0f, 8.0f, 1.4f); g.drawLine (lx + 3.0f, ly + 3.0f, lx + 6.5f, ly + 6.5f, 1.5f); }
            if (! search.isEmpty() && cards.isEmpty())
            {
                g.setColour (c.text3); g.setFont (font (13.0f));
                g.drawText ("No setting matches \"" + search.getText() + "\"", panelArea().withHeight (140), Justification::centred);
            }
        }

        void resized() override
        {
            resetB.setBounds (getWidth() - 140, getHeight() - footH + 9, 122, 24);
            search.setBounds (resetB.getX() - 220, getHeight() - footH + 9, 210, 24);
            const bool tabs = search.isEmpty() && tabsOf (current).size() > 1;
            viewport.setBounds (panelArea().reduced (2).withTrimmedTop (tabs ? 14 : 2));
            layoutContent();
            if (getWidth() > 300 && getHeight() > 200) Settings::get().setValue ("prefsWin.w4", getWidth());
        }

        void mouseMove (const MouseEvent& e) override { auto h = catAt (e.getPosition()); if (h != hover) { hover = h; repaint (0, 0, getWidth(), catH); } }
        void mouseExit (const MouseEvent&) override { hover = -1; repaint (0, 0, getWidth(), catH); }
        void mouseDown (const MouseEvent& e) override
        {
            if (auto i = catAt (e.getPosition()); i >= 0) { showSection (sections[i]); return; }
            for (size_t i = 0; i < tabRects.size(); ++i) if (tabRects[i].contains (e.getPosition())) { showTab ((int) i); return; }
        }

        bool keyPressed (const KeyPress& k) override
        {
            // left / right walk the pages, up / down the tabs, Cmd+F goes to the search field
            auto i = sections.indexOf (current);
            if (k == KeyPress::leftKey && i > 0) { showSection (sections[i - 1]); return true; }
            if (k == KeyPress::rightKey && i + 1 < sections.size()) { showSection (sections[i + 1]); return true; }
            if (k == KeyPress::upKey && tab > 0) { showTab (tab - 1); return true; }
            if (k == KeyPress::downKey && tab + 1 < (int) tabsOf (current).size()) { showTab (tab + 1); return true; }
            if (k == KeyPress ('f', ModifierKeys::commandModifier, 0)) { search.grabKeyboardFocus(); return true; }
            return false;
        }

        void showSection (const String& s)
        {
            current = s; tab = lastTab()[s]; help = {};
            Settings::get().setValue ("prefsWin.section", s);
            search.setText ({}, false);
            build();
        }

        // a page with one of its groups on screen (e.g. Appearance > Track Header)
        void showGroup (const String& section, const String& group)
        {
            if (sections.contains (section)) showSection (section);
            auto& t = tabsOf (current);
            for (size_t i = 0; i < t.size(); ++i) if (t[i].groups.contains (group)) showTab ((int) i);
            for (auto* c : cards) if (c->isVisible() && c->groupName == group) viewport.setViewPosition (0, jmax (0, c->getY() - 4));
        }

        // for tests: every row / group of the page, on all its tabs
        int numVisibleRows() const { int n = 0; for (auto* c : cards) n += c->rows.size(); return n; }
        int numShownCards() const { int n = 0; for (auto* c : cards) if (c->isVisible()) ++n; return n; }
        void setSearch (const String& t) { search.setText (t, false); build(); }
        void showTab (int i) { tab = i; lastTab()[current] = i; help = {}; layoutContent(); fit(); viewport.setViewPosition (0, 0); repaint(); }
        StringArray cardTitles() const { StringArray a; for (auto* c : cards) a.add (c->heading); return a; }

    private:
        static constexpr int catH = 66, footH = 42;
        Rectangle<int> panelArea() const
        {
            const bool tabs = search.isEmpty() && tabsOf (current).size() > 1;
            return getLocalBounds().withTrimmedTop (catH + (tabs ? 24 : 14)).withTrimmedBottom (footH).reduced (18, 0);
        }
        // the window is as tall as its page (no empty half), up to what the screen holds; then the page scrolls
        void fit()
        {
            const int need = getHeight() - viewport.getHeight() + content.getHeight();
            int most = 860;
            if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) most = jmin (most, d->userArea.getHeight() - 80);
            const int h = jlimit (330, jmax (330, most), need);
            if (h == getHeight()) return;
            // (the top edge stays where it is)
            if (auto* w = findParentComponentOfClass<ResizableWindow>()) { const auto at = w->getPosition(); setSize (getWidth(), h); w->setTopLeftPosition (at); }
            else setSize (getWidth(), h);
        }
        TextEditor search;
        Viewport viewport;
        Component content;
        OwnedArray<Card> cards;
        StringArray sections;
        String current, help;
        int hover = -1, tab = 0;
        std::vector<Rectangle<int>> tabRects;
        TextButton resetB { "Reset this page" };
        static std::map<String, int>& lastTab() { static std::map<String, int> m; return m; }

        Rectangle<int> catRect (int i) const
        {
            const int w = jmin (76, (getWidth() - 16) / jmax (1, sections.size()));
            return { (getWidth() - w * sections.size()) / 2 + i * w + 1, 4, w - 2, catH - 9 };
        }
        int catAt (Point<int> p) const { for (int i = 0; i < sections.size(); ++i) if (catRect (i).contains (p)) return i; return -1; }

        static bool matches (const Prefs::Def& d, const String& q)
        {
            for (auto& w : StringArray::fromTokens (q, " ", {}))
                if (w.isNotEmpty() && ! (d.label.containsIgnoreCase (w) || d.label.removeCharacters ("-").containsIgnoreCase (w) || d.help.containsIgnoreCase (w) || d.group.containsIgnoreCase (w)
                                         || d.section.containsIgnoreCase (w) || d.keywords.joinIntoString (" ").containsIgnoreCase (w)
                                         || d.inPlace.containsIgnoreCase (w)))
                    return false;
            return true;
        }

        void resetPage()
        {
            AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Reset " + shortName (current) + "?",
                                          String ("Every setting on this page (all its tabs) goes back to its default.") + (current == "Max AI" ? " The API key stays." : ""), "Reset", "Cancel", nullptr,
                                          ModalCallbackFunction::create ([sp = SafePointer<SettingsWindow> (this)] (int r)
                                          {
                                              if (r == 0 || sp == nullptr) return;
                                              Prefs::S().resetSection (sp->current);
                                          }));
        }

        // the place of a group on the page: tab * 100 + its order on it (an unlisted group: the end of the first tab)
        int placeOf (const String& group) const
        {
            auto& t = tabsOf (current);
            for (size_t i = 0; i < t.size(); ++i) if (const int k = t[i].groups.indexOf (group); k >= 0) return (int) i * 100 + k;
            return 99;
        }

        void build()
        {
            cards.clear();
            content.removeAllChildren();
            const auto q = search.getText().trim();
            const bool showHidden = Prefs::S().getBool ("prefs.showHidden");
            std::map<String, Card*> byGroup;
            for (auto& d : Prefs::S().all())
            {
                if (d.advanced && ! showHidden) continue;
                if (q.isEmpty() ? d.section != current : ! matches (d, q)) continue;
                auto title = q.isEmpty() ? d.group : d.section + String (CharPointer_UTF8 ("  \xe2\x80\xba  ")) + d.group;
                auto*& card = byGroup[title];
                if (card == nullptr) { card = cards.add (new Card (title, d.group)); content.addChildComponent (card); }
                auto* row = card->rows.add (new Row (d));
                row->onHover = [this] (const String& h) { if (h != help) { help = h; repaint (0, getHeight() - footH, getWidth(), footH); } };
                card->addAndMakeVisible (row);
            }
            if (q.isEmpty())
                std::stable_sort (cards.begin(), cards.end(), [this] (Card* x, Card* y) { return placeOf (x->groupName) < placeOf (y->groupName); });
            // (2026-12-26, render-settings-32) nothing to reset on a page that is one panel (the shortcuts have their own reset)
            bool resettable = false;
            for (auto& d : Prefs::S().all()) if (d.section == current && d.type != Prefs::Type::embed && d.type != Prefs::Type::action) resettable = true;
            resetB.setVisible (q.isEmpty() && resettable);
            resized();
            if (q.isEmpty()) fit();
            viewport.setViewPosition (0, 0);
            repaint();
        }

        void layoutContent()
        {
            const int w = jmax (300, viewport.getWidth() - viewport.getScrollBarThickness());
            const bool all = ! search.isEmpty();
            int y = 0;
            Card* lastShown = nullptr;
            for (auto* c : cards)
            {
                const bool on = all || placeOf (c->groupName) / 100 == tab;
                c->setVisible (on); c->last = false;
                if (! on) continue;
                c->setTopLeftPosition (0, y);
                y += c->layout (w);
                lastShown = c;
            }
            if (lastShown != nullptr) lastShown->last = true;
            content.setSize (w, y + 4);
        }

        bool lastHidden = false;
        void changeListenerCallback (ChangeBroadcaster*) override
        {
            if (auto h = Prefs::S().getBool ("prefs.showHidden"); h != lastHidden) { lastHidden = h; build(); return; }
            for (auto* c : cards) { for (auto* r : c->rows) r->refresh(); c->repaint(); }
            layoutContent();
            repaint (0, 0, getWidth(), catH);
            if (search.isEmpty()) fit();
        }
        void textEditorTextChanged (TextEditor&) override { build(); }
    };

    //==============================================================================
    // the 16 track colours: click one to change it, "Reset" puts the preset's back
    class PaletteEditor : public Component, public SettableTooltipClient, private ChangeListener
    {
    public:
        PaletteEditor()
        {
            addAndMakeVisible (resetB);
            resetB.setButtonText ("Reset colours");
            // (2026-11-14, review DS13) asked first, as "Reset this page" is: it throws away every colour changed here
            resetB.onClick = []
            {
                AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Reset colours?",
                                              "The 16 track colours go back to the preset's. The colours you changed here are lost.",
                                              "Reset", "Cancel", nullptr,
                                              ModalCallbackFunction::create ([] (int r)
                                              {
                                                  if (r != 1) return;
                                                  Settings::get().removeValue ("palette.custom"); Prefs::S().set ("palette.custom", String());
                                              }));
            };
            Prefs::S().addChangeListener (this);
        }
        ~PaletteEditor() override { Prefs::S().removeChangeListener (this); }
        Rectangle<int> cell (int i) const
        {
            const int w = jmin (46, (getWidth() - 130) / 8);
            return { (i % 8) * (w + 6), (i / 8) * 42 + 4, w, 36 };
        }
        void paint (Graphics& g) override
        {
            auto sw = TrackPalette::swatches();
            for (int i = 0; i < 16; ++i)
            {
                auto r = cell (i).toFloat();
                g.setColour (sw[i]); g.fillRoundedRectangle (r, 6.0f);
                g.setColour (Colours::black.withAlpha (0.35f)); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
                g.setColour (sw[i].getPerceivedBrightness() > 0.6f ? Colours::black : Colours::white);
                g.setFont (font (8.5f, true));
                g.drawText (TrackPalette::names()[i], r.reduced (2.0f, 3.0f), Justification::centredBottom, true);
            }
        }
        void resized() override { resetB.setBounds (getWidth() - 116, 4, 112, 26); }
        void mouseMove (const MouseEvent& e) override
        {
            for (int i = 0; i < 16; ++i) if (cell (i).contains (e.getPosition())) { setTooltip (TrackPalette::names()[i] + "  " + TrackPalette::swatches()[i].toDisplayString (false)); return; }
            setTooltip ({});
        }
        void mouseUp (const MouseEvent& e) override
        {
            for (int i = 0; i < 16; ++i)
                if (cell (i).contains (e.getPosition()))
                {
                    auto cs = std::make_unique<ColourSelector> (ColourSelector::showColourspace | ColourSelector::showSliders);
                    cs->setCurrentColour (TrackPalette::swatches()[i]);
                    cs->setSize (300, 280);
                    struct L : public ChangeListener
                    {
                        int idx = 0;
                        void changeListenerCallback (ChangeBroadcaster* b) override
                        {
                            if (auto* sel = dynamic_cast<ColourSelector*> (b))
                            {
                                TrackPalette::setSwatch (idx, sel->getCurrentColour());
                                Prefs::S().set ("palette.custom", Settings::get().getValue ("palette.custom"));
                            }
                        }
                    };
                    static L listener;
                    listener.idx = i;
                    cs->addChangeListener (&listener);
                    CallOutBox::launchAsynchronously (std::move (cs), localAreaToGlobal (cell (i)), nullptr);
                    return;
                }
        }
    private:
        TextButton resetB;
        void changeListenerCallback (ChangeBroadcaster*) override { repaint(); }
    };

    //==============================================================================
    // a small arrangement in the current theme and track colours (updates at once)
    class ThemePreview : public Component, private ChangeListener
    {
    public:
        ThemePreview() { ThemeManager::get().addChangeListener (this); Prefs::S().addChangeListener (this); }
        ~ThemePreview() override { ThemeManager::get().removeChangeListener (this); Prefs::S().removeChangeListener (this); }
        void paint (Graphics& g) override
        {
            auto& c = P();
            auto r = getLocalBounds().toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (r, 10.0f);
            g.setColour (c.line2); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
            auto inner = r.reduced (10.0f);
            auto ruler = inner.removeFromTop (18.0f);
            g.setColour (c.ruler); g.fillRect (ruler);
            g.setColour (c.text3); g.setFont (font (9.0f));
            for (int b = 0; b < 6; ++b) g.drawText (String (b + 1), (int) (ruler.getX() + 110 + b * (ruler.getWidth() - 110) / 6), (int) ruler.getY(), 20, 18, Justification::centredLeft);
            const char* names[] = { "Kick", "Lead Vocal", "Keys" };
            const char* cats[] = { "drums", "vocals", "keys" };
            const float lh = inner.getHeight() / 3.0f;
            for (int i = 0; i < 3; ++i)
            {
                auto lane = Rectangle<float> (inner.getX(), inner.getY() + lh * (float) i, inner.getWidth(), lh);
                auto col = TrackPalette::forCategory (cats[i]);
                auto head = lane.removeFromLeft (110.0f);
                g.setColour (i == 1 ? c.headerSel : c.header); g.fillRect (head);
                g.setColour (col); g.fillRect (head.removeFromLeft (4.0f));
                g.setColour (c.text); g.setFont (font (11.0f, true));
                g.drawText (names[i], head.reduced (8.0f, 0.0f), Justification::centredLeft);
                g.setColour (i % 2 ? c.laneAlt : c.lane); g.fillRect (lane);
                g.setColour (c.line); g.fillRect (lane.getX(), lane.getBottom() - 1.0f, lane.getWidth(), 1.0f);
                // a clip as the arrangement draws it: one flat body, the name on it, a light waveform; selected: a light name strip
                auto clip = Rectangle<float> (std::round (lane.getX() + 10.0f + 40.0f * (float) i), std::round (lane.getY() + 2.0f), std::round (lane.getWidth() * 0.5f), std::round (lh - 5.0f));
                const bool sel = i == 1;
                g.setColour (col); g.fillRoundedRectangle (clip, 4.0f);
                auto title = clip.withHeight (13.0f);
                if (sel)
                {
                    Path tp; tp.addRoundedRectangle (title.getX(), title.getY(), title.getWidth(), title.getHeight(), 4.0f, 4.0f, true, true, false, false);
                    g.setColour (Colour::fromHSV (col.getHue(), 0.28f, 1.0f, 1.0f)); g.fillPath (tp);
                }
                g.setColour (sel ? Colour (0xff181818) : Colours::white); g.setFont (font (9.5f, true));
                g.drawText (names[i], title.reduced (5.0f, 0.0f), Justification::centredLeft);
                g.setColour (Colour::fromHSV (col.getHue(), jmin (0.22f, col.getSaturation() * 0.3f), 0.98f, 1.0f));
                auto body = clip.withTrimmedTop (14.0f).reduced (3.0f, 1.0f);
                for (float x = body.getX(); x < body.getRight(); x += 1.0f)
                {
                    auto a = std::abs (std::sin (x * 0.11f + (float) i) * std::sin (x * 0.023f)) * body.getHeight() * 0.48f;
                    g.fillRect (x, body.getCentreY() - a, 1.0f, jmax (1.0f, a * 2.0f));
                }
            }
            g.setColour (c.text); g.fillRect (inner.getX() + 110.0f + inner.getWidth() * 0.32f, inner.getY(), 1.5f, inner.getHeight());   // playhead
        }
    private:
        void changeListenerCallback (ChangeBroadcaster*) override { repaint(); }
    };

    //==============================================================================
    // the MIDI inputs: a switch for each (an input switched off is ignored by Max Studio)
    class MidiInputsPanel : public Component, private Timer
    {
    public:
        explicit MidiInputsPanel (te::Engine& e) : engine (e) { rebuild(); startTimerHz (1); }
        void rebuild()
        {
            switches.clear(); names.clear();
            auto& dm = engine.getDeviceManager();
            for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
                if (auto d = dm.getMidiInDevice (i))
                {
                    auto* sw = switches.add (new Switch());
                    sw->setToggleState (d->isEnabled(), dontSendNotification);
                    auto name = d->getName();
                    sw->onClick = [this, name, sw]
                    {
                        Project::setMidiInputOff (name, ! sw->getToggleState());       // (2026-12-26, c5-9: remembered)
                        auto& m = engine.getDeviceManager();
                        for (int k = 0; k < m.getNumMidiInDevices(); ++k)
                            if (auto dd = m.getMidiInDevice (k); dd != nullptr && dd->getName() == name) dd->setEnabled (sw->getToggleState());
                    };
                    addAndMakeVisible (sw);
                    names.add (name);
                }
            lastCount = names.size();
            resized(); repaint();
        }
        void paint (Graphics& g) override
        {
            g.setFont (font (12.5f));
            if (names.isEmpty()) { g.setColour (P().text3); g.drawText ("No MIDI input is connected", getLocalBounds().withHeight (30), Justification::centredLeft); return; }
            g.setColour (P().text);
            for (int i = 0; i < names.size(); ++i) g.drawText (names[i], 24, i * 28, getWidth() - 30, 28, Justification::centredLeft, true);
        }
        void resized() override { for (int i = 0; i < switches.size(); ++i) switches[i]->setBounds (0, i * 28 + 4, 18, 20); }
    private:
        te::Engine& engine;
        OwnedArray<Switch> switches;
        StringArray names;
        int lastCount = 0;
        void timerCallback() override { if (engine.getDeviceManager().getNumMidiInDevices() != lastCount) rebuild(); }   // plugged in / out
    };

    //==============================================================================
    // input, output and round-trip latency of the audio device now
    class LatencyPanel : public Component, private Timer
    {
    public:
        explicit LatencyPanel (te::Engine& e) : engine (e) { startTimerHz (2); }
        void paint (Graphics& g) override
        {
            auto& dm = engine.getDeviceManager().deviceManager;
            auto* d = dm.getCurrentAudioDevice();
            g.setFont (font (12.5f));
            if (d == nullptr || d->getCurrentSampleRate() <= 0) { g.setColour (P().text3); g.drawText ("No audio device is running", getLocalBounds(), Justification::centredLeft); return; }
            auto sr = d->getCurrentSampleRate();
            auto buf = d->getCurrentBufferSizeSamples();
            auto inMs = 1000.0 * (d->getInputLatencyInSamples() + buf) / sr, outMs = 1000.0 * (d->getOutputLatencyInSamples() + buf) / sr;
            String line = "Input " + String (inMs, 1) + " ms   Output " + String (outMs, 1) + " ms   Round trip " + String (inMs + outMs, 1) + " ms";
            g.setColour (P().text); g.drawText (line, getLocalBounds().removeFromTop (24), Justification::centredLeft);
            g.setColour (P().text3); g.setFont (font (11.0f));
            g.drawText (d->getName() + ", " + String (sr / 1000.0, 1) + " kHz, buffer " + String (buf) + " samples"
                        + (buf <= 64 ? String ("  -  a very small buffer: clicks are likely on big projects") : String()),
                        getLocalBounds().withTrimmedTop (26).removeFromTop (20), Justification::centredLeft, true);
        }
    private:
        te::Engine& engine;
        void timerCallback() override { repaint(); }
    };
}
