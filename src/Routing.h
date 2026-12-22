#pragma once
#include "Project.h"

//==============================================================================
// Track groups (A–H): grouped tracks move together — volume (relative dB),
// mute and solo. Works like VCA-style linking without moving tracks into folders.
namespace Groups
{
    inline const Identifier groupID ("maxGroup");
    inline int groupOf (const te::Track& t) { return (int) t.state.getProperty (groupID, 0); }   // 0 = none, 1..8 = A..H
    inline void setGroup (te::Track& t, int g) { t.state.setProperty (groupID, g, nullptr); }
    inline String letter (int g) { return g <= 0 ? String() : String::charToString ((juce_wchar) ('A' + g - 1)); }
    inline Colour colour (int g)
    {
        const uint32 c[] = { 0xffff9f43, 0xff4f8dff, 0xff2bd9c2, 0xffa36bff, 0xffff5fa8, 0xff35e0ff, 0xff3ddc84, 0xffff5a5f };
        return Colour (c[(size_t) jlimit (0, 7, g - 1)]);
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
    te::Edit* lastEdit = nullptr;

    void timerCallback() override
    {
        auto* edit = project.getEditPtr();
        if (edit == nullptr) return;
        if (edit != lastEdit) { last.clear(); lastEdit = edit; }
        auto tracks = te::getAudioTracks (*edit);

        // when more than one track of a group moved in the same tick, the change came from outside the linker (undo /
        // redo, a snapshot, automation): everything is taken as it is - mirroring it again counted it twice
        std::map<int, int> movedInGroup;
        for (auto t : tracks)
            if (auto vp = t->getVolumePlugin(); vp != nullptr)
                if (auto it = last.find (t->itemID); it != last.end())
                    if (std::abs (vp->getVolumeDb() - it->second.db) > 0.001f || t->isMuted (false) != it->second.mute || t->isSolo (false) != it->second.solo)
                        if (auto g = Groups::groupOf (*t); g != 0) ++movedInGroup[g];

        for (auto t : tracks)
        {
            auto vp = t->getVolumePlugin();
            if (vp == nullptr) continue;
            State now { vp->getVolumeDb(), t->isMuted (false), t->isSolo (false) };
            auto it = last.find (t->itemID);
            if (it == last.end()) { last[t->itemID] = now; continue; }
            auto prev = it->second;
            it->second = now;
            auto g = Groups::groupOf (*t);
            if (g == 0) continue;
            if (movedInGroup[g] > 1) continue;

            auto dDb = now.db - prev.db;
            bool volChanged = std::abs (dDb) > 0.001f && ! vp->volParam->isAutomationActive();
            bool muteChanged = now.mute != prev.mute, soloChanged = now.solo != prev.solo;
            if (! (volChanged || muteChanged || soloChanged)) continue;

            for (auto o : tracks)
            {
                if (o == t || Groups::groupOf (*o) != g) continue;
                auto ovp = o->getVolumePlugin();
                if (ovp == nullptr) continue;
                if (volChanged) ovp->setVolumeDb (jlimit (-100.0f, 6.0f, ovp->getVolumeDb() + dDb));
                if (muteChanged) o->setMute (now.mute);
                if (soloChanged) o->setSolo (now.solo);
                last[o->itemID] = { ovp->getVolumeDb(), o->isMuted (false), o->isSolo (false) };
            }
        }
    }
};

//==============================================================================
// Routing matrix: rows = tracks; first column = output (Master or another track),
// then one column per bus (click = send on/off, drag up/down = send level).
class RoutingMatrix : public Component
{
public:
    RoutingMatrix (Project& p) : project (p)
    {
        refresh();
        setSize (jmin (1200, 220 + 110 + buses.size() * 92 + 20), jmin (900, 60 + tracks.size() * 26 + 40));
    }

