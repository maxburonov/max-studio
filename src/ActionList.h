#pragma once
#include "Dialogs.h"
#include "ActionIds.h"

//==============================================================================
// Action List: every command in one searchable list. Run it, give it a
// shortcut, remove shortcuts, or import a key map exported from another DAW
// (KEY-line key map files, or an exported shortcut list as HTML / text).
namespace KeyImport
{
    // "Cmd+Opt+Shift+M", "NumPad /", "Page Up", "F12", "'" ...
    inline KeyPress parseKeyText (String s)
    {
        s = s.trim();
        int mods = 0;
        for (bool again = true; again;)
        {
            again = false;
            for (auto [name, flag] : { std::pair<const char*, int> { "Cmd+", ModifierKeys::commandModifier },
                                       { "Opt+", ModifierKeys::altModifier }, { "Alt+", ModifierKeys::altModifier },
                                       { "Shift+", ModifierKeys::shiftModifier },
                                       { "Control+", ModifierKeys::ctrlModifier }, { "Ctrl+", ModifierKeys::ctrlModifier },
                                       { "Win+", ModifierKeys::ctrlModifier } })
                if (s.length() > (int) strlen (name) && s.startsWithIgnoreCase (name))
                {
                    mods |= flag; s = s.substring ((int) strlen (name)); again = true;
                }
        }
        const ModifierKeys m (mods);
        auto k = s.toLowerCase();
        struct N { const char* n; int code; };
        static const N named[] = {
            { "space", KeyPress::spaceKey }, { "delete", KeyPress::deleteKey }, { "backspace", KeyPress::backspaceKey },
            { "return", KeyPress::returnKey }, { "enter", KeyPress::returnKey }, { "tab", KeyPress::tabKey },
            { "esc", KeyPress::escapeKey }, { "escape", KeyPress::escapeKey }, { "home", KeyPress::homeKey },
            { "end", KeyPress::endKey }, { "page up", KeyPress::pageUpKey }, { "page down", KeyPress::pageDownKey },
            { "insert", KeyPress::insertKey }, { "left", KeyPress::leftKey }, { "right", KeyPress::rightKey },
            { "up", KeyPress::upKey }, { "down", KeyPress::downKey },
            { "numpad /", KeyPress::numberPadDivide }, { "numpad *", KeyPress::numberPadMultiply },
            { "numpad -", KeyPress::numberPadSubtract }, { "numpad +", KeyPress::numberPadAdd },
            { "numpad .", KeyPress::numberPadDecimalPoint }, { "numpad enter", KeyPress::returnKey } };
        for (auto& n : named) if (k == n.n) return KeyPress (n.code, m, 0);
        if (k.startsWith ("numpad ") && k.length() == 8 && CharacterFunctions::isDigit (k[7]))
            return KeyPress (KeyPress::numberPad0 + (k[7] - '0'), m, 0);
        if (k.startsWith ("f") && k.length() <= 3 && k.substring (1).containsOnly ("0123456789"))
        {
            auto n = k.substring (1).getIntValue();
            if (n >= 1 && n <= 19) return KeyPress (KeyPress::F1Key + (n - 1), m, 0);
        }
        if (k.length() == 1 && k[0] > 32 && k[0] < 127) return KeyPress ((int) k[0], m, 0);
        return {};
    }

