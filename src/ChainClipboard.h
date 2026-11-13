#pragma once
// (user 2026-11-13) a track's whole plug-in chain, and its routing, copied from one track and pasted onto others
// (the track menu: Copy plug-ins / Paste plug-ins - replace or add / Copy routing / Paste routing; on the selection).
//   plug-ins: every effect in its slot with its full state (third-party ones too) and the instrument when there is one;
//             the fader, meter, sends and a bus's return are not part of it.
//   routing:  where the track goes (master, another track, a device, none) and its sends (bus, level, on/off, tap).
// The copies live here for the session and as text on the system clipboard (MAXCHAIN: / MAXROUTING:), so they also
// go from one project to another. Each paste is one undo step.
#include "Session.h"

namespace ChainClipboard
{
    inline ValueTree& chain()   { static ValueTree v; return v; }
    inline ValueTree& routing() { static ValueTree v; return v; }

    inline bool isSend (te::Plugin& p) { return dynamic_cast<te::AuxSendPlugin*> (&p) != nullptr; }

    // ---- plug-ins ----
    inline int copyPlugins (te::Edit& edit, te::Track* track)   // nullptr: the master
    {
        auto* list = TrackHelpers::pluginListFor (edit, track);
        if (list == nullptr) return 0;
        ValueTree v ("MAXCHAIN");
        if (track != nullptr)
            if (auto inst = TrackHelpers::findInstrument (track))
            { inst->flushPluginStateToValueTree(); auto s = inst->state.createCopy(); s.removeProperty (te::IDs::id, nullptr); s.setProperty ("maxChainInstrument", true, nullptr); v.appendChild (s, nullptr); }
        for (auto& s : TrackHelpers::fxSlots (*list))
        {
            s.second->flushPluginStateToValueTree();
            auto c = s.second->state.createCopy(); c.removeProperty (te::IDs::id, nullptr);
            c.setProperty (TrackHelpers::maxSlot, s.first, nullptr);
            v.appendChild (c, nullptr);
        }
        chain() = v;
        if (auto xml = v.createXml()) SystemClipboard::copyTextToClipboard ("MAXCHAIN:" + xml->toString (XmlElement::TextFormat().singleLine()));
        return v.getNumChildren();
    }

    inline ValueTree chainToPaste()
    {
        auto t = SystemClipboard::getTextFromClipboard();
        if (t.startsWith ("MAXCHAIN:")) if (auto xml = parseXML (t.fromFirstOccurrenceOf ("MAXCHAIN:", false, false))) { auto v = ValueTree::fromXml (*xml); if (v.hasType ("MAXCHAIN")) return v; }
        return chain();
    }
    inline bool hasPlugins() { return chainToPaste().isValid(); }

    // replace: the target's effects (and instrument, when the copy has one) go first; add: the copy goes after them
    inline int pastePlugins (te::Edit& edit, const Array<te::Track*>& targets, bool replace)
    {
        auto v = chainToPaste(); if (! v.isValid()) return 0;
        edit.getUndoManager().beginNewTransaction (replace ? "Paste plug-ins (replace)" : "Paste plug-ins (add)");
        int n = 0;
        for (auto* track : targets)
        {
            auto* list = TrackHelpers::pluginListFor (edit, track);
            if (list == nullptr) continue;
            const bool canHoldInstrument = dynamic_cast<te::AudioTrack*> (track) != nullptr;
            if (replace)
                for (auto& s : TrackHelpers::fxSlots (*list)) s.second->deleteFromParent();
            int base = replace ? 0 : TrackHelpers::nextSlot (edit, track) - 1;
            for (auto c : v)
            {
                auto s = c.createCopy(); s.removeProperty (te::IDs::id, nullptr);
                const bool inst = (bool) s.getProperty ("maxChainInstrument", false); s.removeProperty ("maxChainInstrument", nullptr);
                if (inst && ! canHoldInstrument) continue;
                if (inst && ! replace && TrackHelpers::findInstrument (track) != nullptr) continue;   // add: the target keeps its own instrument
                if (auto p = edit.getPluginCache().createNewPlugin (s))
                {
                    const int slot = inst ? 0 : base + (int) s.getProperty (TrackHelpers::maxSlot, 1);
                    TrackHelpers::insertAtSlot (edit, track, p, inst ? 0 : jmax (1, slot));
                    ++n;
                }
            }
        }
        return n;
    }

    // ---- routing ----
    inline void copyRouting (te::AudioTrack& t)
    {
        ValueTree v ("MAXROUTING");
        auto& o = t.getOutput();
        if (o.outputsToNone()) v.setProperty ("out", "none", nullptr);
        else if (auto* dst = o.getDestinationTrack()) { v.setProperty ("out", "track", nullptr); v.setProperty ("dest", dst->itemID.toString(), nullptr); v.setProperty ("destName", dst->getName(), nullptr); }
        else if (o.usesDefaultAudioOut()) v.setProperty ("out", "master", nullptr);
        else { v.setProperty ("out", "device", nullptr); v.setProperty ("device", o.getOutputDeviceID(), nullptr); }
        for (auto p : t.pluginList)
            if (isSend (*p)) { p->flushPluginStateToValueTree(); auto s = p->state.createCopy(); s.removeProperty (te::IDs::id, nullptr); v.appendChild (s, nullptr); }
        routing() = v;
        if (auto xml = v.createXml()) SystemClipboard::copyTextToClipboard ("MAXROUTING:" + xml->toString (XmlElement::TextFormat().singleLine()));
    }

    inline ValueTree routingToPaste()
    {
        auto t = SystemClipboard::getTextFromClipboard();
        if (t.startsWith ("MAXROUTING:")) if (auto xml = parseXML (t.fromFirstOccurrenceOf ("MAXROUTING:", false, false))) { auto v = ValueTree::fromXml (*xml); if (v.hasType ("MAXROUTING")) return v; }
        return routing();
    }
    inline bool hasRouting() { return routingToPaste().isValid(); }

    // the output and the sends of the copy replace the target's; a target that would feed itself keeps its output
    inline int pasteRouting (te::Edit& edit, const Array<te::AudioTrack*>& targets)
    {
        auto v = routingToPaste(); if (! v.isValid()) return 0;
        edit.getUndoManager().beginNewTransaction ("Paste routing");
        int n = 0;
        for (auto* t : targets)
        {
            auto& o = t->getOutput(); const auto out = v["out"].toString();
            if (out == "none") o.setOutputToNone();
            else if (out == "master") o.setOutputToDefaultDevice (false);
            else if (out == "device") o.setOutputToDeviceID (v["device"].toString());
            else if (out == "track")
            {
                te::AudioTrack* dst = nullptr;
                for (auto at : te::getAudioTracks (edit)) if (at->itemID.toString() == v["dest"].toString()) dst = at;
                if (dst == nullptr) for (auto at : te::getAudioTracks (edit)) if (at->getName() == v["destName"].toString()) dst = at;   // another project: by name
                if (dst != nullptr && dst != t && ! dst->getOutput().feedsInto (t)) o.setOutputToTrack (dst);
            }
            for (auto p : t->pluginList.getPlugins()) if (isSend (*p)) p->deleteFromParent();
            for (auto c : v)
            {
                auto s = c.createCopy(); s.removeProperty (te::IDs::id, nullptr);
                if (auto p = edit.getPluginCache().createNewPlugin (s))
                {
                    auto idx = t->pluginList.indexOf (t->getVolumePlugin());
                    t->pluginList.insertPlugin (p, idx < 0 ? -1 : idx + 1, nullptr);   // after the fader, as a new send is made
                }
            }
            ++n;
        }
        return n;
    }
}
