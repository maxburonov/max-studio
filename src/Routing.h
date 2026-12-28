#pragma once
#include "Project.h"

//==============================================================================
// Track groups (A–H): grouped tracks move together — volume (relative dB),
// mute and solo. Works like VCA-style linking without moving tracks into folders.
namespace Groups
{
    inline const Identifier groupID ("maxGroup");
    inline int groupOf (const te::Track& t) { return (int) t.state.getProperty (groupID, 0); }   // 0 = none, 1..8 = A..H
    inline void setGroup (te::Track& t, int g) { t.state.setProperty (groupID, g, &t.edit.getUndoManager()); }      // (2026-12-26, mixer-9: an undo step, so it counts as a change)
    inline String letter (int g) { return g <= 0 ? String() : String::charToString ((juce_wchar) ('A' + g - 1)); }
    inline Colour colour (int g)
    {
        const uint32 c[] = { 0xffff9f43, 0xff4f8dff, 0xff2bd9c2, 0xffa36bff, 0xffff5fa8, 0xff35e0ff, 0xff3ddc84, 0xffff5a5f };
        return Colour (c[(size_t) jlimit (0, 7, g - 1)]);
    }
}

// (2026-12-26, mixer-26) a fader dragged on one of several selected tracks: the others move by the same dB (their balance
// stays; one at the end of its fader comes back when the hand does).
// (c4-3) One rule with the groups: a group moves as a whole when one of its members is in the selection. The gang takes one
// member of it, as if its fader was dragged, and the GroupLinker moves the rest (two moved at once look like a change from
// outside to it); the dragged track's own group is the linker's alone
struct FaderGang
{
    std::vector<std::pair<te::Track::Ptr, float>> others;
    float start = 0;
    bool live = false;
    static float levelOf (te::Track& t)
    {
        if (auto f = dynamic_cast<te::FolderTrack*> (&t)) return TrackHelpers::folderLevelDb (*f);
        auto* vp = TrackHelpers::faderOf (t);
        return vp != nullptr ? vp->getVolumeDb() : 0.0f;
    }
    static void setLevel (te::Track& t, float db)
    {
        if (auto f = dynamic_cast<te::FolderTrack*> (&t)) TrackHelpers::setFolderLevelDb (*f, db);
        else if (auto* vp = TrackHelpers::faderOf (t)) vp->setVolumeDb (db);
    }
    void begin (Project& p, te::Track& t)
    {
        others.clear(); start = levelOf (t);
        live = start > -90.0f;                      // (from "off" there is no distance to keep)
        const int g = linkedGroup (t);
        std::map<int, te::Track::Ptr> lead;          // the member that is moved for each other group
        for (auto& x : p.clickedWith (t, false))
        {
            if (x.get() == &t) continue;
            const int h = linkedGroup (*x);
            if (h != 0 && h == g) continue;
            if (h != 0 && lead.count (h) == 0) lead[h] = leadOf (p.getEdit(), h);
            if (h == 0 || lead[h] == nullptr) others.push_back ({ x, levelOf (*x) });
        }
        for (auto& [h, x] : lead) if (x != nullptr) others.push_back ({ x, levelOf (*x) });
    }
    // (the linker knows tracks with a fader of their own only, not a plain folder)
    static int linkedGroup (te::Track& t) { return TrackHelpers::faderOf (t) != nullptr ? Groups::groupOf (t) : 0; }
    // a group's quietest member (the most room upwards) that is not off and that its automation does not move (the linker
    // follows neither); nullptr: there is none, the selected ones move by themselves
    static te::Track* leadOf (te::Edit& edit, int group)
    {
        te::Track* best = nullptr;
        float bestDb = 0;
        for (auto* x : te::getAllTracks (edit))
            if (auto* vp = TrackHelpers::faderOf (*x); vp != nullptr && Groups::groupOf (*x) == group && ! vp->volParam->isAutomationActive())
                if (const float db = vp->getVolumeDb(); db > -90.0f && (best == nullptr || db < bestDb)) { best = x; bestDb = db; }
        return best;
    }
    void moved (te::Track& t)
    {
        if (! live) return;
        const float d = levelOf (t) - start;
        for (auto& [x, db] : others) if (db > -90.0f) setLevel (*x, jlimit (-100.0f, 6.0f, db + d));
    }
    void end() { live = false; others.clear(); }
};