    // (2026-12-26, commands-24) the words of a search box; "cmd + k" is one word
    inline StringArray searchWords (const String& text)
    {
        auto w = StringArray::fromTokens (text.toLowerCase().replace (" + ", "+"), " ", {});
        w.removeEmptyStrings();
        return w;
    }
    // a word typed as a shortcut, in any order and with any of the usual names: "cmd+shift+k", "opt+w", "alt+w", "f7", "shift"
    inline bool matchesKeys (const Array<KeyPress>& keys, const String& word)
    {
        int flags = 0;
        String key;
        auto parts = StringArray::fromTokens (word.endsWith ("++") ? word.dropLastCharacters (2) : word, "+", {});
        if (word.endsWith ("++")) key = "+";
        for (auto& p : parts)
        {
            if (p == "cmd" || p == "command")      flags |= ModifierKeys::commandModifier;
            else if (p == "opt" || p == "option" || p == "alt") flags |= ModifierKeys::altModifier;
            else if (p == "ctrl" || p == "control") flags |= ModifierKeys::ctrlModifier;
            else if (p == "shift")                 flags |= ModifierKeys::shiftModifier;
            else if (p.isNotEmpty())               key = p;
        }
        if (key.isEmpty() && flags == 0) return false;
        if (flags == 0 && key.length() == 1) return false;                  // (a letter: part of a name)
        int code = 0;
        if (key.isNotEmpty())
        {
            const auto name = key == "spacebar" ? String ("space") : key == "pageup" ? String ("page up") : key == "pagedown" ? String ("page down") : key;
            code = parseKeyText (name).getKeyCode();
            if (code == 0) return false;
        }
        auto low = [] (int c) { return c < 128 ? (int) CharacterFunctions::toLowerCase ((juce_wchar) c) : c; };
        for (auto& k : keys)
        {
            const int have = k.getModifiers().getRawFlags() & ModifierKeys::allKeyboardModifiers;
            if (key.isEmpty() ? (have & flags) == flags : have == flags && low (k.getKeyCode()) == low (code)) return true;
        }
        return false;
    }

    // KEY <flags> <key> <action> <section>; flags follow the Windows accelerator bits.
    inline KeyPress parseKeyLine (int flags, int key)
    {
        int mods = 0;
        if (flags & 4)  mods |= ModifierKeys::shiftModifier;
        if (flags & 8)  mods |= ModifierKeys::commandModifier;
        if (flags & 16) mods |= ModifierKeys::altModifier;
        if (flags & 32) mods |= ModifierKeys::ctrlModifier;
        const ModifierKeys m (mods);
        if ((flags & 1) == 0)   // plain character
            return key > 32 && key < 127 ? KeyPress (CharacterFunctions::toLowerCase ((juce_wchar) key), m, 0) : KeyPress();
        switch (key)
        {
            case 8: return KeyPress (KeyPress::backspaceKey, m, 0);
            case 9: return KeyPress (KeyPress::tabKey, m, 0);
            case 13: return KeyPress (KeyPress::returnKey, m, 0);
            case 27: return KeyPress (KeyPress::escapeKey, m, 0);
            case 32: return KeyPress (KeyPress::spaceKey, m, 0);
            case 33: return KeyPress (KeyPress::pageUpKey, m, 0);
            case 34: return KeyPress (KeyPress::pageDownKey, m, 0);
            case 35: return KeyPress (KeyPress::endKey, m, 0);
            case 36: return KeyPress (KeyPress::homeKey, m, 0);
            case 37: return KeyPress (KeyPress::leftKey, m, 0);
            case 38: return KeyPress (KeyPress::upKey, m, 0);
            case 39: return KeyPress (KeyPress::rightKey, m, 0);
            case 40: return KeyPress (KeyPress::downKey, m, 0);
            case 45: return KeyPress (KeyPress::insertKey, m, 0);
            case 46: return KeyPress (KeyPress::deleteKey, m, 0);
            case 106: return KeyPress (KeyPress::numberPadMultiply, m, 0);
            case 107: return KeyPress (KeyPress::numberPadAdd, m, 0);
            case 109: return KeyPress (KeyPress::numberPadSubtract, m, 0);
            case 110: return KeyPress (KeyPress::numberPadDecimalPoint, m, 0);
            case 111: return KeyPress (KeyPress::numberPadDivide, m, 0);
            case 186: return KeyPress (';', m, 0);
            case 187: return KeyPress ('=', m, 0);
            case 188: return KeyPress (',', m, 0);
            case 189: return KeyPress ('-', m, 0);
            case 190: return KeyPress ('.', m, 0);
            case 191: return KeyPress ('/', m, 0);
            case 219: return KeyPress ('[', m, 0);
            case 220: return KeyPress ('\\', m, 0);
            case 221: return KeyPress (']', m, 0);
            case 222: return KeyPress ('\'', m, 0);
            default: break;
        }
        if (key >= 96 && key <= 105) return KeyPress (KeyPress::numberPad0 + (key - 96), m, 0);
        if (key >= 112 && key <= 130) return KeyPress (KeyPress::F1Key + (key - 112), m, 0);
        if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
            return KeyPress (CharacterFunctions::toLowerCase ((juce_wchar) key), m, 0);
        return {};
    }

