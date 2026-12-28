#pragma once
// (user 2026-12-27, design/quickfx_v2.png) what Quick FX knows about the selected track: its chain of plug-ins (opened, moved, switched, replaced and
// compared from there), the user's own saved chains, how often each plug-in was used, and the search that finds a name written short.
#include "Session.h"
#include "Tools.h"

//============================================================================== two plug-ins compared in one place (A / B)
// Both stand in the chain with their settings, one of them off; which two belong together is written on them, so it survives saving and closing.
namespace FxCompare
{
    static const Identifier mark ("maxAB");                       // "<pair>:A" / "<pair>:B"
    static const Identifier heard ("maxABheard");                  // (on A, 2026-12-28) B was chosen last: which one comes back when both are off (bypassed)
    inline String pairOf (te::Plugin& p)  { return p.state[mark].toString().upToLastOccurrenceOf (":", false, false); }
    inline bool isB (te::Plugin& p)       { return p.state[mark].toString().endsWith (":B"); }

    struct Pair { te::Plugin::Ptr a, b; bool valid() const { return a != nullptr && b != nullptr; } te::Plugin::Ptr active() const { return b != nullptr && (b->isEnabled() || (! a->isEnabled() && (bool) a->state.getProperty (heard, true))) ? b : a; } };
    inline Pair find (te::PluginList& list, const String& id)
    {
        Pair r;
        if (id.isEmpty()) return r;
        for (auto p : list.getPlugins()) if (pairOf (*p) == id) (isB (*p) ? r.b : r.a) = p;
        return r;
    }
    inline Pair of (te::Plugin& p) { auto* l = p.getOwnerList(); return l == nullptr ? Pair() : find (*l, pairOf (p)); }

    inline void choose (const Pair& x, bool b)
    {
        if (! x.valid()) return;
        x.a->edit.getUndoManager().beginNewTransaction (b ? "Hear B" : "Hear A");
        x.a->state.setProperty (heard, b, &x.a->edit.getUndoManager());
        x.a->setEnabled (! b); x.b->setEnabled (b);
    }
    // the one that is heard stays, the other goes
    inline void keep (const Pair& x)
    {
        if (! x.valid()) return;
        auto& um = x.a->edit.getUndoManager(); um.beginNewTransaction ("Keep " + x.active()->getName());
        const auto stays = x.active(); const auto goes = stays == x.a ? x.b : x.a;
        stays->state.removeProperty (mark, &um); stays->state.removeProperty (heard, &um);
        goes->deleteFromParent();
    }
    // `choice` in the place of `old`, which waits beside it, off, with its settings. A third one takes the place of B
    inline te::Plugin::Ptr replace (te::Edit& edit, te::Track* track, te::Plugin::Ptr old, const PluginChoice& choice)
    {
        auto* list = TrackHelpers::pluginListFor (edit, track);
        if (old == nullptr || list == nullptr || old->getOwnerList() != list) return {};
        auto fresh = choice.create (edit);
        if (fresh == nullptr || fresh->isSynth()) return {};
        auto& um = edit.getUndoManager(); um.beginNewTransaction ("Replace " + old->getName());
        String id = pairOf (*old);
        if (const auto was = find (*list, id); was.valid()) { old = was.a; was.b->deleteFromParent(); }
        else id = Uuid().toString().substring (0, 12);
        int slot = 1;
        for (auto& s : TrackHelpers::fxSlots (*list)) if (s.second == old) slot = s.first;
        old->state.setProperty (mark, id + ":A", &um); old->state.setProperty (heard, true, &um);
        fresh->state.setProperty (mark, id + ":B", &um);
        TrackHelpers::insertAtSlot (edit, track, fresh, slot);
        old->setEnabled (false); fresh->setEnabled (true);
        if (auto* ws = old->windowState.get()) ws->closeWindowExplicitly();
        TrackHelpers::countFx (choice.id); Settings::pushRecentFx (choice.id);
        if (Prefs::flag ("plugins.openOnAdd")) TrackHelpers::openWhenReady (fresh, 0);
        return fresh;
    }
}

//============================================================================== the saved chains (Tools::chainsDir)
struct FxChainFile
{
    File file; String name, plugins;