// (2026-12-26, mixer-16 / 35) a track's input: chosen in the strip and in the Track Manager
namespace Inputs
{
    inline Array<te::InputDeviceInstance*> choices (te::Edit& edit)
    {
        Array<te::InputDeviceInstance*> v;
        for (auto in : edit.getAllInputDevices())
            if (auto k = in->getInputDevice().getDeviceType(); k == te::InputDevice::physicalMidiDevice || k == te::InputDevice::waveDevice) v.add (in);
        return v;
    }
    // sets it (nullptr = none) inside the undo step that is open; an armed track stays armed. Returns why not, or nothing
    inline String set (te::AudioTrack& t, te::InputDeviceInstance* wanted)
    {
        auto& edit = t.edit;
        if (edit.getTransport().isRecording()) return "The input cannot be changed while recording";
        auto* um = &edit.getUndoManager();
        bool armed = false;
        for (auto in : choices (edit))
            if (te::isOnTargetTrack (*in, t, 0))
            {
                armed = armed || in->isRecordingEnabled (t.itemID);
                if (auto r = in->removeTarget (t.itemID, um); r.failed()) return r.getErrorMessage();
            }
        if (wanted == nullptr) return {};
        auto r = wanted->setTarget (t.itemID, false, um, 0);
        if (! r.has_value()) return r.error();
        if (armed) wanted->setRecordingEnabled (t.itemID, true);
        return {};
    }
}

inline juce::String sendTargetName (tracktion::Edit&, int bus);      // (ChannelStrip.h)