    struct Entry { KeyPress key; String action; };

    // Reads every main-section binding from a key map file.
    inline Array<Entry> readFile (const File& f)
    {
        Array<Entry> out;
        auto text = f.loadFileAsString();
        if (text.contains ("KEY "))
        {
            for (auto line : StringArray::fromLines (text))
            {
                auto t = StringArray::fromTokens (line.trim(), " \t", "\"");
                if (t.size() >= 5 && t[0] == "KEY" && t[4].getIntValue() == 0)
                    if (auto k = parseKeyLine (t[1].getIntValue(), t[2].getIntValue()); k.isValid())
                        out.add ({ k, "#" + t[3] });
            }
            return out;
        }
        auto addRow = [&] (StringArray cells)
        {
            cells.trim(); cells.removeEmptyStrings();
            if (cells.size() < 3 || ! cells[0].equalsIgnoreCase ("Main")) return;
            if (auto k = parseKeyText (cells[1]); k.isValid()) out.add ({ k, cells[2] });
        };
        if (text.containsIgnoreCase ("<td"))
        {
            auto all = text.replace ("<TR", "<tr").replace ("<TD", "<td");
            int pos = 0;
            while ((pos = all.indexOf (pos, "<tr")) >= 0)
            {
                auto end = all.indexOf (pos + 3, "<tr");
                auto row = all.substring (pos, end < 0 ? all.length() : end);
                StringArray cells;
                for (int c = row.indexOf ("<td"); c >= 0; c = row.indexOf (c + 3, "<td"))
                {
                    auto start = row.indexOf (c, ">") + 1;
                    auto stop = row.indexOf (start, "<");
                    cells.add (row.substring (start, stop < 0 ? row.length() : stop)
                                  .replace ("&amp;", "&").replace ("&lt;", "<").replace ("&gt;", ">").replace ("&quot;", "\"").replace ("&#39;", "'"));
                }
                addRow (cells);
                if (end < 0) break;
                pos = end;
            }
            return out;
        }
        for (auto line : StringArray::fromLines (text))
            addRow (StringArray::fromTokens (line, "\t", "\""));
        return out;
    }
}

//==============================================================================
// (307) shortcuts that work only in one place (one DAW keeps a key map per section): the same key can do one thing in
// the arrange and another in the piano roll. Kept apart from the app-wide map; a key here wins over an app-wide key
// while the keyboard (or, when nothing in particular has it, the mouse) is in that place.
namespace ContextKeys
{
    enum { everywhere = 0, arrange = 1, piano = 2, audio = 3, mixer = 4 };
    inline StringArray names() { return { "Everywhere", "Arrange", "Piano Roll", "Audio Editor", "Mixer" }; }

    struct Entry { int ctx; KeyPress key; CommandID id; };
    inline std::vector<Entry>& all() { static std::vector<Entry> v; return v; }

    inline void save()
    {
        StringArray lines;
        for (auto& e : all()) lines.add (String (e.ctx) + "\t" + e.key.getTextDescription() + "\t" + String (e.id));
        Settings::get().setValue ("contextKeys", lines.joinIntoString ("\n"));
    }
    inline void load()
    {
        all().clear();
        for (auto& l : StringArray::fromLines (Settings::get().getValue ("contextKeys")))
        {
            auto p = StringArray::fromTokens (l, "\t", {});
            if (p.size() < 3) continue;
            auto k = KeyPress::createFromDescription (p[1]);
            if (k.isValid()) all().push_back ({ jlimit (1, 4, p[0].getIntValue()), k, p[2].getIntValue() });
        }
    }
    inline void set (int ctx, const KeyPress& k, CommandID id)
    {
        auto& v = all();
        v.erase (std::remove_if (v.begin(), v.end(), [&] (const Entry& e) { return e.ctx == ctx && e.key == k; }), v.end());
        v.push_back ({ ctx, k, id });
        save();
    }
    inline void clearCommand (CommandID id)
    {
        auto& v = all();
        v.erase (std::remove_if (v.begin(), v.end(), [&] (const Entry& e) { return e.id == id; }), v.end());
        save();
    }
    inline void clearAll() { all().clear(); save(); }
    inline CommandID find (int ctx, const KeyPress& k)
    {
        for (auto& e : all()) if (e.ctx == ctx && e.key == k) return e.id;
        return 0;
    }
    inline StringArray textFor (CommandID id)
    {
        StringArray s;
        for (auto& e : all()) if (e.id == id) s.add (UI::keyText (e.key) + " (" + names()[e.ctx] + ")");
        return s;
    }

