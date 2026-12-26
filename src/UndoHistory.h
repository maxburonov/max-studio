#pragma once
// included from Main.cpp

//==============================================================================
// Undo History (Option+Z): every change of the project in order; click a line to go back (or forward)
// to that point. Lines after the current point are the ones Redo would bring back (shown dimmed).
class UndoHistoryPanel : public Component, private ListBoxModel, private ChangeListener
{
public:
    explicit UndoHistoryPanel (Project& p) : project (p), um (p.getEdit().getUndoManager())
    {
        um.addChangeListener (this);
        list.setModel (this);
        list.setRowHeight (24);
        list.setColour (ListBox::backgroundColourId, P().bg1);
        addAndMakeVisible (list);
        for (auto* b : { &undoB, &redoB, &clearB }) addAndMakeVisible (b);
        // (2026-12-26, session-6) not under a recording: the track being recorded could go with its take
        undoB.onClick = [this] { if (! project.getEdit().getTransport().isRecording()) { project.getEdit().undo(); project.dropGoneClips(); } };
        redoB.onClick = [this] { if (! project.getEdit().getTransport().isRecording()) { project.getEdit().redo(); project.dropGoneClips(); } };
        clearB.setTooltip ("Forget the history (frees memory; it can't be undone)");
        clearB.onClick = [this] { um.clearUndoHistory(); };
        refresh();
        setSize (360, 480);
    }
    ~UndoHistoryPanel() override { um.removeChangeListener (this); }

    void paint (Graphics& g) override { g.fillAll (P().bg2); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto b = r.removeFromBottom (28); r.removeFromBottom (8);
        list.setBounds (r);
        undoB.setBounds (b.removeFromLeft (80)); b.removeFromLeft (6);
        redoB.setBounds (b.removeFromLeft (80));
        clearB.setBounds (b.removeFromRight (110));
    }

    int getNumRows() override { return rows.size(); }

    void paintListBoxItem (int row, Graphics& g, int w, int h, bool) override
    {
        if (! isPositiveAndBelow (row, rows.size())) return;
        const bool now = row == current, future = row > current;
        if (now) { g.setColour (P().accent.withAlpha (0.28f)); g.fillRect (0, 0, w, h); }
        g.setColour (future ? P().text3 : P().text);
        g.setFont (FontOptions (UI::fs (12.5f), now ? Font::bold : Font::plain));
        g.drawText (rows[row], 30, 0, w - 40, h, Justification::centredLeft, true);
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText (row == 0 ? String() : String (row), 0, 0, 24, h, Justification::centredRight);
        if (now) { g.setColour (P().accent); g.fillRect (0, 3, 3, h - 6); }
    }

    void listBoxItemClicked (int row, const MouseEvent&) override { goTo (row); }
    void returnKeyPressed (int row) override { goTo (row); }

    // number of lines and the current one (for the self-test)
    int numRows() const { return rows.size(); }
    int currentRow() const { return current; }

    void goTo (int row)
    {
        if (! isPositiveAndBelow (row, rows.size())) return;
        if (project.getEdit().getTransport().isRecording()) return;
        busy = true;
        for (int i = current; i > row; --i) if (! um.undo()) break;
        for (int i = current; i < row; ++i) if (! um.redo()) break;
        busy = false;
        project.dropGoneClips();
        refresh();
    }

private:
    Project& project;
    UndoManager& um;
    ListBox list;
    StringArray rows;
    int current = 0;
    bool busy = false;
    UI::FlatButton undoB { "Undo" }, redoB { "Redo" }, clearB { "Clear history" };

    static String nameOf (const String& s) { return s.trim().isEmpty() ? String ("Change") : s.trim(); }

    void refresh()
    {
        rows.clear();
        rows.add ("Project opened");
        auto undo = um.getUndoDescriptions();          // most recent first
        for (int i = undo.size(); --i >= 0;) rows.add (nameOf (undo[i]));
        current = rows.size() - 1;
        for (auto& r : um.getRedoDescriptions()) rows.add (nameOf (r));
        list.updateContent();
        list.repaint();
        list.scrollToEnsureRowIsOnscreen (current);
        undoB.setEnabled (um.canUndo());
        redoB.setEnabled (um.canRedo());
    }

    void changeListenerCallback (ChangeBroadcaster*) override { if (! busy) refresh(); }
};

// one window at a time; closed when another project is opened (its history belongs to the old one)
struct UndoHistoryWindow
{
    static Component::SafePointer<Component>& window() { static Component::SafePointer<Component> w; return w; }

    // (2026-12-26, session-33) a tool window: the arrange beside it works on while it is open (it was modal)
    static void toggle (Project& p, Component* parent, KeyListener* keys)
    {
        if (auto* w = window().getComponent()) { delete w; return; }
        auto* panel = new UndoHistoryPanel (p);
        showToolWindow ("Undo History", panel, parent, true, keys);
        window() = panel->getTopLevelComponent();
        if (auto* w = window().getComponent()) w->setAlwaysOnTop (true);
    }

    static void close() { if (auto* w = window().getComponent()) delete w; }
};