// (2026-12-26, code-24) where a track goes: "Master" only when it does (none and a hardware output were called Master too)
inline bool goesToMaster (tracktion::AudioTrack& t)
{
    auto& o = t.getOutput();
    return ! o.outputsToNone() && o.getDestinationTrack() == nullptr && (o.usesDefaultAudioOut() || o.getOutputName().isEmpty());
}
// (2026-12-26, app4-13) where the default output goes: into the nearest bus folder above the track, else the master
inline juce::String defaultTargetName (tracktion::AudioTrack& t)
{
    for (auto f = t.getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
        if (f->isSubmixFolder()) return f->getName();
    return "Master";
}
inline juce::String outputTargetName (tracktion::AudioTrack& t)
{
    auto& o = t.getOutput();
    if (auto* dest = o.getDestinationTrack()) return dest->getName();
    if (o.outputsToNone()) return "None";
    if (goesToMaster (t)) return defaultTargetName (t);
    if (auto* d = o.getOutputDevice (false)) return d->getName();
    return o.getOutputName();
}

// (2026-12-26) buses and sends, one place for the strip, the Routing window and the main window
namespace Buses
{
    // every bus in use: number -> does it have a return (a track that receives it)? (mixer-18: the lists showed the names of
    // buses whose track was deleted long ago, and not a return without a name)
    inline std::map<int, bool> inUse (te::Edit& edit)
    {
        std::map<int, bool> m;
        for (auto p : te::getAllPlugins (edit, false))
        {
            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p)) m[r->busNumber.get()] = true;
            else if (auto s = dynamic_cast<te::AuxSendPlugin*> (p)) m.insert ({ s->getBusNumber(), false });
        }
        return m;
    }
    // (2026-12-26, ui-28) a bus's letter, the same everywhere: A .. Z, AA .. AF
    inline String letter (int bus) { return (bus >= 26 ? "A" : "") + String::charToString ((juce_wchar) ('A' + jmax (0, bus) % 26)); }
    inline String label (te::Edit& edit, int bus, bool hasReturn)
    {
        return letter (bus) +"  " + sendTargetName (edit, bus) + (hasReturn ? String() : String ("  (no return)"));
    }
    // a bus nothing uses: without a name first, then one whose name was left behind by a deleted track; -1 = all 32 are taken (mixer-5)
    inline int freeBus (te::Edit& edit)
    {
        const auto used = inUse (edit);
        for (int b = 0; b < 32; ++b) if (used.count (b) == 0 && edit.getAuxBusName (b).isEmpty()) return b;
        for (int b = 0; b < 32; ++b) if (used.count (b) == 0) return b;
        return -1;
    }

    // "-inf" at the lower end is really off (mixer-31: it was -60 dB)
    inline float sendDb (double db) { return db <= -60.0 ? -100.0f : (float) jmin (6.0, db); }

    // a new send: where it taps and its level from Settings > Mixing > Sends (0 dB: the bus gets the track as it is)
    inline te::AuxSendPlugin* addSend (te::Track& t, int bus)
    {
        auto s = dynamic_cast<te::AuxSendPlugin*> (t.edit.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get());
        if (s == nullptr) return nullptr;
        te::Plugin::Ptr keep (s);
        s->busNumber = bus;
        const int tap = jlimit (0, 2, Prefs::choice ("mix.sendTap"));
        s->state.setProperty (TrackHelpers::maxTap, tap, nullptr);
        t.pluginList.insertPlugin (*s, TrackHelpers::faderOf (t) != nullptr ? TrackHelpers::indexForTap (t, tap) : -1, nullptr);
        const float levels[] = { 0.0f, -6.0f, -12.0f, -100.0f };
        s->setGainDb (levels[jlimit (0, 3, Prefs::choice ("mix.sendLevel"))]);
        return s;
    }

    // (2026-12-26, ideas-A 7) "+" in the sends of one of several selected tracks: all of them get the send
    inline bool sendsTo (te::Track& t, int bus)
    {
        for (auto* p : t.pluginList)
            if (auto s = dynamic_cast<te::AuxSendPlugin*> (p); s != nullptr && s->getBusNumber() == bus) return true;
        return false;
    }
    // (2026-12-26, c4-13: its own bus - the engine drops a send to itself)
    inline bool receives (te::Track& t, int bus)
    {
        for (auto* p : t.pluginList)
            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && r->busNumber.get() == bus) return true;
        return false;
    }
    inline std::vector<te::Track::Ptr> sendTracks (Project& p, te::Track& t)       // `t` first; not a folder without a fader
    {
        auto v = p.clickedWith (t, false);
        v.erase (std::remove_if (v.begin(), v.end(), [&] (auto& x) { return x.get() != &t && TrackHelpers::faderOf (*x) == nullptr; }), v.end());
        return v;
    }
    // (in the caller's undo step) to those that have none and are not that bus themselves; returns how many got it
    inline int addSends (const std::vector<te::Track::Ptr>& tracks, int bus)
    {
        int n = 0;
        for (auto& t : tracks) if (! sendsTo (*t, bus) && ! receives (*t, bus) && addSend (*t, bus) != nullptr) ++n;
        return n;
    }

    inline void moveSend (te::Plugin::Ptr send, int tap)
    {
        auto* t = send->getOwnerTrack();
        if (t == nullptr || TrackHelpers::faderOf (*t) == nullptr) return;
        auto& um = t->edit.getUndoManager();
        um.beginNewTransaction ("Send tap");
        send->removeFromParent();
        send->state.setProperty (TrackHelpers::maxTap, tap, &um);
        t->pluginList.insertPlugin (send, TrackHelpers::indexForTap (*t, tap), nullptr);
    }

    inline void askLevel (te::AuxSendPlugin& send, Rectangle<int> screenArea, std::function<void()> done = {})
    {
        te::Plugin::Ptr keep (&send);
        UI::askValue (screenArea, "Send level (dB)", UI::dbToString (send.getGainDb()), "-6 = set   +3 / --3 = up / down by 3   -inf = off",
                      [keep, done] (const String& text)
        {
            auto* s = dynamic_cast<te::AuxSendPlugin*> (keep.get());
            if (s == nullptr || s->getOwnerList() == nullptr) return;
            if (auto v = UI::parseValueEdit (text, jmax (-60.0f, s->getGainDb()), -100.0, 6.0))
            {
                s->edit.getUndoManager().beginNewTransaction ("Send level");
                s->setGainDb (sendDb (*v));
                if (done) done();
            }
        });
    }

    // a send's own menu (mixer-28): on / off, its level, where it goes, where it taps, show the bus, remove
    inline void showSendMenu (Project& project, te::AuxSendPlugin& send, Component& target, Rectangle<int> screenArea, std::function<void()> done = {},
                              std::function<void()> addAnother = {})
    {
        auto* t = send.getOwnerTrack();
        if (t == nullptr) return;
        auto& edit = send.edit;
        te::Plugin::Ptr keep (&send);
        PopupMenu m;
        m.addItem ("On", true, send.isEnabled(), [keep, done]
        {
            keep->edit.getUndoManager().beginNewTransaction (keep->isEnabled() ? "Send off" : "Send on");
            keep->setEnabled (! keep->isEnabled()); if (done) done();
        });
        m.addItem (String (CharPointer_UTF8 ("Type the level\xe2\x80\xa6")), [keep, screenArea, done] { if (auto* s = dynamic_cast<te::AuxSendPlugin*> (keep.get())) askLevel (*s, screenArea, done); });
        PopupMenu to;
        for (auto& [bus, hasReturn] : inUse (edit))
        {
            bool taken = false;            // (a bus it already has a send to, or its own)
            for (auto* p : t->pluginList)
            {
                if (auto* o = dynamic_cast<te::AuxSendPlugin*> (p); o != nullptr && o != &send && o->getBusNumber() == bus) taken = true;
                if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && r->busNumber.get() == bus) taken = true;
            }
            to.addItem (label (edit, bus, hasReturn), ! taken, send.getBusNumber() == bus, [keep, b = bus, done]
            {
                keep->edit.getUndoManager().beginNewTransaction ("Send to another bus");
                if (auto* s = dynamic_cast<te::AuxSendPlugin*> (keep.get())) s->busNumber = b;
                if (done) done();
            });
        }
        m.addSubMenu ("Send to", to);
        te::Track::Ptr busTrack;
        for (auto at : te::getAudioTracks (edit))
            for (auto* p : at->pluginList) if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && r->busNumber.get() == send.getBusNumber() && busTrack == nullptr) busTrack = at;
        m.addItem ("Show the bus", busTrack != nullptr, false, [&project, busTrack] { if (project.getEditPtr() == &busTrack->edit) project.selectTrack (busTrack.get()); });
        m.addSeparator();
        const int tap = TrackHelpers::sendTapOf (*t, send);
        const char* names[] = { "Post-fader", "Pre-fader", "Pre-FX (dry)" };
        for (int i = 0; i < 3; ++i) m.addItem (names[i], true, tap == i, [keep, i, done] { moveSend (keep, i); if (done) done(); });
        m.addSeparator();
        if (addAnother) m.addItem (String (CharPointer_UTF8 ("Add another send\xe2\x80\xa6")), addAnother);        // (2026-12-26, c4-11: a low strip that is full has no "+" row)
        m.addItem ("Remove send", [keep, done] { keep->edit.getUndoManager().beginNewTransaction ("Remove send"); keep->deleteFromParent(); if (done) done(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&target).withMousePosition());
    }
}