    inline Array<KeyPress> keysFor (CommandID id)
    {
        Array<KeyPress> k;
        for (auto& e : all()) if (e.id == id) k.add (e.key);
        return k;
    }

    // which place a component is in (set by the main window, which knows its editors)
    inline std::function<int (Component*)> contextOf;

    // added to the main window after the app-wide key map, so it is asked first
    struct Listener : public KeyListener
    {
        ApplicationCommandManager* commands = nullptr;
        bool keyPressed (const KeyPress& k, Component* origin) override
        {
            if (k.getKeyCode() == KeyPress::escapeKey && k.getModifiers().isAnyModifierKeyDown() && HeldDrag::escape()) return true;       // (2026-12-26, app-2-9) Esc in an Option-drag
            if (commands == nullptr || all().empty() || ! contextOf) return false;
            auto* focus = Component::getCurrentlyFocusedComponent();
            if (dynamic_cast<TextEditor*> (focus) != nullptr) return false;           // typing
            int ctx = contextOf (focus != nullptr ? focus : origin);
            if (ctx == arrange)                                                       // nothing in particular has the keyboard: where the mouse is
                if (auto* under = Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
                    ctx = contextOf (under);
            if (auto id = find (ctx, k)) { commands->invokeDirectly (id, true); return true; }
            return false;
        }
    };
}

//==============================================================================
class ActionList : public Component, private ListBoxModel, private ChangeListener
{
public:
    // importTable maps an imported action name (or "#id") to a command.
    ActionList (ApplicationCommandManager& cm, std::map<String, CommandID> importTable)
        : commands (cm), table (std::move (importTable))
    {
        arrowKeys.owner = this;
        addAndMakeVisible (search);
        search.setTextToShowWhenEmpty ("Search actions or shortcuts", P().text3); UI::styleField (search);
        search.onTextChange = [this] { rebuild(); };
        search.onReturnKey = [this] { run(); };
        search.addKeyListener (&arrowKeys);
        addAndMakeVisible (list);
        list.setModel (this);
        list.setRowHeight (24);
        for (auto* b : { &runB, &addB, &removeB, &importB, &resetB, &customB }) addAndMakeVisible (b);
        whereBox.addItemList (ContextKeys::names(), 1);
        whereBox.setSelectedItemIndex (0, dontSendNotification);
        whereBox.setTooltip ("Where a new shortcut works: everywhere, or only in one place (then the same key can do something else elsewhere)");
        addAndMakeVisible (whereBox);
        customB.setTooltip ("Make a new action out of several actions (runs them one after another)");
        customB.onClick = [] { if (onNewCustomAction) onNewCustomAction(); };
        runB.onClick = [this] { run(); };
        addB.onClick = [this] { captureShortcut(); };
        removeB.onClick = [this]
        {
            if (auto id = selected())
            {
                commands.getKeyMappings()->clearAllKeyPresses (id);
                ContextKeys::clearCommand (id);
                commands.getKeyMappings()->sendChangeMessage();       // (the shortcut sheet, when it is open)
                rebuild();
                setStatus ("Shortcuts removed from \"" + commands.getNameOfCommand (id) + "\"");
            }
        };
        importB.onClick = [this] { importKeyMap(); };
        addAndMakeVisible (exportB);
        exportB.onClick = [this] { exportKeyMap(); };
        resetB.onClick = [this]
        {
            // (2026-12-26, commands-18) asked first: there is no way back but an exported key map
            AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Reset all shortcuts?",
                                          "Your own shortcuts are replaced by the standard ones. Export keeps a copy of yours.", "Reset", "Cancel", this,
                ModalCallbackFunction::create ([sp = SafePointer<ActionList> (this)] (int r)
                {
                    if (r == 0 || sp == nullptr) return;
                    sp->commands.getKeyMappings()->resetToDefaultMappings();
                    ContextKeys::clearAll();
                    sp->rebuild();
                    sp->setStatus ("All shortcuts reset to defaults");
                }));
        };
        commands.getKeyMappings()->addChangeListener (this);
        rebuild();
        setSize (1040, 560);
    }

