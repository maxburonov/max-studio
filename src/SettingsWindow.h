#pragma once
// The Settings window (Max Studio menu > Settings..., Cmd+,): a sidebar of sections with a search field, and on the
// right the section's settings in rounded cards. Every row: name + one-line explanation on the left, the control on
// the right, a reset dot when it differs from the default, a Global / Project badge, "Restart" when it needs one.
// The settings themselves are described in SettingsCatalogue.h (Prefs::Store, SettingsCore.h).
#include "SettingsCore.h"

namespace PrefsUI
{
    inline Font font (float size, bool bold = false) { return Font (FontOptions (UI::fs (size), bold ? Font::bold : Font::plain)); }

    // a modern on / off switch
    struct Switch : public ToggleButton
    {
        Switch() { setClickingTogglesState (true); }
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (38.0f, 22.0f);
            const bool on = getToggleState();
            g.setColour (on ? P().accent : P().bg4.interpolatedWith (P().line2, 0.5f));
            g.fillRoundedRectangle (r, 11.0f);
            if (over && isEnabled()) { g.setColour (Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (r, 11.0f); }
            auto knob = Rectangle<float> (18.0f, 18.0f).withCentre ({ on ? r.getRight() - 11.0f : r.getX() + 11.0f, r.getCentreY() });
            g.setColour (Colours::white.withAlpha (isEnabled() ? 1.0f : 0.5f));
            g.fillEllipse (knob);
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
                if (i == index) { g.setColour (P().accent); g.fillRoundedRectangle (cell, 5.5f); }
                g.setColour (i == index ? Colours::white : P().text.withAlpha (isEnabled() ? 0.9f : 0.4f));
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
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (16.0f, 16.0f);
            g.setColour (P().accent.withAlpha (over ? 1.0f : 0.8f));
            Path p;
            p.addCentredArc (r.getCentreX(), r.getCentreY(), 5.5f, 5.5f, 0.0f, 0.6f, MathConstants<float>::twoPi - 0.3f, true);
            g.strokePath (p, PathStrokeType (1.6f));
            Path a;
            auto tip = Point<float> (r.getCentreX() + 5.5f * std::sin (0.6f), r.getCentreY() - 5.5f * std::cos (0.6f));
            a.addTriangle (tip.translated (-3.5f, -2.5f), tip.translated (2.5f, -3.0f), tip.translated (0.5f, 2.5f));
            g.fillPath (a);
        }
    };

    //==============================================================================
    // Section icons in the macOS System Settings style: a white glyph on a coloured rounded square
    inline Colour sectionColour (const String& s)
    {
        static const std::map<String, uint32> c { { "General", 0xff909090 }, { "Mixing", 0xffff375f }, { "Editing", 0xff007aff },
                                                  { "Recording", 0xffff3b30 }, { "Playback", 0xff34c759 }, { "Audio", 0xffff2d55 },
                                                  { "Audio files", 0xff5856d6 }, { "Plugins", 0xffaf52de }, { "Appearance", 0xff3a3a3c },
                                                  { "Backups", 0xff30b0c7 }, { "Controllers", 0xffbf5af2 }, { "Performance", 0xff32ade6 },
                                                  { "Advanced", 0xff646464 } };
        auto it = c.find (s);
        return Colour (it != c.end() ? it->second : 0xff909090);
    }