// Polls the tracks and mirrors changes inside a group (cheap: a few floats per tick)
class GroupLinker : private Timer
{
public:
    GroupLinker (Project& p) : project (p) { startTimerHz (30); }

private:
    Project& project;
    struct State { float db; bool mute, solo; };
    std::map<te::EditItemID, State> last;
    std::map<te::EditItemID, float> wanted;      // a member's level before the end of its fader cut it off
    te::Edit* lastEdit = nullptr;

    void timerCallback() override
    {
        auto* edit = project.getEditPtr();
        if (edit == nullptr) return;
        if (edit != lastEdit) { last.clear(); wanted.clear(); lastEdit = edit; }
        // (2026-12-26, mixer-13) the folder buses too: their strips have the Group box
        Array<te::Track*> tracks;
        for (auto t : te::getAllTracks (*edit)) if (TrackHelpers::faderOf (*t) != nullptr) tracks.add (t);

        // when more than one track of a group moved in the same tick, the change came from outside the linker (undo /
        // redo, a snapshot, automation): everything is taken as it is - mirroring it again counted it twice
        // (2026-12-26, mixer-11: a fader that its automation moves does not count - the group stood still while it played;
        // level, mute and solo are counted apart)
        std::map<int, int> levelsMoved, mutesMoved, solosMoved;
        for (auto t : tracks)
            if (auto vp = TrackHelpers::faderOf (*t); vp != nullptr)
                if (auto it = last.find (t->itemID); it != last.end())
                    if (auto g = Groups::groupOf (*t); g != 0)
                    {
                        if (std::abs (vp->getVolumeDb() - it->second.db) > 0.001f && ! vp->volParam->isAutomationActive()) ++levelsMoved[g];
                        if (t->isMuted (false) != it->second.mute) ++mutesMoved[g];
                        if (t->isSolo (false) != it->second.solo) ++solosMoved[g];
                    }

        // (2026-12-26, ui-3) moved from outside: what a fader's end had cut off before is no longer wanted
        for (auto t : tracks)
            if (const int g = Groups::groupOf (*t); g == 0 || levelsMoved[g] > 1) wanted.erase (t->itemID);

        for (auto t : tracks)
        {
            auto vp = TrackHelpers::faderOf (*t);
            if (vp == nullptr) continue;
            State now { vp->getVolumeDb(), t->isMuted (false), t->isSolo (false) };
            auto it = last.find (t->itemID);
            if (it == last.end()) { last[t->itemID] = now; continue; }
            auto prev = it->second;
            it->second = now;
            auto g = Groups::groupOf (*t);
            if (g == 0) continue;

            auto dDb = now.db - prev.db;
            bool volChanged = std::abs (dDb) > 0.001f && ! vp->volParam->isAutomationActive() && levelsMoved[g] <= 1;
            bool muteChanged = now.mute != prev.mute && mutesMoved[g] <= 1, soloChanged = now.solo != prev.solo && solosMoved[g] <= 1;
            if (! (volChanged || muteChanged || soloChanged)) continue;

            if (volChanged) wanted.erase (t->itemID);         // (moved by itself: this is its level now)
            for (auto o : tracks)
            {
                if (o == t || Groups::groupOf (*o) != g) continue;
                auto ovp = TrackHelpers::faderOf (*o);
                if (ovp == nullptr) continue;
                if (volChanged)
                {
                    // (2026-12-24) what the end of the fader cuts off is remembered, so the balance is back when the leader comes back
                    auto w = wanted.find (o->itemID);
                    const float to = (w != wanted.end() ? w->second : ovp->getVolumeDb()) + dDb;
                    if (to < -100.0f || to > 6.0f) wanted[o->itemID] = to; else wanted.erase (o->itemID);      // (ui-3: only what was really cut off)
                    ovp->setVolumeDb (jlimit (-100.0f, 6.0f, to));
                }
                if (muteChanged) o->setMute (now.mute);
                if (soloChanged) o->setSolo (now.solo);
                if (auto lo = last.find (o->itemID); lo != last.end())      // (only what was mirrored: its own change of another kind is seen in its turn)
                {
                    if (volChanged) lo->second.db = ovp->getVolumeDb();
                    if (muteChanged) lo->second.mute = o->isMuted (false);
                    if (soloChanged) lo->second.solo = o->isSolo (false);
                }
            }
        }
    }
};