    ~ActionList() override { commands.getKeyMappings()->removeChangeListener (this); }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg2);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText ("CATEGORY", headerRow.withWidth (100).withTrimmedLeft (8), Justification::centredLeft);
        g.drawText ("ACTION", headerRow.withTrimmedLeft (110), Justification::centredLeft);
        g.drawText ("SHORTCUT", headerRow.withTrimmedRight (8), Justification::centredRight);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (status.isNotEmpty() ? status : String (ids.size()) + " actions", statusRow, Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        search.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        headerRow = r.removeFromTop (18);
        auto bottom = r.removeFromBottom (30);
        statusRow = r.removeFromBottom (22);
        list.setBounds (r);
        runB.setBounds (bottom.removeFromLeft (70)); bottom.removeFromLeft (6);
        addB.setBounds (bottom.removeFromLeft (120)); bottom.removeFromLeft (6);
        removeB.setBounds (bottom.removeFromLeft (130)); bottom.removeFromLeft (6);
        whereBox.setBounds (bottom.removeFromLeft (140)); bottom.removeFromLeft (6);
        customB.setBounds (bottom.removeFromLeft (150));
        resetB.setBounds (bottom.removeFromRight (120)); bottom.removeFromRight (6);
        importB.setBounds (bottom.removeFromRight (150)); bottom.removeFromRight (6);
        exportB.setBounds (bottom.removeFromRight (120));
    }

    bool keyPressed (const KeyPress& k) override
    {
        if (k == KeyPress::downKey || k == KeyPress::upKey)
        {
            auto row = jlimit (0, jmax (0, ids.size() - 1), list.getSelectedRow() + (k == KeyPress::downKey ? 1 : -1));
            list.selectRow (row);
            return true;
        }
        return false;
    }

private:
    ApplicationCommandManager& commands;
    std::map<String, CommandID> table;
    TextEditor search;
    // opens ready to type: the search box has the keyboard; Up / Down in it walk the list
    void parentHierarchyChanged() override { MessageManager::callAsync ([sp = SafePointer<ActionList> (this)] { if (sp != nullptr) sp->search.grabKeyboardFocus(); }); }
    struct ArrowKeys : public KeyListener
    {
        ActionList* owner = nullptr;
        bool keyPressed (const KeyPress& k, Component*) override
        {
            if (owner == nullptr) return false;
            auto n = owner->getNumRows();
            if (n == 0) return false;
            auto row = owner->list.getSelectedRow();
            if (k == KeyPress::downKey) { owner->list.selectRow (jmin (n - 1, row + 1)); return true; }
            if (k == KeyPress::upKey)   { owner->list.selectRow (jmax (0, row - 1)); return true; }
            return false;
        }
    } arrowKeys;
    ListBox list;
    UI::FlatButton runB { "Run" }, addB { "Add shortcut" }, removeB { "Remove shortcuts" },
                   importB { String (juce::CharPointer_UTF8 ("Import key map\xe2\x80\xa6")) }, resetB { "Reset defaults" },
               exportB { String (juce::CharPointer_UTF8 ("Export\xe2\x80\xa6")) };
    ComboBox whereBox;
    UI::FlatButton customB { "+ New custom action" };
public:
    static inline std::function<void()> onNewCustomAction;   // several actions in one (set by the main window)
