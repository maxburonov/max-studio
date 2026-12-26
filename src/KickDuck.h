#pragma once
#include "Session.h"
#include "MaxComp.h"

//==============================================================================
// (2026-12-26, ideas-B 6) Duck Under the Kick: Max Compressor on each selected track, its side chain on the kick track, so the
// track steps back while the kick sounds. One undo step; a track that ducks under this kick already gets no second one.
namespace KickDuck
{
    inline const Identifier markID ("maxKickDuck");                      // the compressor this command put there

    // the values it starts with. FET: 1.5 ms down, about 180 ms back, no slow second stage; the kick's sub counts (no high-pass on the
    // key); no make-up, so the track is as loud as before between the kicks
    constexpr float amount = 0.5f;
    constexpr int ratioMode = 3;                                         // 4 : 1

    inline Array<te::AudioTrack*> kicks (te::Edit& e)
    {
        auto kickName = [] (const String& name)
        {
            const auto n = name.toLowerCase();
            if (n.contains ("no kick") || n.contains ("without kick") || n.contains ("kickless")) return false;
            for (auto& w : StringArray::fromTokens (n, " _-.()[]0123456789", {})) if (w.startsWith ("kick") || w == "bd" || w == "kik") return true;
            return false;
        };
        Array<te::AudioTrack*> byName, byIcon;
        for (auto* t : te::getAudioTracks (e))
            if (kickName (t->getName())) byName.add (t);
            else if (t->state[IDs::trackIcon].toString() == "kick") byIcon.add (t);
        return byName.isEmpty() ? byIcon : byName;
    }

    // would the key hear the track itself? Then the kick cannot drive it
    inline bool inTheWay (te::Track& t, te::AudioTrack& kick)
    {
        for (te::Track* k = &kick; k != nullptr; k = k->getParentFolderTrack()) if (k == &t) return true;
        std::set<te::Track*> seen;
        for (te::AudioTrack* k = &kick; k != nullptr && seen.insert (k).second; k = k->getOutput().getDestinationTrack()) if (k == &t) return true;
        for (auto* p : kick.pluginList) if (p->getSidechainSourceID() == t.itemID) return true;
        return false;
    }

    struct Result { int made = 0, there = 0, turned = 0; StringArray left; te::Plugin::Ptr first; };

    // tracks: what was selected (the kick among them is passed over)
    inline Result apply (te::Edit& e, const Array<te::Track::Ptr>& tracks, te::AudioTrack& kick)
    {
        Result r;
        e.getUndoManager().beginNewTransaction ("Duck under the kick");
        for (auto& t : tracks)
        {
            if (t.get() == &kick) continue;
            if (inTheWay (*t, kick)) { r.left.add (t->getName() + " (the kick plays into it)"); continue; }
            if (auto* at = dynamic_cast<te::AudioTrack*> (t.get()); at != nullptr && at->isFrozen (te::Track::anyFreeze)) { r.left.add (t->getName() + " (frozen)"); continue; }
            te::Plugin::Ptr has, ours;
            for (auto* p : t->pluginList)
            {
                const bool comp = dynamic_cast<MaxCompPlugin*> (p) != nullptr || dynamic_cast<te::CompressorPlugin*> (p) != nullptr || p->state.hasProperty (markID);
                if (comp && p->getSidechainSourceID() == kick.itemID && has == nullptr) has = p;
                if (p->state.hasProperty (markID) && ours == nullptr) ours = p;
            }
            if (has != nullptr) { ++r.there; if (r.first == nullptr) r.first = has; continue; }
            if (ours != nullptr)                                         // it ducks under another kick: now under this one
            {
                ours->setSidechainSourceID (kick.itemID); ours->guessSidechainRouting();
                ++r.turned; if (r.first == nullptr) r.first = ours;
                continue;
            }
            ValueTree v (te::IDs::PLUGIN);
            v.setProperty (te::IDs::type, MaxCompPlugin::xmlTypeName, nullptr);
            v.setProperty ("amount", amount, nullptr).setProperty ("ratioMode", ratioMode, nullptr).setProperty ("character", (int) MagicComp::fet, nullptr);
            v.setProperty ("autoMakeup", false, nullptr).setProperty ("softKnee", true, nullptr).setProperty ("scHz", 0.0f, nullptr).setProperty (markID, true, nullptr);
            auto p = e.getPluginCache().createNewPlugin (v);
            if (p == nullptr) { r.left.add (t->getName()); continue; }
            TrackHelpers::insertAtSlot (e, t.get(), p, TrackHelpers::nextSlot (e, t.get()));
            p->setSidechainSourceID (kick.itemID); p->guessSidechainRouting();
            ++r.made; if (r.first == nullptr) r.first = p;
        }
        return r;
    }

    inline String text (const Result& r, const String& kick)              // (the status line holds 70 letters: what was left out first)
    {
        StringArray s;
        if (! r.left.isEmpty()) s.add ("Left out: " + r.left.joinIntoString (", "));
        if (r.made > 0) s.add (String (r.made) + (r.made == 1 ? " track ducks" : " tracks duck") + " under \"" + kick + "\" (Amount = how deep)");
        if (r.turned > 0) s.add (String (r.turned) + (r.turned == 1 ? " track ducks" : " tracks duck") + " under \"" + kick + "\" instead");
        if (r.there > 0) s.add (String (r.there) + (r.there == 1 ? " track ducks" : " tracks duck") + " under it already");
        return s.isEmpty() ? String ("Select the tracks that step back, not only the kick") : s.joinIntoString ("; ");
    }
}