//==============================================================================
// Routing matrix: rows = tracks; first column = output (Master or another track),
// then one column per bus (click = a new send / type its level, drag up/down = its level, double-click = 0 dB, right-click = its menu).
class RoutingMatrix : public Component, private Timer
{
public:
    RoutingMatrix (Project& p) : project (p)
    {
        refresh();
        startTimer (400);
    }

    // (2026-12-26, mixer-14) the rows at their full size; RoutingWindow scrolls them and draws the head row and the help line
    std::function<void()> onHead;           // the head row changed (a bus made, deleted, renamed)
    void setMinWidth (int w) { if (w != minWidth) { minWidth = w; setSize (jmax (minWidth, fullWidth()), getHeight()); } }

    void refresh()
    {
        tracks = rowTracks();
        buses = Buses::inUse (project.getEdit());
        heads = headNames();
        setSize (jmax (minWidth, fullWidth()), jmax (rowH, tracks.size() * rowH + 6));
        repaint();
        if (onHead) onHead();
    }

    // (2026-12-26, ui-35) the audio tracks and the folder buses (they have sends too), in the song's order
    Array<te::Track*> rowTracks() const
    {
        Array<te::Track*> out;
        for (auto t : te::getAllTracks (project.getEdit()))
            if (auto* f = dynamic_cast<te::FolderTrack*> (t); dynamic_cast<te::AudioTrack*> (t) != nullptr || (f != nullptr && f->isSubmixFolder())) out.add (t);
        return out;
    }