private:
    Array<CommandID> ids;
    Rectangle<int> headerRow, statusRow;
    String status;
    std::unique_ptr<FileChooser> chooser;

    String shortcutText (CommandID id) const
    {
        StringArray s;
        for (auto& k : commands.getKeyMappings()->getKeyPressesAssignedToCommand (id))
            s.add (UI::keyText (k));          // (2026-12-26, design-32: "Ctrl+Shift+S", as the sheet and the menus)
        s.addArray (ContextKeys::textFor (id));
        return s.joinIntoString ("  ");
    }

    void rebuild()
    {
        auto keep = selected();
        ids.clear();
        const auto words = KeyImport::searchWords (search.getText());
        for (auto& cat : commands.getCommandCategories())
            for (auto id : commands.getCommandsInCategory (cat))
            {
                auto hay = (cat + " " + UI::categoryText (cat) + " " + commands.getNameOfCommand (id) + " " + commands.getNameOfCommand (id).removeCharacters ("-") + " " + shortcutText (id)).toLowerCase();
                bool ok = true;
                Array<KeyPress> keys;
                if (! words.isEmpty()) { keys = commands.getKeyMappings()->getKeyPressesAssignedToCommand (id); keys.addArray (ContextKeys::keysFor (id)); }
                for (auto& w : words) if (! hay.contains (w) && ! KeyImport::matchesKeys (keys, w)) { ok = false; break; }
                if (ok) ids.add (id);
            }
        list.updateContent();
        auto row = ids.indexOf (keep);
        list.selectRow (row >= 0 ? row : 0);
        list.repaint();
        repaint();
    }

    CommandID selected() const
    {
        auto r = list.getSelectedRow();
        return isPositiveAndBelow (r, ids.size()) ? ids[r] : 0;
    }

    void setStatus (const String& s) { status = s; repaint(); }

    void run()
    {
        if (auto id = selected())
        {
            setStatus ("Ran \"" + commands.getNameOfCommand (id) + "\"");
            commands.invokeDirectly (id, true);
        }
    }

public:
    // (2026-12-26, commands-29) a key is being caught: the app's key monitor leaves Space, Cmd+S, Cmd+Z ... to the window
    static bool& catching() { static bool b = false; return b; }