    static Array<FxChainFile> all()
    {
        // (what is in a chain is read once: the files hold whole plug-in states)
        struct Seen { int64 time = 0; String plugins; };
        static std::map<String, Seen> seen;
        Array<FxChainFile> out;
        auto files = Tools::chainsDir().findChildFiles (File::findFiles, false, "*.maxchain");
        for (auto& f : files)
        {
            auto& s = seen[f.getFullPathName()];
            if (const auto t = f.getLastModificationTime().toMilliseconds(); s.time != t) { s.time = t; s.plugins = Tools::chainSummary (f); }
            out.add ({ f, f.getFileNameWithoutExtension(), s.plugins });
        }
        const auto used = StringArray::fromLines (Settings::get().getValue ("recentChains"));
        auto place = [&used] (const FxChainFile& c) { const int i = used.indexOf (c.name); return i < 0 ? 100000 : i; };
        std::stable_sort (out.begin(), out.end(), [&] (auto& a, auto& b) { const int x = place (a), y = place (b); return x != y ? x < y : a.name.compareNatural (b.name) < 0; });
        return out;
    }
    static void used (const String& name)
    {
        auto a = StringArray::fromLines (Settings::get().getValue ("recentChains"));
        a.removeEmptyStrings(); a.removeString (name); a.insert (0, name);
        while (a.size() > 40) a.remove (a.size() - 1);
        Settings::get().setValue ("recentChains", a.joinIntoString ("\n"));
    }
};

//============================================================================== the search
namespace FxSearch
{
    inline String flat (const String& s) { String o; for (auto c : s.toLowerCase()) if (CharacterFunctions::isLetterOrDigit (c)) o += c; return o; }
    // the letters of q in order inside `in`, close together, the first at its beginning
    inline bool scattered (const String& q, const String& in)
    {
        if (q.length() < 3 || in.isEmpty() || q[0] != in[0]) return false;
        int at = 0, k = 0;
        for (; at < in.length() && k < q.length(); ++at) if (in[at] == q[k]) ++k;
        return k == q.length() && at <= q.length() * 2 + 3;
    }
    // how well a plug-in (or a chain) answers what is typed; 0 = not at all
    inline int score (const String& typed, const String& name, const String& maker, const String& rest)
    {
        const auto q = typed.trim().toLowerCase();
        if (q.isEmpty()) return 1;
        auto words = StringArray::fromTokens (q, " ", {}); words.removeEmptyStrings();
        const auto n = name.toLowerCase(), hay = n + " " + maker.toLowerCase() + " " + rest.toLowerCase();
        const auto fq = flat (q), fn = flat (n);
        int s = 0;
        bool every = true, inName = true;
        for (auto& w : words) { every = every && hay.contains (w); inName = inName && n.contains (w); }
        if (every) s = inName ? 120 : 70;
        else if (fq.isNotEmpty() && fn.contains (fq)) s = 110;
        else if (fq.isNotEmpty() && flat (maker + name).contains (fq)) s = 80;
        else if (scattered (fq, fn) || scattered (fq, flat (maker + name))) s = 50;
        if (s == 0) return 0;
        if (n == q) s += 60; else if (n.startsWith (q) || fn.startsWith (fq)) s += 30; else if (n.contains (" " + q)) s += 20;
        return s;
    }
}

//============================================================================== the chain on top of the window
struct FxChainView : public Component, public SettableTooltipClient
{
    FxChainView (Project& p) : project (p) {}

    std::function<void()> onAdd, onChanged;             // "+": the search takes the keyboard; the chain was changed here
    te::Track* track = nullptr;                         // nullptr: the master (only while `there`)
    bool there = false;

    struct Item { te::Plugin::Ptr plugin; int slot = 0; bool instrument = false; String pair; };
    std::vector<Item> items;
    te::Plugin::Ptr replacing;                          // the next plug-in chosen comes in place of this one
    int insertAt = -1;                                  // ... or before this item (the "+" between two)
    int dropAt = -1;                                    // where the thing that is dragged would land
    String shownPair;

    static constexpr int cardH = 58, rowH = 42, pad = 11;
    bool hasRow() const { return replacing != nullptr || pair().valid(); }
    int wantedHeight() const { return pad * 2 + cardH + (hasRow() ? rowH : 0); }
    te::PluginList* list() const { return there && project.getEditPtr() != nullptr ? TrackHelpers::pluginListFor (project.getEdit(), track) : nullptr; }
    FxCompare::Pair pair() const { auto* l = list(); return l == nullptr ? FxCompare::Pair() : FxCompare::find (*l, shownPair); }