    // (2026-12-24) the window stays open while tracks come and go: its list is checked before every use (deleted tracks crashed it)
    bool upToDate()
    {
        const auto now = rowTracks();
        bool same = now.size() == tracks.size();
        for (int i = 0; same && i < now.size(); ++i) same = now[i] == tracks[i];
        return same && buses == Buses::inUse (project.getEdit());
    }
    bool sync()
    {
        if (upToDate()) return true;
        dragSend = nullptr; refresh(); return false;
    }
    void timerCallback() override
    {
        if (project.getEditPtr() == nullptr || ! sync()) return;
        if (headNames() != heads) refresh();           // (a bus track renamed)
    }

    void paintHead (Graphics& g)
    {
        g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.setColour (P().text3);
        g.drawText ("TRACK", 14, 14, nameW, 20, Justification::centredLeft);
        g.drawText ("OUTPUT", 14 + nameW, 14, outW, 20, Justification::centredLeft);
        for (int i = 0; i < heads.size(); ++i) g.drawText (heads[i], colX (i), 14, colW - 4, 20, Justification::centredLeft, true);
    }

    void paint (Graphics& g) override
    {
        if (project.getEditPtr() == nullptr) return;
        if (! upToDate()) return;            // (the timer makes the list again in a moment)
        auto& c = P();
        g.fillAll (c.bg1);
        const auto clip = g.getClipBounds();

        for (int r = 0; r < tracks.size(); ++r)
        {
            auto* t = tracks[r];
            auto y = rowY (r);
            if (y > clip.getBottom() || y + rowH < clip.getY()) continue;
            g.setColour (r % 2? c.bg2.withAlpha (0.5f) : Colours::transparentBlack);
            g.fillRect (8, y, getWidth() - 16, rowH);
            g.setColour (TrackHelpers::colourOf (*t)); g.fillRect (10, y + 4, 3, rowH - 8);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (t->getName(), 18, y, nameW - 8, rowH, Justification::centredLeft, true);

            // (a folder bus: fixed - the folder it is in, or the master)
            auto* audio = dynamic_cast<te::AudioTrack*> (t);
            te::Track* out = audio != nullptr ? (te::Track*) audio->getOutput().getDestinationTrack() : (te::Track*) t->getParentFolderTrack();
            auto outBox = Rectangle<int> (14 + nameW, y + 3, outW - 10, rowH - 6);
            g.setColour (c.bg0); g.fillRoundedRectangle (outBox.toFloat(), 4.0f);
            g.setColour (out ? c.accent2 : c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            // (2026-12-26, code-24) "Master" only for a track that goes there
            g.drawText (out ? String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + out->getName() : audio != nullptr ? outputTargetName (*audio) : String ("Master"), outBox.reduced (6, 0), Justification::centredLeft, true);

            for (int i = 0; i < (int) buses.size(); ++i)
            {
                auto cell = Rectangle<int> (colX (i), y + 3, colW - 10, rowH - 6).toFloat();
                auto* send = sendFor (*t, busAt (i));
                if (isBusReturn (*t, busAt (i))) { g.setColour (c.text3); g.drawText ("return", cell, Justification::centred); continue; }
                if (send != nullptr)
                {
                    auto lvl = jlimit (0.0f, 1.0f, (send->getGainDb() + 60.0f) / 66.0f);
                    const auto on = send->isEnabled() ? c.accent : Colour (0xff545454);        // (switched off: grey, as in the strip)
                    g.setColour (on.withAlpha (0.25f)); g.fillRoundedRectangle (cell, 4.0f);
                    g.setColour (on); g.fillRoundedRectangle (cell.withWidth (cell.getWidth() * lvl), 4.0f);
                    g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                    g.drawText (UI::dbToString (send->getGainDb()) + " dB", cell, Justification::centred);
                }
                else
                {
                    g.setColour (c.line2); g.drawRoundedRectangle (cell.reduced (0.5f), 4.0f, 1.0f);
                    g.setColour (c.text3); g.drawText ("+", cell, Justification::centred);
                }
            }
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        dragSend = nullptr;
        if (project.getEditPtr() == nullptr || ! sync()) return;
        auto r = rowAt (e.y);
        if (! isPositiveAndBelow (r, tracks.size())) return;
        auto* t = tracks[r];
        if (e.x >= 14 + nameW && e.x < 14 + nameW + outW) { if (auto* at = dynamic_cast<te::AudioTrack*> (t)) showOutputMenu (*at); return; }
        for (int i = 0; i < (int) buses.size(); ++i)
            if (e.x >= colX (i) && e.x < colX (i) + colW - 10)
            {
                if (isBusReturn (*t, busAt (i))) return;
                auto* s = sendFor (*t, busAt (i));
                if (e.mods.isPopupMenu())            // (2026-12-26, mixer-33: a right-click removed the send) the strip's send menu
                {
                    if (s != nullptr) Buses::showSendMenu (project, *s, *this, localAreaToGlobal (Rectangle<int> (colX (i), rowY (r), colW - 10, rowH)),
                                                           [sp = SafePointer<RoutingMatrix> (this)] { if (sp != nullptr) sp->repaint(); });
                    return;
                }
                ++askToken;
                // (2026-12-26, left-8) as in the mixer: a click types the level, two clicks 0 dB (removing it: the right-click menu)
                if (s != nullptr && e.getNumberOfClicks() > 1)
                {
                    if (justAdded == s->itemID && Time::getMillisecondCounter() - addedAt < 600) return;       // (the second click of the one that made it)
                    project.getEdit().getUndoManager().beginNewTransaction ("Send level");
                    s->setGainDb (0.0f);
                }
                else if (s != nullptr) { dragSend = s; dragStartDb = jmax (-60.0f, s->getGainDb()); moved = false; }
                else
                {
                    project.getEdit().getUndoManager().beginNewTransaction ("Add send");
                    Buses::addSend (*t, busAt (i));      // (as the strip makes it: Settings > Mixing > Sends)
                    if (auto* made = sendFor (*t, busAt (i))) { justAdded = made->itemID; addedAt = Time::getMillisecondCounter(); }
                }
                repaint();
                return;
            }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragSend == nullptr) return;
        if (! moved && std::abs (e.getDistanceFromDragStartY()) <= 3) return;
        if (! moved) { moved = true; project.getEdit().getUndoManager().beginNewTransaction ("Send level"); }
        dragSend->setGainDb (Buses::sendDb (dragStartDb + FineDrag::up (e) * 0.3f));
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (dragSend != nullptr && ! moved && dragSend->getOwnerTrack() != nullptr)      // (left-8: a plain click removed the send)
            Timer::callAfterDelay (MouseEvent::getDoubleClickTimeout(), [sp = SafePointer<RoutingMatrix> (this), id = dragSend->itemID, n = askToken]
            {
                if (sp == nullptr || sp->askToken != n || ! sp->isShowing() || ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown() || sp->project.getEditPtr() == nullptr || ! sp->sync()) return;
                for (int r = 0; r < sp->tracks.size(); ++r)
                    for (int i = 0; i < (int) sp->buses.size(); ++i)
                        if (auto* s = sendFor (*sp->tracks[r], sp->busAt (i)); s != nullptr && s->itemID == id)
                        {
                            Buses::askLevel (*s, sp->localAreaToGlobal (Rectangle<int> (sp->colX (i), sp->rowY (r), colW - 10, rowH)), [sp] { if (sp != nullptr) sp->repaint(); });
                            return;
                        }
            });
        dragSend = nullptr;
        repaint();
    }

private:
    Project& project;
    Array<te::Track*> tracks;
    std::map<int, bool> buses;         // number, has a return (Buses::inUse)
    StringArray heads;
    int minWidth = 0;
    int busAt (int i) const { auto it = buses.begin(); std::advance (it, i); return it->first; }
    int fullWidth() const { return colX ((int) buses.size()) + 20; }
    StringArray headNames() const { StringArray s; for (auto& [b, ret] : buses) s.add (Buses::label (project.getEdit(), b, ret)); return s; }
    static constexpr int nameW = 200, outW = 120, colW = 92, rowH = 26;
    ReferenceCountedObjectPtr<te::AuxSendPlugin> dragSend;      // (review A3)
    float dragStartDb = 0;
    bool moved = false;
    int askToken = 0;
    te::EditItemID justAdded; uint32 addedAt = 0;

    int colX (int i) const { return 14 + nameW + outW + i * colW; }
    int rowY (int r) const { return r * rowH; }
    int rowAt (int y) const { return y < 0 ? -1 : y / rowH; }

    static te::AuxSendPlugin* sendFor (te::Track& t, int bus)
    {
        for (auto p : t.pluginList)
            if (auto s = dynamic_cast<te::AuxSendPlugin*> (p)) if (s->getBusNumber() == bus) return s;
        return nullptr;
    }

    static bool isBusReturn (te::Track& t, int bus)
    {
        for (auto p : t.pluginList)
            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p)) if (r->busNumber == bus) return true;
        return false;
    }


    void showOutputMenu (te::AudioTrack& t)
    {
        PopupMenu m;
        auto* cur = t.getOutput().getDestinationTrack();
        // (code-24) a named step; the window, the track or its project may be gone when the menu answers
        auto set = [sp = SafePointer<RoutingMatrix> (this), id = t.itemID, serial = project.editSerial] (std::function<void (te::AudioTrack&)> what)
        {
            if (sp == nullptr || sp->project.editSerial != serial || sp->project.getEditPtr() == nullptr) return;
            auto* at = te::findAudioTrackForID (sp->project.getEdit(), id);
            if (at == nullptr) return;
            at->edit.getUndoManager().beginNewTransaction ("Track output");
            what (*at);
            sp->repaint();
        };
        const bool master = goesToMaster (t);
        m.addItem (defaultTargetName (t), true, master, [set] { set ([] (te::AudioTrack& x) { x.getOutput().setOutputToDefaultDevice (false); }); });
        if (cur == nullptr && ! master) m.addItem (outputTargetName (t), false, true, [] {});       // (none, or a hardware output: what it is now)
        m.addSeparator();
        for (auto* other : te::getAudioTracks (project.getEdit()))
            if (other != &t && ! other->getOutput().feedsInto (&t))         // (2026-12-24: also not in a longer circle)
                m.addItem (String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + other->getName(), true, cur == other, [set, dst = other->itemID]
                {
                    set ([dst] (te::AudioTrack& x) { if (auto* d = te::findAudioTrackForID (x.edit, dst); d != nullptr && ! d->getOutput().feedsInto (&x)) x.getOutput().setOutputToTrack (d); });
                });
        m.showMenuAsync ({});
    }
};

