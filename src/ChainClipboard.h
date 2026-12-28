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

    // (2026-11-14, review W9) which open project a copy came from: track IDs are only matched inside the same one
    // (IDs are numbered 1, 2, 3 ... in every project, so another project's ID pointed at an unrelated track)
    inline String projectToken (te::Edit&)       // (always the open one; 2026-12-26, c5-4: its serial, the address can come back)
    {
        static const String session = String::toHexString (Random::getSystemRandom().nextInt64());
        return session + ":" + String (LiveEdit::serial);
    }

    // a copied plug-in's state made ready for this project: no automation (it belonged to the other track's
    // timeline) and fresh IDs for the plug-in AND everything inside it (a rack's inner plug-ins, modifiers ...)
    inline void prepareForPaste (te::Edit& edit, ValueTree& s)
    {
        std::function<void (ValueTree&)> strip = [&] (ValueTree& v)
        {
            for (int i = v.getNumChildren(); --i >= 0;)
            {
                auto c = v.getChild (i);
                if (c.hasType (te::IDs::AUTOMATIONCURVE)) v.removeChild (i, nullptr);
                else strip (c);
            }
        };
        strip (s);
        te::EditItemID::remapIDs (s, nullptr, edit);
    }

    // ---- plug-ins ----
    inline int copyPlugins (te::Edit& edit, te::Track* track)   // nullptr: the master
    {
        auto* list = TrackHelpers::pluginListFor (edit, track);
        if (list == nullptr) return 0;
        const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);      // (2026-12-26, session-26: a copy emptied Redo)
        ValueTree v ("MAXCHAIN");
        v.setProperty ("project", projectToken (edit), nullptr);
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
                if (v.hasProperty ("project") && v["project"].toString() != projectToken (edit)) s.removeProperty (te::IDs::sidechainSourceID, nullptr);   // (2026-12-24) another project's track number means another track here
                prepareForPaste (edit, s);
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
    // a send's tap, and the index for a tap: as the channel strip places them (TrackHelpers)
    inline int sendTapOf (te::AudioTrack& t, te::Plugin& send)   { return TrackHelpers::sendTapOf (t, send); }
    inline int indexForTap (te::AudioTrack& t, int tap)          { return TrackHelpers::indexForTap (t, tap); }

    // (2026-12-26, code-6) bus numbers are a project's own: a bus is told by its name (its track's, as the strip shows it, else its own),
    // and found by it here
    inline String busName (te::Edit& edit, int bus)
    {
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p); r != nullptr && r->busNumber.get() == bus)
                if (auto* t = r->getOwnerTrack()) return t->getName().substring (0, 20);
        return edit.getAuxBusName (bus);
    }
    inline int busNamed (te::Edit& edit, const String& name)      // -1: none. One that plays into a track first
    {
        if (name.isEmpty()) return -1;
        for (auto* p : te::getAllPlugins (edit, false))
            if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (p)) if (busName (edit, r->busNumber.get()).equalsIgnoreCase (name)) return r->busNumber.get();
        for (int k = 0; k < 32; ++k) if (edit.getAuxBusName (k).equalsIgnoreCase (name)) return k;
        return -1;
    }

    inline void copyRouting (te::AudioTrack& t)
    {
        const ScopedValueSetter<bool> noUndo (te::ExternalPlugin::flushWithoutUndo, true);      // (2026-12-26, session-26)
        ValueTree v ("MAXROUTING");
        v.setProperty ("project", projectToken (t.edit), nullptr);
        auto& o = t.getOutput();
        if (o.outputsToNone()) v.setProperty ("out", "none", nullptr);
        else if (auto* dst = o.getDestinationTrack()) { v.setProperty ("out", "track", nullptr); v.setProperty ("dest", dst->itemID.toString(), nullptr); v.setProperty ("destName", dst->getName(), nullptr); }
        else if (o.usesDefaultAudioOut()) v.setProperty ("out", "master", nullptr);
        else { v.setProperty ("out", "device", nullptr); v.setProperty ("device", o.getOutputDeviceID(), nullptr); }
        for (auto p : t.pluginList)
            if (isSend (*p))
            {
                p->flushPluginStateToValueTree(); auto s = p->state.createCopy(); s.removeProperty (te::IDs::id, nullptr);
                // where it taps the channel (0 after the fader, 1 before it, 2 before the inserts): kept on paste
                s.setProperty ("maxTap", sendTapOf (t, *p), nullptr);
                s.setProperty ("maxBusName", busName (t.edit, dynamic_cast<te::AuxSendPlugin*> (p)->getBusNumber()), nullptr);
                v.appendChild (s, nullptr);
            }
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
    // leftOut: what had no place in this project (a copy from another one), for the status line
    inline int pasteRouting (te::Edit& edit, const Array<te::AudioTrack*>& targets, String* leftOut = nullptr)
    {
        auto v = routingToPaste(); if (! v.isValid()) return 0;
        v = v.createCopy();
        const bool foreign = v["project"].toString() != projectToken (edit);
        // (2026-12-26, code-6) from another project: each send to the bus of the same name here, or not at all
        StringArray gone;
        if (foreign)
            for (int i = v.getNumChildren(); --i >= 0;)
            {
                auto s = v.getChild (i);
                const auto name = s["maxBusName"].toString();
                if (const int b = busNamed (edit, name); b >= 0) { s.setProperty (te::IDs::busNum, b, nullptr); continue; }
                gone.add (name.isNotEmpty() ? "the send to " + name : String ("a send"));
                v.removeChild (i, nullptr);
            }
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
                if (! foreign)
                    for (auto at : te::getAudioTracks (edit)) if (at->itemID.toString() == v["dest"].toString()) dst = at;
                if (dst == nullptr) for (auto at : te::getAudioTracks (edit)) if (at->getName() == v["destName"].toString()) dst = at;   // another project: by name
                if (dst != nullptr && dst != t && ! dst->getOutput().feedsInto (t)) o.setOutputToTrack (dst);
                else if (dst == nullptr) gone.addIfNotAlreadyThere ("the output to " + v["destName"].toString());
            }
            for (auto p : t->pluginList.getPlugins()) if (isSend (*p)) p->deleteFromParent();
            // (2026-12-26, mixer-37) after the fader and dry: each goes in at the same place, so the last one first; before the
            // fader each goes after the one before it. The order stays the copy's
            std::vector<ValueTree> order;
            for (auto c : v) if ((int) c.getProperty ("maxTap", 0) == 1) order.push_back (c);
            for (int i = v.getNumChildren(); --i >= 0;) if ((int) v.getChild (i).getProperty ("maxTap", 0) != 1) order.push_back (v.getChild (i));
            for (auto& c : order)
            {
                auto s = c.createCopy(); s.removeProperty (te::IDs::id, nullptr);
                s.removeProperty ("maxBusName", nullptr);
                const int tap = (int) s.getProperty ("maxTap", 0);        // (kept on the send: mixer-19)
                prepareForPaste (edit, s);
                if (auto p = edit.getPluginCache().createNewPlugin (s))
                    t->pluginList.insertPlugin (p, indexForTap (*t, tap), nullptr);
            }
            ++n;
        }
        if (leftOut != nullptr) *leftOut = gone.joinIntoString (", ");
        return n;
    }
}