private:
    // A small window that waits for the next key combination.
    struct KeyCatcher : public Component
    {
        std::function<void (const KeyPress&)> onKey;
        KeyPress current;
        KeyCatcher() { catching() = true; setWantsKeyboardFocus (true); setSize (320, 110); }
        ~KeyCatcher() override { catching() = false; }
        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Press the key combination, then Return", getLocalBounds().removeFromTop (40), Justification::centred);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (20.0f), Font::bold));
            g.drawText (current.isValid() ? UI::keyText (current) : String ("..."),
                        getLocalBounds().withTrimmedTop (36), Justification::centred);
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::returnKey && current.isValid())
            {
                if (onKey) onKey (current);
                if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0);
                return true;
            }
            current = k; repaint();
            return true;
        }
        void visibilityChanged() override { if (isShowing()) grabKeyboardFocus(); }
        void parentHierarchyChanged() override { MessageManager::callAsync ([sp = SafePointer<Component> (this)] { if (sp) sp->grabKeyboardFocus(); }); }
    };

    void captureShortcut()
    {
        auto id = selected();
        if (id == 0) return;
        auto* kc = new KeyCatcher();
        const int where = jmax (0, whereBox.getSelectedItemIndex());
        kc->onKey = [this, id, where] (const KeyPress& k)
        {
            if (where == ContextKeys::everywhere) { assign (id, k, true); return; }
            ContextKeys::set (where, k, id);
            commands.getKeyMappings()->sendChangeMessage();
            rebuild();
            setStatus (UI::keyText (k) + "  ->  " + commands.getNameOfCommand (id) + "  (only in the " + ContextKeys::names()[where] + ")");
        };
        DialogWindow::LaunchOptions o;
        o.dialogTitle = "Shortcut for " + commands.getNameOfCommand (id);
        o.dialogBackgroundColour = P().bg2;
        o.escapeKeyTriggersCloseButton = false;
        o.useNativeTitleBar = true;
        o.componentToCentreAround = this;
        o.content.setOwned (kc);
        o.launchAsync();
    }

    // Assigns a key, taking it away from any command that already had it.
    void assign (CommandID id, const KeyPress& k, bool report)
    {
        if (k == KeyPress ('q', ModifierKeys::commandModifier, 0)) return;   // Quit stays reserved
        auto* km = commands.getKeyMappings();
        auto previous = km->findCommandForKeyPress (k);
        if (previous != 0 && previous != id) km->removeKeyPress (k);
        km->addKeyPress (id, k);
        if (report)
            setStatus (UI::keyText (k) + "  ->  " + commands.getNameOfCommand (id)
                       + (previous != 0 && previous != id ? "  (taken from \"" + commands.getNameOfCommand (previous) + "\")" : String()));
    }

    // (302) the shortcuts as a file, to keep or take to another Mac (Import reads it back)
    void exportKeyMap()
    {
        chooser = std::make_unique<FileChooser> ("Export the key map", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Max Studio key map.xml"), "*.xml");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File() || commands.getKeyMappings() == nullptr) return;
            if (auto xml = commands.getKeyMappings()->createXml (false))
            {
                xml->setAttribute ("actionIds", 2);         // (commands-4: the numbers in it are the lasting ones)
                for (auto& en : ContextKeys::all())         // (307) the place-only shortcuts too
                {
                    auto* c = xml->createNewChildElement ("MAXCONTEXT");
                    c->setAttribute ("where", en.ctx); c->setAttribute ("key", en.key.getTextDescription()); c->setAttribute ("command", (int) en.id);
                }
                status = xml->writeTo (f.withFileExtension ("xml")) ? "Key map saved: " + f.getFileName() : "Could not write " + f.getFileName();
            }
            repaint();
        });
    }

    void importKeyMap()
    {
        chooser = std::make_unique<FileChooser> ("Import a key map", File::getSpecialLocation (File::userHomeDirectory),
                                                 "*.xml;*.ini;*.html;*.htm;*.txt;*.csv");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            if (f.hasFileExtension ("xml"))                    // one of ours (Export): taken over as it is
            {
                auto xml = parseXML (f);
                const bool old = xml != nullptr && xml->getIntAttribute ("actionIds", 1) < 2;       // written by 0.1.177 or before
                if (old) ActionIds::fixOldKeyMap (*xml, false);
                if (xml != nullptr && commands.getKeyMappings() != nullptr && commands.getKeyMappings()->restoreFromXml (*xml))
                {
                    ActionIds::ownKeysFirst (*commands.getKeyMappings(), commands, *xml);
                    bool anyContext = false;
                    for (auto* c : xml->getChildWithTagNameIterator ("MAXCONTEXT"))
                    {
                        auto k = KeyPress::createFromDescription (c->getStringAttribute ("key"));
                        if (! anyContext) { ContextKeys::clearAll(); anyContext = true; }
                        const int id = old ? ActionIds::fromOldNumber (c->getIntAttribute ("command")) : c->getIntAttribute ("command");
                        if (k.isValid() && id != 0) ContextKeys::set (jlimit (1, 4, c->getIntAttribute ("where")), k, id);
                    }
                    if (auto x2 = commands.getKeyMappings()->createXml (true)) Settings::get().setValue ("keyMappings", x2.get());
                    status = "Key map imported: " + f.getFileName();
                }
                else status = "Not a Max Studio key map: " + f.getFileName();
                rebuild(); repaint();
                return;
            }
            auto entries = KeyImport::readFile (f);
            int done = 0, skipped = 0;
            for (auto& e : entries)
            {
                auto it = table.find (e.action.toLowerCase());
                if (it == table.end()) { ++skipped; continue; }
                assign (it->second, e.key, false);
                ++done;
            }
            setStatus (entries.isEmpty() ? String ("No shortcuts found in this file")
                                         : "Imported " + String (done) + " shortcuts, " + String (skipped) + " actions have no match here");
        });
    }

    // ListBoxModel
    int getNumRows() override { return ids.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool sel) override
    {
        if (! isPositiveAndBelow (row, ids.size())) return;
        auto& c = P();
        auto id = ids[row];
        if (sel) g.fillAll (c.accent.withAlpha (0.35f));
        else if (row % 2) g.fillAll (c.bg1.brighter (0.03f));
        auto info = commands.getCommandForID (id);
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (info ? UI::categoryText (info->categoryName) : String(), 8, 0, 96, h, Justification::centredLeft, true);
        auto keys = shortcutText (id);
        auto kw = keys.isEmpty() ? 0 : GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f), Font::bold), keys) + 14;
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f)));
        g.drawText (commands.getNameOfCommand (id), 110, 0, w - 120 - kw, h, Justification::centredLeft, true);
        if (kw > 0)
        {
            Rectangle<int> chip (w - kw - 8, 4, kw, h - 8);
            g.setColour (c.bg2.brighter (0.15f)); g.fillRoundedRectangle (chip.toFloat(), 4.0f);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
            g.drawText (keys, chip, Justification::centred);
        }
    }
    void listBoxItemDoubleClicked (int, const MouseEvent&) override { run(); }
    void returnKeyPressed (int) override { run(); }

    void changeListenerCallback (ChangeBroadcaster*) override { rebuild(); }
};