// (2026-12-26, mixer-14) the Routing window: the rows scroll both ways, the head row goes along sideways and stays on top, the
// help line stays at the foot
class RoutingWindow : public Component
{
public:
    explicit RoutingWindow (Project& p) : matrix (p)
    {
        vp.setViewedComponent (&matrix, false);
        vp.setScrollBarsShown (true, true);
        vp.onMove = [this] { repaint (0, 0, getWidth(), headH); };
        matrix.onHead = [this] { repaint(); };
        addAndMakeVisible (vp);
        setSize (jlimit (640, 1200, matrix.getWidth() + 14), jlimit (240, 900, headH + matrix.getHeight() + footH));
    }
    void paint (Graphics& g) override
    {
        g.fillAll (P().bg1);
        {
            Graphics::ScopedSaveState keep (g);
            g.reduceClipRegion (0, 0, getWidth(), headH);
            g.setOrigin (-vp.getViewPositionX(), 0);
            matrix.paintHead (g);
        }
        g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
        // (2026-12-26, app-8-11) two lines: the last sentence was cut off at the window's own size
        g.drawText ("Click an empty cell to add a send. Click Output to route a track into another track.", 14, getHeight() - footH + 4, getWidth() - 28, 14, Justification::centredLeft, true);
        g.drawText ("On a send: drag its level, click to type it, double-click for 0 dB, right-click to remove it and more.", 14, getHeight() - footH + 19, getWidth() - 28, 14, Justification::centredLeft, true);
    }
    void resized() override
    {
        vp.setBounds (getLocalBounds().withTrimmedTop (headH).withTrimmedBottom (footH));
        matrix.setMinWidth (vp.getWidth() - vp.getScrollBarThickness());
    }
private:
    static constexpr int headH = 40, footH = 38;
    struct View : public Viewport
    {
        std::function<void()> onMove;
        void visibleAreaChanged (const Rectangle<int>&) override { if (onMove) onMove(); }
    };
    RoutingMatrix matrix;
    View vp;
};
