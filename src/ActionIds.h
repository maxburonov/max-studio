#pragma once
#include "Common.h"

//==============================================================================
// (2026-12-26, commands-4) The numbers of the Action List's own actions ("Strip Silence", "Copy Plug-ins" ...). The key map,
// the place-only shortcuts and the toolbar keep an action by its number; the number was its place in the list, so an action
// added in the middle moved every shortcut after it onto another action. Now a number belongs to an action for good:
//   - the actions of 0.1.177 keep the number they had there (the table below: number = base + place in the table);
//   - every other action gets one made from its key (the name it was first added with), wherever it stands in the list.
// So: never move, remove or rename a line of the table (an action that is gone keeps its line). An action that gets a new
// name keeps its old one as Extra::key.
namespace ActionIds
{
    static constexpr int base = 10000, hashBase = 11000, macroBase = 20000;

    inline const StringArray& table()
    {
        static const char* const names[] = {
            "Strip Silence", "Normalize Clip (peak -1 dB)", "Gain Staging (RMS -18 dBFS)", "Audio Quantize 100%", "Audio Quantize 50%",
            "Warp Transients to Grid", "Warp to 6/8 Feel (by the beat)", "Warp Transients to 1/8 Triplets",
            "Audio Quantize to 6/8 Feel (1/8 triplets, cut)", "Follow Project Tempo", "Follow Project Key", "Follow Chord Track", "Reverse Clip",
            "Save FX Chain...", "Freeze / Unfreeze Track", "AI: Name, Icon & Colour Tracks", "AI: Rename Every Audio Track",
            "AI: What Is On This Track?", "AI: Drum Beat Trap", "AI: Drum Beat Boom Bap", "AI: Drum Beat House", "AI: Drum Beat Pop",
            "AI: Drum Beat Reggaeton", "AI: Drum Beat Afrobeats", "AI: Chord Progression", "AI: Find Song Parts", "AI: Balance the Mix",
            "AI: 808 Line", "AI: Bass Line", "AI: Melody", "Chop Sample to Step Rack", "Comp Takes...", "Convert Audio to MIDI: Melody",
            "Convert Audio to MIDI: Drums", "Convert Audio to MIDI: Polyphonic", "Stem Splitter\xe2\x80\xa6", "Match to Reference\xe2\x80\xa6",
            "Match to Reference: Open the Result in Melodyne (to fix by hand)", "Auto FX\xe2\x80\xa6",
            "Gain Staging: Every Audio Clip in the Project (RMS -18 dBFS)", "Open in External Editor 2", "Choose External Editors...",
            "Tempo Detect: Set Project Tempo from Clip", "Tempo Detect: Follow the Playing (tempo map)", "MIDI Learn (on/off)",
            "MIDI Controller Mappings...", "Capture MIDI (keep what was just played)", "Add Clip FX...", "Load FX Chain...", "Store Mix Snapshot 1",
            "Recall Mix Snapshot 1", "Store Mix Snapshot 2", "Recall Mix Snapshot 2", "Store Mix Snapshot 3", "Recall Mix Snapshot 3",
            "Store Mix Snapshot 4", "Recall Mix Snapshot 4", "Restore Plugins Taken Out in Safe Mode", "Open in Safe Mode...", "Render Queue...",
            "Rebuild Song...", "Learn my sounds...", "Learn my sounds: stop", "Bounce in Place at Once (last settings)",
            "Select Following on the Same Track", "Select Everything on the Same Track", "Select Inside Locators", "Select Muted Clips",
            "Select Overlapped Clips", "Select Same-Coloured Clips", "Select Similar Clips", "Select Equal Clips", "Deselect Outside Locators",
            "Invert Selection", "Deselect All", "Remove Overlaps", "Start to the Previous Clip", "End to the Next Clip", "Fill Between Locators",
            "Crop Outside Locators", "Move Clips to Playhead", "Move Clips to Selected Track", "Shuffle Left (close the gaps)",
            "Shuffle Right (close the gaps)", "Add to Render Queue", "Spectrum Analyzer (full screen)", "Save Layout 1", "Recall Layout 1",
            "Save Layout 2", "Recall Layout 2", "Save Layout 3", "Recall Layout 3", "Save Layout 4", "Recall Layout 4", "Save Layout 5",
            "Recall Layout 5", "Media Browser: Dock Right / Bottom", "Dropped Loops Follow Tempo & Key (on/off)",
            "New Tracks Start with EQ (on/off)", "Overlapping Clips: Layer (on/off)", "Explode Overlapping Clips to New Tracks",
            "Copy Plug-ins (FX Chain)", "Paste Plug-ins (Replace)", "Paste Plug-ins (Add After)", "Copy Routing (Output and Sends)", "Paste Routing",
            "Copy Plug-ins and Routing", "Paste Plug-ins and Routing (Replace)", "Re-colour Tracks by Type", "AI: Name the Selected Tracks",
            "Bypass All Plug-ins on the Selected Track (on/off)", "Max Guide: Analyse the Selected Track (Key and Tempo)",
            "Max Guide: Set the Project's Key to the Found One", "Max Guide: Set the Project's Tempo to the Found One",
            "Reload Plug-ins That Did Not Load", "Max AI: My Notes\xe2\x80\xa6", "Max AI: Think with Claude - signed in",
            "Max AI: Think with Claude - API key", "Max AI: Think with Simple - offline", "Max AI: Clear the Conversation",
            "Renders into the Project Folder (on/off)", "Metronome: Only While Recording (on/off)"
        };
        static const StringArray t = [] { StringArray a; for (auto* n : names) a.add (String (CharPointer_UTF8 (n))); return a; }();
        return t;
    }