    // the track or its chain is another one than drawn: read again (true: the height may differ)
    bool refresh (te::Track* t, bool ok)
    {
        if (t != track || ok != there) { replacing = nullptr; insertAt = -1; shownPair = {}; scroll = 0; }
        track = t; there = ok;
        if (replacing != nullptr && replacing->getOwnerList() != list()) replacing = nullptr;
        String now;
        std::vector<Item> v;
        if (auto* l = list())
        {
            if (auto* inst = TrackHelpers::findInstrument (track)) v.push_back ({ inst, 0, true, {} });
            for (auto& s : TrackHelpers::fxSlots (*l))
            {
                const auto x = FxCompare::of (*s.second);
                if (x.valid() && x.active() != s.second) continue;             // (two that are compared: one card)
                v.push_back ({ s.second, s.first, false, x.valid() ? FxCompare::pairOf (*s.second) : String() });
            }
            for (auto& i : v) now << i.plugin->itemID.toString() << (i.plugin->isEnabled() ? "+" : "-") << i.slot << i.pair << i.plugin->getName() << "|";
        }
        now << (replacing != nullptr ? replacing->itemID.toString() : String());
        if (now == made) return false;
        made = now; items = std::move (v);
        bool known = false; String first;
        for (auto& i : items) { known = known || (i.pair.isNotEmpty() && i.pair == shownPair); if (first.isEmpty()) first = i.pair; }
        if (! known) shownPair = first;
        if (insertAt > (int) items.size()) insertAt = -1;
        resized(); repaint();
        return true;
    }

    // the slot for a plug-in put before item i (at the end: after the last one)
    int slotBefore (int i) const
    {
        for (int k = jmax (0, i); k < (int) items.size(); ++k) if (! items[(size_t) k].instrument) return items[(size_t) k].slot;
        int last = 0; if (auto* l = list()) if (auto s = TrackHelpers::fxSlots (*l); ! s.isEmpty()) last = s.getLast().first;
        return last + 1;
    }
    // the place under a point of this view for something dropped there; -1: none
    int placeAt (Point<int> p) const
    {
        if (! there || ! getLocalBounds().expanded (0, 6).contains (p) || p.y > pad + cardH + 8) return -1;
        for (int i = 0; i < (int) items.size(); ++i) if (p.x < card (i).getCentreX()) return items[(size_t) i].instrument ? i + 1 : i;
        return (int) items.size();
    }
    void moveItem (int from, int to)
    {
        if (! isPositiveAndBelow (from, items.size()) || to == from || to == from + 1 || items[(size_t) from].instrument) return;
        auto& edit = project.getEdit();
        te::Plugin::Ptr before = isPositiveAndBelow (to, items.size()) ? items[(size_t) to].plugin : te::Plugin::Ptr();
        std::vector<te::Plugin::Ptr> moving;
        // (a compared pair goes together)
        if (const auto x = FxCompare::of (*items[(size_t) from].plugin); x.valid()) { moving = { x.a, x.b }; } else moving = { items[(size_t) from].plugin };
        if (before != nullptr) if (const auto y = FxCompare::of (*before); y.valid()) { const auto* l = list(); before = l->indexOf (y.a.get()) < l->indexOf (y.b.get()) ? y.a : y.b; }
        edit.getUndoManager().beginNewTransaction ("Move plug-in");
        for (auto& m : moving) m->removeFromParent();
        for (auto& m : moving)
        {
            int slot = 0, last = 0;
            for (auto& s : TrackHelpers::fxSlots (*list())) { last = s.first; if (s.second == before) slot = s.first; }
            TrackHelpers::insertAtSlot (edit, track, m, slot > 0 ? slot : last + 1);
        }
        changed();
    }
    // (the project goes: nothing of it is held)
    void letGo() { items.clear(); replacing = nullptr; track = nullptr; there = false; made = {}; shownPair = {}; pressed = dragItem = dropAt = insertAt = -1; repaint(); }
    void changed() { refresh (track, there); if (onChanged) onChanged(); }