    void refresh()
    {
        tracks.clear(); buses.clear();
        for (auto t : te::getAudioTracks (project.getEdit())) tracks.add (t);
        for (int b = 0; b < 32; ++b) if (project.getEdit().getAuxBusName (b).isNotEmpty()) buses.add (b);
        repaint();
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.setColour (c.text3);
        g.drawText ("TRACK", 14, 14, nameW, 20, Justification::centredLeft);
        g.drawText ("OUTPUT", 14 + nameW, 14, outW, 20, Justification::centredLeft);
        for (int i = 0; i < buses.size(); ++i)
            g.drawText (String::charToString ((juce_wchar) ('A' + buses[i])) + "  " + project.getEdit().getAuxBusName (buses[i]),
                        colX (i), 14, colW - 4, 20, Justification::centredLeft, true);

        for (int r = 0; r < tracks.size(); ++r)
        {
            auto* t = tracks[r];
            auto y = rowY (r);
            g.setColour (r % 2 ? c.bg2.withAlpha (0.5f) : Colours::transparentBlack);
            g.fillRect (8, y, getWidth() - 16, rowH);
            g.setColour (TrackHelpers::colourOf (*t)); g.fillRect (10, y + 4, 3, rowH - 8);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText (t->getName(), 18, y, nameW - 8, rowH, Justification::centredLeft, true);

            auto out = t->getOutput().getDestinationTrack();
            auto outBox = Rectangle<int> (14 + nameW, y + 3, outW - 10, rowH - 6);
            g.setColour (c.bg0); g.fillRoundedRectangle (outBox.toFloat(), 4.0f);
            g.setColour (out ? c.accent2 : c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (out ? String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + out->getName() : String ("Master"), outBox.reduced (6, 0), Justification::centredLeft, true);

            for (int i = 0; i < buses.size(); ++i)
            {
                auto cell = Rectangle<int> (colX (i), y + 3, colW - 10, rowH - 6).toFloat();
                auto* send = sendFor (*t, buses[i]);
                if (isBusReturn (*t, buses[i])) { g.setColour (c.text3); g.drawText ("return", cell, Justification::centred); continue; }
                if (send != nullptr)
                {
                    auto lvl = jlimit (0.0f, 1.0f, (send->getGainDb() + 60.0f) / 66.0f);
                    g.setColour (c.accent.withAlpha (0.25f)); g.fillRoundedRectangle (cell, 4.0f);
                    g.setColour (c.accent); g.fillRoundedRectangle (cell.withWidth (cell.getWidth() * lvl), 4.0f);
                    g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                    g.drawText (String (send->getGainDb(), 1) + " dB", cell, Justification::centred);
                }
                else
                {
                    g.setColour (c.line2); g.drawRoundedRectangle (cell.reduced (0.5f), 4.0f, 1.0f);
                    g.setColour (c.text3); g.drawText ("+", cell, Justification::centred);
                }
            }
        }
        g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText ("Click a cell to add / remove a send, drag up/down for level. Click Output to route a track into another track.",
                    14, getHeight() - 26, getWidth() - 28, 20, Justification::centredLeft);
    }

    void mouseDown (const MouseEvent& e) override
    {
        dragSend = nullptr;
        auto r = rowAt (e.y);
        if (! isPositiveAndBelow (r, tracks.size())) return;
        auto* t = tracks[r];
        if (e.x >= 14 + nameW && e.x < 14 + nameW + outW) { showOutputMenu (*t); return; }
        for (int i = 0; i < buses.size(); ++i)
            if (e.x >= colX (i) && e.x < colX (i) + colW - 10)
            {
                if (isBusReturn (*t, buses[i])) return;
                if (auto* s = sendFor (*t, buses[i])) { dragSend = s; dragStartDb = s->getGainDb(); moved = false; }
                else addSend (*t, buses[i]);
                repaint();
                return;
            }
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragSend == nullptr) return;
        if (std::abs (e.getDistanceFromDragStartY()) > 3) moved = true;
        dragSend->setGainDb (jlimit (-60.0f, 6.0f, dragStartDb - e.getDistanceFromDragStartY() * 0.3f));
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        if (dragSend != nullptr && ! moved && dragSend->getOwnerTrack() != nullptr) dragSend->deleteFromParent();   // plain click on an active send = remove
        dragSend = nullptr;
        repaint();
    }

private:
    Project& project;
    Array<te::AudioTrack*> tracks;
    Array<int> buses;
    static constexpr int nameW = 200, outW = 120, colW = 92, rowH = 26;
    ReferenceCountedObjectPtr<te::AuxSendPlugin> dragSend;      // (review A3)
    float dragStartDb = 0;
    bool moved = false;

    int colX (int i) const { return 14 + nameW + outW + i * colW; }
    int rowY (int r) const { return 44 + r * rowH; }
    int rowAt (int y) const { return y < 44 ? -1 : (y - 44) / rowH; }

    static te::AuxSendPlugin* sendFor (te::AudioTrack& t, int bus)
    {
        for (auto p : t.pluginList)
            if (auto s = dynamic_cast<te::AuxSendPlugin*> (p)) if (s->getBusNumber() == bus) return s;
        return nullptr;
    }

    static bool isBusReturn (te::AudioTrack& t, int bus)
    {
        for (auto p : t.pluginList)
            if (auto r = dynamic_cast<te::AuxReturnPlugin*> (p)) if (r->busNumber == bus) return true;
        return false;
    }

    void addSend (te::AudioTrack& t, int bus)
    {
        auto& edit = project.getEdit();
        if (auto s = dynamic_cast<te::AuxSendPlugin*> (edit.getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
        {
            s->busNumber = bus;
            auto idx = t.pluginList.indexOf (t.getVolumePlugin());
            t.pluginList.insertPlugin (*s, idx < 0 ? -1 : idx + 1, nullptr);
            s->setGainDb (-12.0f);
        }
    }

    void showOutputMenu (te::AudioTrack& t)
    {
        PopupMenu m;
        auto* cur = t.getOutput().getDestinationTrack();
        m.addItem ("Master", true, cur == nullptr, [this, &t] { t.getOutput().setOutputToDefaultDevice (false); repaint(); });
        m.addSeparator();
        for (auto* o : tracks)
            if (o != &t && o->getOutput().getDestinationTrack() != &t)
                m.addItem (String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + o->getName(), true, cur == o, [this, &t, o] { t.getOutput().setOutputToTrack (o); repaint(); });
        m.showMenuAsync ({});
    }
};