    inline void drawSectionIcon (Graphics& g, Rectangle<float> r, const String& s, bool onAccent = false)
    {
        g.setColour (onAccent ? Colours::white.withAlpha (0.22f) : sectionColour (s));
        g.fillRoundedRectangle (r, r.getWidth() * 0.24f);
        auto a = r.reduced (r.getWidth() * 0.2f);
        const float w = a.getWidth(), lw = jmax (1.3f, w * 0.11f);
        auto pt = [&] (float x, float y) { return Point<float> (a.getX() + x * w, a.getY() + y * a.getHeight()); };
        g.setColour (Colours::white);
        Path p;
        PathStrokeType stroke (lw, PathStrokeType::curved, PathStrokeType::rounded);
        if (s == "General")                         // gear
        {
            auto c = a.getCentre();
            for (int i = 0; i < 8; ++i)
            {
                Path tooth; tooth.addRoundedRectangle (-w * 0.09f, -w * 0.5f, w * 0.18f, w * 0.22f, w * 0.04f);
                p.addPath (tooth, AffineTransform::rotation (MathConstants<float>::twoPi * (float) i / 8.0f).translated (c));
            }
            p.addEllipse (a.reduced (w * 0.14f));
            g.fillPath (p);
            g.setColour (onAccent ? P().accent.interpolatedWith (Colours::white, 0.22f) : sectionColour (s));
            g.fillEllipse (a.reduced (w * 0.34f));
        }
        else if (s == "Mixing")                     // three faders
        {
            for (int i = 0; i < 3; ++i)
            {
                auto x = 0.18f + 0.32f * (float) i;
                g.drawLine (Line<float> (pt (x, 0.02f), pt (x, 0.98f)), lw * 0.7f);
                auto y = i == 0 ? 0.3f : (i == 1 ? 0.65f : 0.42f);
                g.fillRoundedRectangle (Rectangle<float> (w * 0.26f, w * 0.16f).withCentre (pt (x, y)), w * 0.05f);
            }
        }
        else if (s == "Editing")                    // scissors
        {
            g.drawEllipse (Rectangle<float> (w * 0.32f, w * 0.32f).withCentre (pt (0.24f, 0.78f)), lw);
            g.drawEllipse (Rectangle<float> (w * 0.32f, w * 0.32f).withCentre (pt (0.76f, 0.78f)), lw);
            p.startNewSubPath (pt (0.34f, 0.66f)); p.lineTo (pt (0.8f, 0.0f));
            p.startNewSubPath (pt (0.66f, 0.66f)); p.lineTo (pt (0.2f, 0.0f));
            g.strokePath (p, stroke);
        }
        else if (s == "Recording")                  // record
        {
            g.drawEllipse (a.reduced (lw * 0.5f), lw);
            g.fillEllipse (a.reduced (w * 0.25f));
        }
        else if (s == "Playback")                   // play
        {
            p.addTriangle (pt (0.22f, 0.08f), pt (0.22f, 0.92f), pt (0.92f, 0.5f));
            g.fillPath (p);
        }
        else if (s == "Audio")                      // speaker with waves
        {
            p.startNewSubPath (pt (0.02f, 0.36f)); p.lineTo (pt (0.22f, 0.36f)); p.lineTo (pt (0.46f, 0.12f));
            p.lineTo (pt (0.46f, 0.88f)); p.lineTo (pt (0.22f, 0.64f)); p.lineTo (pt (0.02f, 0.64f)); p.closeSubPath();
            g.fillPath (p);
            for (int i = 0; i < 2; ++i)
            {
                Path arc; auto rad = w * (0.18f + 0.18f * (float) i);
                arc.addCentredArc (pt (0.5f, 0.5f).x, pt (0.5f, 0.5f).y, rad, rad, 0.0f, 0.75f, 2.39f, true);
                g.strokePath (arc, stroke);
            }
        }
        else if (s == "Audio files")                // document with a waveform
        {
            auto d = Rectangle<float> (pt (0.14f, 0.0f), pt (0.86f, 1.0f));
            g.drawRoundedRectangle (d, w * 0.08f, lw);
            const float hs[] = { 0.12f, 0.3f, 0.2f, 0.36f, 0.16f };
            for (int i = 0; i < 5; ++i)
            {
                auto x = 0.3f + 0.1f * (float) i;
                g.drawLine (Line<float> (pt (x, 0.5f - hs[i]), pt (x, 0.5f + hs[i])), lw * 0.75f);
            }
        }
        else if (s == "Plugins")                    // plug
        {
            g.fillRoundedRectangle (Rectangle<float> (pt (0.2f, 0.32f), pt (0.8f, 0.72f)), w * 0.1f);
            g.drawLine (Line<float> (pt (0.36f, 0.0f), pt (0.36f, 0.32f)), lw);
            g.drawLine (Line<float> (pt (0.64f, 0.0f), pt (0.64f, 0.32f)), lw);
            g.drawLine (Line<float> (pt (0.5f, 0.72f), pt (0.5f, 1.0f)), lw);
        }
        else if (s == "Appearance")                 // half-filled circle
        {
            g.drawEllipse (a.reduced (lw * 0.5f), lw);
            p.addPieSegment (a.reduced (lw * 0.5f), MathConstants<float>::pi, MathConstants<float>::twoPi, 0.0f);
            g.fillPath (p);
        }
        else if (s == "Backups")                    // clock with an arrow around it
        {
            Path arc; auto c = a.getCentre(); auto rad = w * 0.44f;
            arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, -2.2f, 2.6f, true);
            g.strokePath (arc, stroke);
            Path head; auto tip = Point<float> (c.x + rad * std::sin (-2.2f), c.y - rad * std::cos (-2.2f));
            head.addTriangle (tip.translated (-w * 0.2f, -w * 0.02f), tip.translated (w * 0.06f, -w * 0.16f), tip.translated (w * 0.04f, w * 0.14f));
            g.fillPath (head);
            g.drawLine (Line<float> (c, pt (0.5f, 0.22f)), lw);
            g.drawLine (Line<float> (c, pt (0.7f, 0.6f)), lw);
        }
        else if (s == "Controllers")                // keyboard
        {
            auto k = Rectangle<float> (pt (0.0f, 0.12f), pt (1.0f, 0.88f));
            g.drawRoundedRectangle (k, w * 0.06f, lw * 0.9f);
            for (int i = 1; i < 4; ++i) g.drawLine (Line<float> (pt (0.25f * (float) i, 0.5f), pt (0.25f * (float) i, 0.88f)), lw * 0.6f);
            for (float x : { 0.25f, 0.5f, 0.75f }) g.fillRect (Rectangle<float> (w * 0.12f, a.getHeight() * 0.36f).withCentre (pt (x, 0.32f)));
        }
        else if (s == "Performance")                // gauge
        {
            Path arc; auto c = pt (0.5f, 0.62f); auto rad = w * 0.46f;
            arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, -2.2f, 2.2f, true);
            g.strokePath (arc, stroke);
            g.drawLine (Line<float> (c, pt (0.78f, 0.3f)), lw);
            g.fillEllipse (Rectangle<float> (w * 0.18f, w * 0.18f).withCentre (c));
        }
        else                                        // Advanced: </>
        {
            p.startNewSubPath (pt (0.3f, 0.2f)); p.lineTo (pt (0.04f, 0.5f)); p.lineTo (pt (0.3f, 0.8f));
            p.startNewSubPath (pt (0.7f, 0.2f)); p.lineTo (pt (0.96f, 0.5f)); p.lineTo (pt (0.7f, 0.8f));
            p.startNewSubPath (pt (0.58f, 0.08f)); p.lineTo (pt (0.42f, 0.92f));
            g.strokePath (p, stroke);
        }
    }

    //==============================================================================
    // one setting
    class Row : public Component
    {
    public:
        Row (const Prefs::Def& d) : def (d)
        {
            auto& st = Prefs::S();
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
                    if (def.choices.size() <= 4 && totalLen (def.choices) <= 44)
                    {
                        auto* s = new Segmented (def.choices);
                        s->onChange = [this] (int i) { setValue (i); };
                        control.reset (s);
                    }
                    else
                    {
                        auto* b = new ComboBox();
                        b->addItemList (def.choices, 1);
                        b->onChange = [this, b] { setValue (b->getSelectedId() - 1); };
                        control.reset (b);
                    }
                    break;
                }
                case Prefs::Type::number:
                {
                    auto* sl = new Slider (Slider::IncDecButtons, Slider::TextBoxLeft);
                    sl->setRange (def.min, def.max, def.step);
                    sl->setTextValueSuffix (def.unit.isNotEmpty() ? " " + def.unit : String());
                    sl->setTextBoxStyle (Slider::TextBoxLeft, false, 84, 26);
                    sl->setIncDecButtonsMode (Slider::incDecButtonsNotDraggable);
                    sl->onValueChange = [this, sl] { setValue (sl->getValue()); };
                    control.reset (sl);
                    break;
                }
                case Prefs::Type::text:
                {
                    auto* t = new TextEditor();
                    t->setFont (font (12.5f));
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
            if (control != nullptr) addAndMakeVisible (*control);
            if (def.type != Prefs::Type::action && def.type != Prefs::Type::embed)
            {
                addChildComponent (reset);
                reset.onClick = [this] { Prefs::S().reset (def.key); };
            }
            if (def.scope == Prefs::Scope::project) { addAndMakeVisible (scopeB); scopeB.onClick = [this] { scopeMenu(); }; }
            refresh();
            ignoreUnused (st);
        }

        // the explanation wraps onto a second line when it is long (never cut off)
        int helpLines (int width) const
        {
            auto avail = width - 32 - controlWidth() - 70;
            const auto why = def.unavailable ? def.unavailable() : String();
            auto tw = GlyphArrangement::getStringWidthInt (font (11.5f), why.isNotEmpty() ? why : def.help);
            // as many lines as the text needs (two were not always enough: a long one was cut with "...")
            return avail > 50 ? jlimit (1, 5, (int) std::ceil ((double) tw * 1.08 / (double) avail)) : 1;
        }
        int preferredHeight (int width) const
        {
            if (def.type == Prefs::Type::embed) return def.height + 34;
            return 54 + (helpLines (width) - 1) * 15 + (warningText().isNotEmpty() ? 16 : 0);
        }

        void refresh()
        {
            auto& st = Prefs::S();
            auto v = st.get (def.key);
            if (auto* s = dynamic_cast<Switch*> (control.get())) s->setToggleState ((bool) v, dontSendNotification);
            else if (auto* sg = dynamic_cast<Segmented*> (control.get())) sg->setIndex ((int) v);
            else if (auto* cb = dynamic_cast<ComboBox*> (control.get())) cb->setSelectedId ((int) v + 1, dontSendNotification);
            else if (auto* sl = dynamic_cast<Slider*> (control.get())) sl->setValue ((double) v, dontSendNotification);
            else if (auto* te = dynamic_cast<TextEditor*> (control.get())) { if (! te->hasKeyboardFocus (true)) te->setText (v.toString(), false); }
            else if (def.type == Prefs::Type::folder)
                if (auto* b = dynamic_cast<TextButton*> (control.get()))
                    b->setButtonText (v.toString().isEmpty() ? String (juce::CharPointer_UTF8 ("Choose\xe2\x80\xa6")) : File (v.toString()).getFileName());

            const auto why = def.unavailable ? def.unavailable() : String();
            if (control != nullptr && def.type != Prefs::Type::embed) control->setEnabled (why.isEmpty());
            reset.setVisible (! st.isDefault (def.key));
            scopeB.setButtonText (st.hasProjectValue (def.key) ? "Project" : "Global");
            repaint();
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().reduced (16, 0);
            g.setColour (P().text);
            g.setFont (font (13.0f, true));
            auto labelArea = r.withTrimmedRight (controlWidth() + 70).removeFromTop (def.type == Prefs::Type::embed ? 30 : 30).withTrimmedTop (8);
            auto tagX = labelArea.getX() + GlyphArrangement::getStringWidthInt (font (13.0f, true), def.label) + 8;
            g.drawText (def.label, labelArea, Justification::centredLeft, true);
            if (def.restart)
            {
                auto tag = Rectangle<int> (tagX, labelArea.getY() + 4, 54, 15);
                g.setColour (P().text3.withAlpha (0.25f)); g.fillRoundedRectangle (tag.toFloat(), 4.0f);
                g.setColour (P().text2); g.setFont (font (9.5f, true)); g.drawText ("RESTART", tag, Justification::centred);
            }
            if (def.type == Prefs::Type::embed) return;
            const auto why = def.unavailable ? def.unavailable() : String();
            g.setColour (P().text3);
            g.setFont (font (11.5f));
            const int lines = helpLines (getWidth());
            g.drawFittedText (why.isNotEmpty() ? why : def.help, r.withTrimmedRight (controlWidth() + 70).withTrimmedTop (30).withHeight (15 * lines + 1),
                              Justification::topLeft, lines, 1.0f);
            if (auto w = warningText(); w.isNotEmpty())
            {
                g.setColour (Colour (0xffe6a92e));
                g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0 ")) + w, r.withTrimmedTop (31 + 15 * helpLines (getWidth())).withHeight (16), Justification::centredLeft, true);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (16, 0);
            if (def.type == Prefs::Type::embed)
            {
                if (control != nullptr) control->setBounds (r.withTrimmedTop (32).withTrimmedBottom (2));
                return;
            }
            auto right = r.removeFromRight (controlWidth() + 62).withHeight (54);
            if (def.scope == Prefs::Scope::project) scopeB.setBounds (right.removeFromLeft (58).withSizeKeepingCentre (56, 20));
            else right.removeFromLeft (58);
            auto ctl = right.removeFromRight (controlWidth());
            reset.setBounds (ctl.getX() - 24, 17, 20, 20);
            const int h = def.type == Prefs::Type::toggle ? 26 : 28;
            if (control != nullptr)
            {
                if (def.type == Prefs::Type::toggle) control->setBounds (ctl.removeFromRight (44).withSizeKeepingCentre (44, h));
                else control->setBounds (ctl.withSizeKeepingCentre (ctl.getWidth(), h));
            }
        }

        const Prefs::Def& def;

    private:
        std::unique_ptr<Component> control;
        ResetDot reset;
        TextButton scopeB;
        std::unique_ptr<FileChooser> chooser;

        static int totalLen (const StringArray& a) { int n = 0; for (auto& s : a) n += s.length(); return n; }

        int controlWidth() const
        {
            switch (def.type)
            {
                case Prefs::Type::toggle: return 44;
                case Prefs::Type::choice: return def.choices.size() <= 4 && totalLen (def.choices) <= 44 ? jmin (300, 64 * def.choices.size() + 20) : 230;
                case Prefs::Type::number: return 150;
                case Prefs::Type::text:   return 240;
                case Prefs::Type::folder: return 200;
                case Prefs::Type::action: return jmax (150, GlyphArrangement::getStringWidthInt (font (12.5f), def.buttonText) + 30);
                default: return 200;
            }
        }

        String warningText() const { return def.warning ? def.warning (Prefs::S().get (def.key)) : String(); }

        void setValue (const var& v)
        {
            Prefs::S().set (def.key, v, Prefs::S().hasProjectValue (def.key));
        }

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
    // a rounded card of rows under a small header
    class Card : public Component
    {
    public:
        Card (String title) : heading (std::move (title)) {}
        OwnedArray<Row> rows;
        String heading;
        int layout (int width)
        {
            int y = 34;
            for (auto* r : rows) { auto h = r->preferredHeight (width); r->setBounds (0, y, width, h); y += h; }
            setSize (width, y + 6);
            return getHeight();
        }
        void paint (Graphics& g) override
        {
            g.setColour (P().text3);
            g.setFont (font (11.0f, true));
            g.drawText (heading.toUpperCase(), 16, 6, getWidth() - 32, 22, Justification::centredLeft);
            auto box = getLocalBounds().toFloat().withTrimmedTop (30.0f).reduced (0.5f);
            g.setColour (P().bg3.interpolatedWith (P().bg2, 0.35f)); g.fillRoundedRectangle (box, 11.0f);
            g.setColour (P().line2.withAlpha (0.8f)); g.drawRoundedRectangle (UI::crisp (box, 1.0f), 11.0f, 1.0f);
            g.setColour (P().line2.withAlpha (0.5f));
            for (int i = 1; i < rows.size(); ++i) g.fillRect (16.0f, (float) rows[i]->getY(), (float) getWidth() - 32.0f, 1.0f);
        }
    };

    //==============================================================================
    class SettingsWindow : public Component, private ChangeListener, private TextEditor::Listener
    {
    public:
        SettingsWindow()
        {
            addAndMakeVisible (search);
            search.setTextToShowWhenEmpty ("Search settings", P().text3);
            search.setFont (font (13.0f));
            search.addListener (this);
            search.setWantsKeyboardFocus (true);
            sections = Prefs::S().sections();
            current = Settings::get().getValue ("prefsWin.section", sections[0]);
            if (! sections.contains (current)) current = sections[0];
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            Prefs::S().addChangeListener (this);
            setWantsKeyboardFocus (true);
            lastHidden = Prefs::S().getBool ("prefs.showHidden");
            setSize (Settings::get().getIntValue ("prefsWin.w", 900), Settings::get().getIntValue ("prefsWin.h", 640));
            build();
        }
        ~SettingsWindow() override { Prefs::S().removeChangeListener (this); }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            auto side = getLocalBounds().removeFromLeft (sideW);
            g.setColour (P().bg1.interpolatedWith (P().bg2, 0.4f)); g.fillRect (side);
            g.setColour (P().line2); g.fillRect (sideW - 1, 0, 1, getHeight());
            for (int i = 0; i < sections.size(); ++i)
            {
                auto r = itemRect (i);
                const bool sel = sections[i] == current && search.isEmpty();
                if (sel) { g.setColour (P().accent); g.fillRoundedRectangle (r.toFloat(), 8.0f); }
                else if (i == hover) { g.setColour (P().text.withAlpha (0.06f)); g.fillRoundedRectangle (r.toFloat(), 8.0f); }
                auto icon = r.removeFromLeft (34).withSizeKeepingCentre (22, 22).toFloat();
                drawSectionIcon (g, icon, sections[i]);
                g.setColour (sel ? Colours::white : P().text);
                g.setFont (font (13.0f, sel));
                g.drawText (sections[i], r.withTrimmedLeft (4), Justification::centredLeft);
            }
            if (! search.isEmpty() && cards.isEmpty())
            {
                g.setColour (P().text3); g.setFont (font (13.0f));
                g.drawText ("No setting matches \"" + search.getText() + "\"", getLocalBounds().withTrimmedLeft (sideW).withHeight (120), Justification::centred);
            }
        }

        void resized() override
        {
            search.setBounds (12, 14, sideW - 24, 30);
            viewport.setBounds (getLocalBounds().withTrimmedLeft (sideW).withTrimmedTop (8));
            layoutContent();
            if (getWidth() > 300 && getHeight() > 200)
            {
                Settings::get().setValue ("prefsWin.w", getWidth());
                Settings::get().setValue ("prefsWin.h", getHeight());
            }
        }

        void mouseMove (const MouseEvent& e) override { auto h = itemAt (e.getPosition()); if (h != hover) { hover = h; repaint (0, 0, sideW, getHeight()); } }
        void mouseExit (const MouseEvent&) override { hover = -1; repaint (0, 0, sideW, getHeight()); }
        void mouseDown (const MouseEvent& e) override { if (auto i = itemAt (e.getPosition()); i >= 0) showSection (sections[i]); }

        bool keyPressed (const KeyPress& k) override
        {
            // up / down walk the sections, Cmd+F goes to the search field
            auto i = sections.indexOf (current);
            if (k == KeyPress::upKey && i > 0) { showSection (sections[i - 1]); return true; }
            if (k == KeyPress::downKey && i + 1 < sections.size()) { showSection (sections[i + 1]); return true; }
            if (k == KeyPress ('f', ModifierKeys::commandModifier, 0)) { search.grabKeyboardFocus(); return true; }
            return false;
        }

        void showSection (const String& s)
        {
            current = s;
            Settings::get().setValue ("prefsWin.section", s);
            search.clear();
            build();
            repaint();
        }

        // a section with one of its groups scrolled to the top (e.g. Appearance > Track Header)
        void showGroup (const String& section, const String& group)
        {
            if (sections.contains (section)) showSection (section);
            for (auto* c : cards)
                if (c->heading.equalsIgnoreCase (group)) { viewport.setViewPosition (0, jmax (0, c->getY() - 8)); break; }
        }

        // for tests
        int numVisibleRows() const { int n = 0; for (auto* c : cards) n += c->rows.size(); return n; }
        void setSearch (const String& t) { search.setText (t, true); build(); }

    private:
        static constexpr int sideW = 210;
        TextEditor search;
        Viewport viewport;
        Component content;
        OwnedArray<Card> cards;
        StringArray sections;
        String current;
        int hover = -1;

        Rectangle<int> itemRect (int i) const { return { 10, 58 + i * 34, sideW - 20, 30 }; }
        int itemAt (Point<int> p) const { for (int i = 0; i < sections.size(); ++i) if (itemRect (i).contains (p)) return i; return -1; }

        Colour iconColour (int i) const
        {
            const uint32 c[] = { 0xff4a7fe0, 0xff3fa66b, 0xffe27a33, 0xffd1434f, 0xff2fa39a, 0xff6a63d9, 0xffe6a92e,
                                 0xff9a5dd6, 0xffcc4fb0, 0xff3aa7d6, 0xff8dbb3f, 0xff6f7c93, 0xff5b6270 };
            return Colour (c[(size_t) i % 13]);
        }

        static bool matches (const Prefs::Def& d, const String& q)
        {
            for (auto& w : StringArray::fromTokens (q, " ", {}))
                if (w.isNotEmpty() && ! (d.label.containsIgnoreCase (w) || d.help.containsIgnoreCase (w) || d.group.containsIgnoreCase (w)
                                         || d.section.containsIgnoreCase (w) || d.keywords.joinIntoString (" ").containsIgnoreCase (w)))
                    return false;
            return true;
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
                if (d.inPlace.isNotEmpty() && q.isEmpty()) continue;          // (lives in its own place in the app)
                if (q.isEmpty() ? d.section != current : ! matches (d, q)) continue;
                auto title = q.isEmpty() ? d.group : d.section + String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + d.group;
                auto*& card = byGroup[title];
                if (card == nullptr) { card = cards.add (new Card (title)); content.addAndMakeVisible (card); }
                card->addAndMakeVisible (card->rows.add (new Row (d)));
            }
            layoutContent();
            viewport.setViewPosition (0, 0);
            repaint();
        }

        void layoutContent()
        {
            const int w = jmax (300, viewport.getWidth() - viewport.getScrollBarThickness() - 8);
            int y = 6;
            for (auto* c : cards) { c->setTopLeftPosition (18, y); y += c->layout (w - 36) + 14; }
            content.setSize (w, y + 20);
        }

        bool lastHidden = false;
        void changeListenerCallback (ChangeBroadcaster*) override
        {
            if (auto h = Prefs::S().getBool ("prefs.showHidden"); h != lastHidden) { lastHidden = h; build(); return; }
            for (auto* c : cards) for (auto* r : c->rows) r->refresh();
            layoutContent();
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
            resetB.onClick = [] { Settings::get().removeValue ("palette.custom"); Prefs::S().set ("palette.custom", String()); };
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
                // a clip as the arrangement draws it: deep body, full-colour header, light waveform
                auto clip = Rectangle<float> (lane.getX() + 10.0f + 40.0f * (float) i, lane.getY() + 3.0f, lane.getWidth() * 0.5f, lh - 7.0f);
                const bool sel = i == 1;
                g.setColour (Colour::fromHSV (col.getHue(), col.getSaturation() * 0.85f, sel ? 0.50f : 0.38f, 1.0f));
                g.fillRoundedRectangle (clip, 4.0f);
                auto title = clip.withHeight (jmin (11.0f, clip.getHeight() * 0.3f));
                Path tp; tp.addRoundedRectangle (title.getX(), title.getY(), title.getWidth(), title.getHeight(), 4.0f, 4.0f, true, true, false, false);
                g.setColour (col); g.fillPath (tp);
                g.setColour (Colour::fromHSL (col.getHue(), jmin (0.75f, col.getSaturation() * 0.8f + 0.1f), 0.87f, 1.0f));
                auto body = clip.withTrimmedTop (title.getHeight() + 2.0f).reduced (3.0f, 2.0f);
                for (float x = body.getX(); x < body.getRight(); x += 2.0f)
                {
                    auto a = std::abs (std::sin (x * 0.11f + (float) i) * std::sin (x * 0.023f)) * body.getHeight() * 0.48f;
                    g.fillRect (x, body.getCentreY() - a, 1.2f, a * 2.0f);
                }
                g.setColour (sel ? Colours::white : Colours::black.withAlpha (0.5f));
                g.drawRoundedRectangle (clip.reduced (sel ? 1.0f : 0.5f), 4.0f, sel ? 2.0f : 1.0f);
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
            for (int i = 0; i < names.size(); ++i) g.drawText (names[i], 0, i * 30, getWidth() - 60, 30, Justification::centredLeft, true);
        }
        void resized() override { for (int i = 0; i < switches.size(); ++i) switches[i]->setBounds (getWidth() - 48, i * 30 + 2, 44, 26); }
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