    // an action of the table that is gone, and the command that does the same (set by the main window)
    inline std::map<String, int>& replaced() { static std::map<String, int> m; return m; }

    inline int forKey (const String& key)
    {
        if (auto r = replaced().find (key); r != replaced().end()) return r->second;
        if (const int i = table().indexOf (key); i >= 0) return base + i;
        return hashBase + (int) ((uint32) key.hashCode() % (uint32) (macroBase - hashBase - 100));
    }

    // a number written by 0.1.177 or before (a place in its list) -> the action's number now; 0: no such action
    inline int fromOldNumber (int id)
    {
        if (id < base || id >= macroBase) return id;
        return isPositiveAndBelow (id - base, table().size()) ? forKey (table()[id - base]) : 0;
    }

    // a key map written by 0.1.177 or before: it has each action's name too, which is right even when the number is from an
    // older list. No known name: by the number (`numbersToo`: the settings of this Mac), or the shortcut is left out
    inline void fixOldKeyMap (XmlElement& xml, bool numbersToo)
    {
        for (int i = xml.getNumChildElements(); --i >= 0;)
        {
            auto* c = xml.getChildElement (i);
            const int id = c->getStringAttribute ("commandId").getHexValue32();
            if (id < base || id >= macroBase) continue;
            auto name = c->getStringAttribute ("description");
            if (name.startsWith ("Open in ") && ! table().contains (name)) name = "Open in External Editor 2";      // (it showed the editor's name)
            const int now = table().contains (name) ? forKey (name) : numbersToo ? fromOldNumber (id) : 0;
            if (now == 0) xml.removeChildElement (c, true);
            else c->setAttribute ("commandId", String::toHexString (now));
        }
    }

    // once: the settings that keep actions by number. The old values stay beside them ("... before 0.1.178")
    inline void migrateSettingsOnce()
    {
        auto& s = Settings::get();
        if (s.getIntValue ("actionIds", 1) >= 2) return;
        auto keep = [&s] (const String& key) { if (s.containsKey (key)) s.setValue (key + " before 0.1.178", s.getValue (key)); };
        keep ("keyMappings"); keep ("contextKeys"); keep ("toolbarItems");
        if (auto xml = s.getXmlValue ("keyMappings"))
        {
            fixOldKeyMap (*xml, true);
            s.setValue ("keyMappings", xml.get());
        }
        if (s.getValue ("contextKeys").isNotEmpty())
        {
            StringArray out;
            for (auto& l : StringArray::fromLines (s.getValue ("contextKeys")))
            {
                auto p = StringArray::fromTokens (l, "\t", {});
                if (p.size() < 3) continue;
                if (const int id = fromOldNumber (p[2].getIntValue()); id != 0) out.add (p[0] + "\t" + p[1] + "\t" + String (id));
            }
            s.setValue ("contextKeys", out.joinIntoString ("\n"));
        }
        if (s.getValue ("toolbarItems").isNotEmpty())
        {
            StringArray out;
            for (auto& t : StringArray::fromTokens (s.getValue ("toolbarItems"), ",", {}))
                if (const int old = t.getIntValue(), id = fromOldNumber (old); id != 0 || old == 0) out.add (String (id));       // (0: a separator)
            s.setValue ("toolbarItems", out.joinIntoString (","));
        }
        s.setValue ("actionIds", 2);
        s.saveIfNeeded();
    }

    // a shortcut of the user's own wins over a standard one that came later on the same key (JUCE keeps both, and the
    // command that stands first in the list ran)
    inline void ownKeysFirst (KeyPressMappingSet& km, ApplicationCommandManager& cm, const XmlElement& xml)
    {
        for (auto* c : xml.getChildWithTagNameIterator ("MAPPING"))
        {
            const int id = c->getStringAttribute ("commandId").getHexValue32();
            const auto key = KeyPress::createFromDescription (c->getStringAttribute ("key"));
            if (! key.isValid() || cm.getCommandForID (id) == nullptr) continue;
            km.removeKeyPress (key);
            km.addKeyPress (id, key);
        }
    }
}