    //==============================================================================
    Rectangle<int> card (int i) const { return { pad + i * (cardW + gapW) - scroll, pad, cardW, cardH }; }
    Rectangle<int> power (int i) const { return card (i).removeFromBottom (24).removeFromRight (26); }
    void resized() override
    {
        // the cards share the width; when they would be too narrow the row scrolls (wheel)
        const int n = (int) items.size() + 1, room = getWidth() - pad * 2;
        gapW = 22;
        cardW = jlimit (84, 122, (room + gapW) / jmax (1, n) - gapW);
        scroll = jlimit (0, jmax (0, n * (cardW + gapW) - gapW - room), scroll);
    }
    void paint (Graphics& g) override
    {
        auto& c = P();
        auto r = getLocalBounds().toFloat();
        g.setColour (c.bg0); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (c.line); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        if (! there) { g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.5f))); g.drawText ("Select a track: its plug-ins are shown here", getLocalBounds(), Justification::centred); return; }
        {
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (getLocalBounds().reduced (4, 2));
            for (int i = 0; i < (int) items.size(); ++i)
            {
                auto& it = items[(size_t) i];
                const auto a = card (i).toFloat(); const bool on = it.plugin->isEnabled();
                const bool chosen = replacing.get() == it.plugin.get() || (it.pair.isNotEmpty() && it.pair == shownPair);
                g.setColour (! on ? Colour (0xff4d4d4d) : it.instrument ? Colour (0xff0b7a2b) : Colour (0xff17539c));
                if (dragItem == i) g.setOpacity (0.4f);
                g.fillRoundedRectangle (a, 7.0f);
                if (hot == i) { g.setColour (Colours::white.withAlpha (0.07f)); g.fillRoundedRectangle (a, 7.0f); }
                if (chosen) { g.setColour (Colours::white); g.drawRoundedRectangle (a.expanded (2.0f), 9.0f, 1.8f); }
                auto t = card (i).reduced (9, 6);
                g.setColour (Colours::white.withAlpha (on ? 0.97f : 0.6f)); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
                g.drawFittedText (it.plugin->getName(), t.removeFromTop (17), Justification::centredLeft, 1, 0.85f);
                g.setColour (Colours::white.withAlpha (on ? 0.72f : 0.45f)); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (it.pair.isNotEmpty() ? String (FxCompare::isB (*it.plugin) ? "B" : "A") + " of A / B" : it.plugin->isMissing() ? String ("missing") : on ? String (it.instrument ? "Instrument" : "Slot " + String (it.slot)) : String ("off"),
                            t.removeFromTop (14), Justification::centredLeft, true);
                if (! it.instrument) drawPower (g, power (i).toFloat().getCentre(), on);
                // between two: an arrow, or the "+" that puts the next one there
                const auto m = Point<float> (a.getRight() + (float) gapW * 0.5f, a.getCentreY());
                if (hotGap == i + 1 || insertAt == i + 1)
                {
                    g.setColour (insertAt == i + 1 ? Colours::white : c.text2); g.fillEllipse (Rectangle<float> (18, 18).withCentre (m));
                    g.setColour (Colours::black); g.fillRect (Rectangle<float> (9, 1.8f).withCentre (m)); g.fillRect (Rectangle<float> (1.8f, 9).withCentre (m));
                }
                else { Path p; p.startNewSubPath (m.x - 2.0f, m.y - 4.0f); p.lineTo (m.x + 2.0f, m.y); p.lineTo (m.x - 2.0f, m.y + 4.0f); g.setColour (c.text3); g.strokePath (p, PathStrokeType (1.4f)); }
            }
            // the free place at the end
            const auto e = card ((int) items.size()).toFloat();
            Path o; o.addRoundedRectangle (e.reduced (0.6f), 7.0f); const float dash[] = { 4.0f, 3.0f }; Path d; PathStrokeType (1.1f).createDashedStroke (d, o, dash, 2);
            g.setColour (hot == (int) items.size() ? c.text : c.text3); g.fillPath (d);
            g.setFont (FontOptions (UI::fs (18.0f))); g.drawText ("+", e, Justification::centred);
            if (dropAt >= 0)
            {
                const float x = dropAt == 0 ? (float) card (0).getX() - 4.0f : (float) card (dropAt - 1).getRight() + (float) gapW * 0.5f;
                g.setColour (Colours::white); g.fillRoundedRectangle (x - 1.5f, (float) pad - 4.0f, 3.0f, (float) cardH + 8.0f, 1.5f);
            }
        }
        if (! hasRow()) return;
        auto row = getLocalBounds().removeFromBottom (rowH + 4).reduced (pad + 2, 0);
        g.setColour (c.line); g.fillRect (row.removeFromTop (1));
        const FontOptions f (UI::fs (12.0f)), fb (UI::fs (12.0f), Font::bold);
        segA = segB = keepR = {};
        if (replacing != nullptr)
        {
            keepR = row.removeFromRight (72).withSizeKeepingCentre (72, 27);
            button (g, keepR, "Cancel", false);
            g.setColour (c.text); g.setFont (f); g.drawText ("Choose below what comes in place of " + replacing->getName(), row, Justification::centredLeft, true);
            return;
        }
        const auto x = pair(); const bool b = x.active() == x.b;
        const String keepText = "Keep " + String (b ? "B" : "A");
        keepR = row.removeFromRight (74).withSizeKeepingCentre (74, 27); button (g, keepR, keepText, false); row.removeFromRight (10);
        auto wide = [&] (const String& n) { return jmin (190, GlyphArrangement::getStringWidthInt (fb, "A  " + n) + 24); };
        auto s = row.removeFromLeft (wide (x.a->getName()) + wide (x.b->getName()) + 4).withSizeKeepingCentre (wide (x.a->getName()) + wide (x.b->getName()) + 4, 29);
        g.setColour (c.bg2); g.fillRoundedRectangle (s.toFloat(), 7.0f);
        s.reduce (2, 2); segA = s.removeFromLeft (wide (x.a->getName())); segB = s;
        button (g, segA, "A  " + x.a->getName(), ! b, true); button (g, segB, "B  " + x.b->getName(), b, true);
        row.removeFromLeft (12);
        g.setColour (c.text2); g.setFont (f); g.drawText ("Click A or B while it plays", row, Justification::centredLeft, true);
    }
    static void drawPower (Graphics& g, Point<float> m, bool on)
    {
        Path p; p.addCentredArc (m.x, m.y + 0.5f, 4.6f, 4.6f, 0, 0.6f, MathConstants<float>::twoPi - 0.6f, true); p.startNewSubPath (m.x, m.y - 6.0f); p.lineTo (m.x, m.y - 0.5f);
        g.setColour (Colours::white.withAlpha (on ? 0.95f : 0.5f)); g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    static void button (Graphics& g, Rectangle<int> r, const String& t, bool on, bool quiet = false)
    {
        auto& c = P();
        if (on || ! quiet) { g.setColour (on ? c.neutralOn : c.bg3); g.fillRoundedRectangle (r.toFloat(), 6.0f); }
        g.setColour (on ? c.onNeutral() : quiet ? c.text2 : c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold)); g.drawText (t, r.reduced (6, 0), Justification::centred, true);
    }

    //==============================================================================
    int itemAt (Point<int> p) const { for (int i = 0; i <= (int) items.size(); ++i) if (card (i).contains (p)) return i; return -1; }
    int gapAt (Point<int> p) const { for (int i = 0; i < (int) items.size(); ++i) if (Rectangle<int> (card (i).getRight(), pad, gapW, cardH).contains (p)) return i + 1; return -1; }
    void mouseMove (const MouseEvent& e) override { const int h = itemAt (e.getPosition()), k = h < 0 ? gapAt (e.getPosition()) : -1; if (h != hot || k != hotGap) { hot = h; hotGap = k; repaint(); } }
    void mouseExit (const MouseEvent&) override { hot = hotGap = -1; repaint(); }
    String getTooltip() override
    {
        const auto p = getMouseXYRelative(); const int i = itemAt (p);
        if (isPositiveAndBelow (i, items.size())) return items[(size_t) i].instrument ? "Click: open" : power (i).contains (p) ? "On / off" : "Click: open. Drag: another place. Shift + click: replace and compare. Right-click: more";
        if (gapAt (p) >= 0) return "Click: the next plug-in comes here";
        return {};
    }
    void mouseDown (const MouseEvent& e) override
    {
        pressed = -1; dragItem = -1;
        if (! there) return;
        const auto p = e.getPosition();
        if (hasRow() && ! e.mods.isPopupMenu())
        {
            if (keepR.contains (p)) { if (replacing != nullptr) replacing = nullptr; else FxCompare::keep (pair()); changed(); return; }
            if (segA.contains (p) || segB.contains (p)) { FxCompare::choose (pair(), segB.contains (p)); changed(); return; }
        }
        const int i = itemAt (p);
        if (i == (int) items.size()) { insertAt = -1; replacing = nullptr; if (onAdd) onAdd(); changed(); return; }
        if (i < 0) { if (const int k = gapAt (p); k >= 0) { insertAt = insertAt == k ? -1 : k; replacing = nullptr; if (onAdd) onAdd(); changed(); repaint(); } return; }
        auto& it = items[(size_t) i];
        if (it.pair.isNotEmpty() && it.pair != shownPair) { shownPair = it.pair; repaint(); }
        if (e.mods.isPopupMenu()) { menu (i); return; }
        if (! it.instrument && power (i).contains (p))
        {
            project.getEdit().getUndoManager().beginNewTransaction (it.plugin->isEnabled() ? "Bypass plugin" : "Plugin on");
            it.plugin->setEnabled (! it.plugin->isEnabled()); changed(); return;
        }
        if (e.mods.isShiftDown() && ! it.instrument) { markReplace (it.plugin); return; }
        pressed = i;
    }
    void markReplace (te::Plugin::Ptr p) { insertAt = -1; replacing = replacing.get() == p.get() ? nullptr : p.get(); if (onAdd) onAdd(); changed(); repaint(); }
    void mouseDrag (const MouseEvent& e) override
    {
        if (! isPositiveAndBelow (pressed, items.size()) || items[(size_t) pressed].instrument) return;
        if (dragItem < 0 && e.getDistanceFromDragStart() < 6) return;
        dragItem = pressed; dropAt = placeAt (e.getPosition());
        setMouseCursor (MouseCursor::DraggingHandCursor); repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        const int was = std::exchange (pressed, -1), moved = std::exchange (dragItem, -1), to = std::exchange (dropAt, -1);
        setMouseCursor (MouseCursor::NormalCursor);
        if (moved >= 0) { if (to >= 0) moveItem (moved, to); repaint(); return; }
        if (isPositiveAndBelow (was, items.size())) TrackHelpers::openWhenReady (items[(size_t) was].plugin, 0);
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        const int was = scroll;
        scroll -= roundToInt ((std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 260.0f); resized();
        if (scroll != was) repaint(); else Component::mouseWheelMove (e, w);
    }
    void menu (int i)
    {
        PopupMenu m;
        const auto p = items[(size_t) i].plugin; auto sp = SafePointer<FxChainView> (this);
        auto alive = [sp, p] { return sp != nullptr && p->getOwnerList() != nullptr; };
        m.addItem ("Open", [p, alive] { if (alive()) TrackHelpers::openWhenReady (p, 0); });
        if (! items[(size_t) i].instrument)
        {
            m.addItem (p->isEnabled() ? "Bypass" : "Enable", [sp, p, alive] { if (! alive()) return; p->edit.getUndoManager().beginNewTransaction (p->isEnabled() ? "Bypass plugin" : "Plugin on"); p->setEnabled (! p->isEnabled()); sp->changed(); });
            m.addItem (String (CharPointer_UTF8 ("Replace and Compare\xe2\x80\xa6  (Shift + click)")), [sp, p, alive] { if (alive()) { sp->replacing = nullptr; sp->markReplace (p); } });
        }
        m.addSeparator();
        m.addItem ("Remove", [sp, p, alive]
        {
            if (! alive()) return;
            auto& um = p->edit.getUndoManager(); um.beginNewTransaction ("Delete plugin " + p->getName());
            // (one of two that are compared: the other one is heard again)
            if (const auto x = FxCompare::of (*p); x.valid()) { auto other = x.a == p ? x.b : x.a; other->state.removeProperty (FxCompare::mark, &um); other->state.removeProperty (FxCompare::heard, &um); other->setEnabled (true); }
            p->deleteFromParent(); sp->changed();
        });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }
private:
    Project& project;
    String made;
    int cardW = 118, gapW = 22, scroll = 0, hot = -1, hotGap = -1, pressed = -1, dragItem = -1;
    Rectangle<int> segA, segB, keepR;
};
