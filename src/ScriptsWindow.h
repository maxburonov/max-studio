#pragma once
// included from Main.cpp, after MaxScriptHost.h
// The Scripts window (design/scripts_window_v1.png, window A; user 2026-11-30 "maket bo'ladi"): the duplicate-free list of the
// scripts folder, the source of the chosen script, Run (one undo step) and Undo. Window B (import from a repo) comes next.
namespace ScriptsUI
{
    // a script's text with Lua's words coloured (comments, keywords, strings, numbers, the calls of `max.`)
    class SourceView : public Component
    {
    public:
        void setText (const String& t) { lines = StringArray::fromLines (t); top = 0; repaint(); }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff17171b));
            const float lh = UI::fs (12.5f) * 1.6f;
            g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (12.5f), Font::plain));
            const int visible = jmax (1, (int) (getHeight() / lh));
            for (int i = 0; i < visible && top + i < lines.size(); ++i)
                drawLine (g, lines[top + i], 16.0f, 12.0f + (float) i * lh, lh);
        }
        void mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w) override
        {
            top = jlimit (0, jmax (0, lines.size() - 1), top - (int) std::round (w.deltaY * 6.0f));
            repaint();
        }
    private:
        StringArray lines; int top = 0;

        static bool isKeyword (const String& w)
        {
            static const StringArray k { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if", "in", "local", "nil", "not",
                                         "or", "repeat", "return", "then", "true", "until", "while" };
            return k.contains (w);
        }
        void drawLine (Graphics& g, const String& line, float x, float y, float lh)
        {
            auto put = [&] (const String& s, Colour c)
            {
                if (s.isEmpty()) return;
                const float w = GlyphArrangement::getStringWidth (g.getCurrentFont(), s);
                g.setColour (c); g.drawText (s, Rectangle<float> (x, y, w + 2.0f, lh), Justification::centredLeft, false);
                x += w;
            };
            const Colour dflt = P().text, cmt (0xff6f7a8c), kw (0xffb28cff), str (0xff43e08a), num (0xff4fc3ff), fn (0xffff7ab8);
            const int n = line.length();
            int i = 0;
            while (i < n)
            {
                const juce_wchar c = line[i];
                if (c == '-' && line[i + 1] == '-') { put (line.substring (i), cmt); break; }
                if (c == '\'' || c == '"')
                {
                    int j = i + 1; while (j < n && line[j] != c) { if (line[j] == '\\') ++j; ++j; }
                    put (line.substring (i, jmin (n, j + 1)), str); i = j + 1; continue;
                }
                if (CharacterFunctions::isDigit (c)) { int j = i; while (j < n && (CharacterFunctions::isDigit (line[j]) || line[j] == '.')) ++j; put (line.substring (i, j), num); i = j; continue; }
                if (CharacterFunctions::isLetter (c) || c == '_')
                {
                    int j = i; while (j < n && (CharacterFunctions::isLetterOrDigit (line[j]) || line[j] == '_')) ++j;
                    const auto w = line.substring (i, j);
                    const bool call = line[j] == '(' || (i > 0 && line[i - 1] == ':') || (i > 3 && line.substring (i - 4, i) == "max.");
                    put (w, isKeyword (w) ? kw : call ? fn : dflt); i = j; continue;
                }
                put (String::charToString (c), dflt); ++i;
            }
        }
    };

    class ScriptsPanel : public Component, private ListBoxModel
    {
    public:
        // the open window (one at most): asking again for the window finds this one, to show a script in it
        static ScriptsPanel*& current() { static ScriptsPanel* c = nullptr; return c; }
        static String& wantSelect() { static String s; return s; }
        explicit ScriptsPanel (Project& p) : project (p), list ("scripts", this)
        {
            if (current() == nullptr) current() = this;
            search.setTextToShowWhenEmpty ("Search scripts...", P().text3);
            search.onTextChange = [this] { refilter(); };
            for (auto* b : { &openB, &rescanB, &runB, &undoB, &editB, &importB }) addAndMakeVisible (b);
            importB.setButtonText (String (juce::CharPointer_UTF8 ("Import from repo\xe2\x80\xa6")));
            importB.setColour (TextButton::buttonColourId, P().accent);
            importB.onClick = [this]
            {
                auto* ip = new ScriptsImport::ImportPanel();
                ip->onAdded = [safe = SafePointer<ScriptsPanel> (this)] { if (safe != nullptr) safe->rescan(); };
                showToolWindow ("Import scripts from a repository", ip, this, false, nullptr);
            };
            openB.setButtonText ("Open folder"); rescanB.setButtonText ("Rescan");
            runB.setButtonText ("Run"); undoB.setButtonText ("Undo"); editB.setButtonText ("Edit");
            openB.onClick = [] { MaxScriptApp::folder().revealToUser(); };
            rescanB.onClick = [this] { rescan(); };
            runB.onClick = [this] { runRow (list.getSelectedRow()); };
            undoB.onClick = [this] { undoLast(); };
            editB.onClick = [this] { if (auto* s = selected()) File (String (s->path)).startAsProcess(); };
            runB.setColour (TextButton::buttonColourId, P().accent);
            addAndMakeVisible (search); addAndMakeVisible (list); addAndMakeVisible (view);
            list.setRowHeight (58); list.setColour (ListBox::backgroundColourId, P().bg2);
            setSize (900, 590);
            rescan();
            if (current() == this && wantSelect().isNotEmpty()) { selectByName (wantSelect()); wantSelect() = {}; }
        }
        ~ScriptsPanel() override { if (current() == this) current() = nullptr; }

        // a script just saved (by Max AI): list it, select it, so the user reads it and presses Run
        void selectByName (const String& name)
        {
            rescan(); search.clear(); refilter();
            for (size_t i = 0; i < shown.size(); ++i)
                if (String (store.library.scripts()[(size_t) shown[i]].name) == name) { list.selectRow ((int) i); break; }
        }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().line); g.drawVerticalLine (leftW, (float) topH, (float) getHeight());
            g.drawHorizontalLine (topH - 1, 0.0f, (float) getWidth());
            // the note under the list: how many copies are hidden, never deleted
            if (! noteR.isEmpty())
            {
                const auto r = noteR.toFloat();
                g.setColour (P().green.withAlpha (0.12f)); g.fillRoundedRectangle (r, 10.0f);
                g.setColour (P().green.withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
                g.setFont (FontOptions (UI::fs (12.0f)));
                auto in = noteR.reduced (12, 8);
                g.setColour (P().text2);
                g.drawFittedText (noteText(), in.withTrimmedBottom (18), Justification::topLeft, 3);
                g.setColour (P().green); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
                g.drawText (showCopies ? "Back to the scripts" : "Show the copies", in.removeFromBottom (16), Justification::centredLeft);
            }
            // right side: the chosen script's name, then (below the source) the result of the last run
            auto right = Rectangle<int> (leftW + 1, topH, getWidth() - leftW - 1, 52);
            g.setColour (P().line); g.drawHorizontalLine (right.getBottom() - 1, (float) right.getX(), (float) right.getRight());
            if (auto* s = selected())
            {
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (15.0f), Font::bold));
                g.drawText (String (s->title), right.reduced (16, 0).withWidth (330), Justification::centredLeft, true);
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText (File (String (s->path)).getFileName() + "  -  no other copy is listed", right.reduced (16, 0).withTrimmedLeft (340).withTrimmedRight (70), Justification::centredLeft, true);
            }
            else if (! showCopies && getNumRows() == 0)
            {
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (13.0f)));
                g.drawText ("No script here yet. Put .lua files in the folder (Open folder), then Rescan.", right.reduced (16, 0), Justification::centredLeft);
            }
            auto out = outR;
            g.setColour (P().bg3); g.fillRect (out);
            g.setColour (P().line); g.drawHorizontalLine (out.getY(), (float) out.getX(), (float) out.getRight());
            if (result.isNotEmpty())
            {
                auto line = out.reduced (16, 10).removeFromTop (22);
                const auto c = lastOk ? P().green : P().red;
                g.setColour (c); g.fillEllipse ((float) line.getX(), (float) line.getY() + 3.0f, 16.0f, 16.0f);
                g.setColour (Colours::black.withAlpha (0.8f)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                g.drawText (lastOk ? "ok" : "!", Rectangle<int> (line.getX(), line.getY() + 3, 16, 16), Justification::centred);
                g.setColour (lastOk ? P().green.brighter (0.4f) : P().red.brighter (0.3f)); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
                g.drawText (lastOk ? "Done" : "Failed", line.withTrimmedLeft (24).withWidth (70), Justification::centredLeft);
                g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText (lastOk ? (lastChanged ? "one undo step (\"Script: " + lastName + "\")" : String ("nothing was changed")) : String(),
                            line.withTrimmedLeft (84).withTrimmedRight (170), Justification::centredLeft, true);
                g.setColour (P().text2); g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (12.0f), Font::plain));
                g.drawFittedText (result, out.reduced (16, 10).withTrimmedTop (28), Justification::topLeft, 3);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto top = r.removeFromTop (topH).reduced (12, 10);
            editB.setBounds (0, 0, 0, 0);
            importB.setBounds (top.removeFromRight (150)); top.removeFromRight (8);
            rescanB.setBounds (top.removeFromRight (80)); top.removeFromRight (8);
            openB.setBounds (top.removeFromRight (104)); top.removeFromRight (8);
            search.setBounds (top);
            auto left = r.removeFromLeft (leftW);
            const bool note = hiddenCount() > 0;
            noteR = note ? left.removeFromBottom (92).reduced (10) : Rectangle<int>();
            list.setBounds (left);
            auto right = r.withTrimmedLeft (1);
            right.removeFromTop (52);
            outR = right.removeFromBottom (112);
            view.setBounds (right);
            editB.setBounds (Rectangle<int> (getWidth() - 76, topH + 12, 62, 28));
            undoB.setBounds (Rectangle<int> (outR.getRight() - 154, outR.getY() + 8, 66, 28));
            runB.setBounds (Rectangle<int> (outR.getRight() - 80, outR.getY() + 8, 66, 28));
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (! noteR.isEmpty() && noteR.contains (e.getPosition()) && e.getPosition().y > noteR.getBottom() - 30)
            { showCopies = ! showCopies; list.updateContent(); list.repaint(); repaint(); }
        }

    private:
        Project& project;
        MaxScriptApp::Store store;
        ListBox list; SourceView view;
        TextEditor search; TextButton openB, rescanB, runB, undoB, editB, importB;
        std::vector<int> shown;                       // library indices after the search
        bool showCopies = false, lastOk = false, lastChanged = false;
        String result, lastName;
        Rectangle<int> noteR, outR;
        static constexpr int topH = 52, leftW = 400;

        int hiddenCount() const { return store.report.duplicates + store.report.sameAsBuiltin + store.report.broken; }
        String noteText() const
        {
            return String (hiddenCount()) + (store.report.broken > 0 ? " files not listed. " : " copies hidden. ")
                 + String (store.report.files) + " files, " + String ((int) store.library.scripts().size()) + " scripts: the same function is listed once, whatever the file name or comments. Nothing was deleted or moved.";
        }
        const maxscript::Script* selected() const
        {
            const int row = list.getSelectedRow();
            if (showCopies || row < 0 || row >= (int) shown.size()) return nullptr;
            return &store.library.scripts()[(size_t) shown[(size_t) row]];
        }
        void rescan()
        {
            store.rescan(); showCopies = false; result = {};
            refilter(); resized(); repaint();
        }
        void refilter()
        {
            shown.clear();
            const auto q = search.getText().trim().toLowerCase();
            int i = 0;
            for (auto& s : store.library.scripts())
            {
                if (q.isEmpty() || String (s.title).toLowerCase().contains (q) || String (s.name).toLowerCase().contains (q) || String (s.description).toLowerCase().contains (q)) shown.push_back (i);
                ++i;
            }
            list.updateContent(); list.repaint();
            if (! shown.empty()) list.selectRow (0); else showSelected();
            repaint();
        }
        void showSelected()
        {
            if (auto* s = selected()) view.setText (String (s->source)); else view.setText ({});
            runB.setEnabled (selected() != nullptr); editB.setEnabled (selected() != nullptr && String (selected()->path).isNotEmpty());
            editB.setVisible (selected() != nullptr);
            repaint();
        }
        void runRow (int row)
        {
            if (row < 0 || row >= (int) shown.size() || showCopies) return;
            const auto& s = store.library.scripts()[(size_t) shown[(size_t) row]];
            const auto o = MaxScriptApp::runNamed (store, String (s.name), project.getEdit());
            lastOk = o.ok; lastChanged = o.ok && o.changed; lastName = String (s.name); result = o.text;
            undoB.setEnabled (lastChanged);
            repaint();
        }
        void undoLast()
        {
            if (! lastChanged) return;
            project.getEdit().getUndoManager().undo();
            lastChanged = false; result = "Undone: " + lastName; lastOk = true; undoB.setEnabled (false); repaint();
        }

        // --- the list ---
        int getNumRows() override { return showCopies ? store.report.lines.size() : (int) shown.size(); }
        void selectedRowsChanged (int) override { showSelected(); }
        void listBoxItemClicked (int row, const MouseEvent& e) override { if (! showCopies && e.x > list.getWidth() - 80) runRow (row); }
        void listBoxItemDoubleClicked (int row, const MouseEvent&) override { runRow (row); }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
        {
            if (showCopies)
            {
                if (row >= store.report.lines.size()) return;
                g.setColour (P().line); g.drawHorizontalLine (h - 1, 0.0f, (float) w);
                g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawFittedText (String (store.report.lines[(int) row]), 14, 4, w - 28, h - 8, Justification::centredLeft, 2);
                return;
            }
            if (row >= (int) shown.size()) return;
            const auto& s = store.library.scripts()[(size_t) shown[(size_t) row]];
            if (sel)
            {
                g.setGradientFill (ColourGradient (P().accent.withAlpha (0.30f), 0.0f, 0.0f, P().accent2.withAlpha (0.14f), (float) w, 0.0f, false));
                g.fillRect (0, 0, w, h);
                g.setColour (P().accent); g.fillRect (0, 0, 3, h);
            }
            g.setColour (P().line); g.drawHorizontalLine (h - 1, 0.0f, (float) w);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (String (s.title), 14, 8, w - 100, 18, Justification::centredLeft, true);
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (s.description.empty() ? String ("-") : String (s.description), 14, 26, w - 100, 16, Justification::centredLeft, true);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            const auto rel = String (s.path).replace (MaxScriptApp::folder().getFullPathName(), "").trimCharactersAtStart ("/\\");
            g.drawText (rel.isEmpty() ? String (s.name) : rel, 14, 40, w - 100, 14, Justification::centredLeft, true);
            auto pill = Rectangle<float> ((float) w - 66.0f, ((float) h - 24.0f) * 0.5f, 52.0f, 24.0f);
            g.setColour (P().accent.withAlpha (0.2f)); g.fillRoundedRectangle (pill, 6.0f);
            g.setColour (P().accent.withAlpha (0.7f)); g.drawRoundedRectangle (pill.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (P().accent.brighter (0.5f)); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Run", pill, Justification::centred);
        }
    };
}
