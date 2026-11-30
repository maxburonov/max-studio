#pragma once
// What a script may touch: the project, through this one interface (the app implements it; the tests use a fake).
// A script never sees files, the network, the clock or the audio thread.
#include <string>
#include <vector>

namespace maxscript
{
    // (every index the Host sees is 0-based; Lua sees 1-based)
    struct TrackInfo { int index = 0; std::string name; double volumeDb = 0; bool mute = false, solo = false; };
    struct ClipInfo { int index = 0; std::string name; double start = 0, length = 0; bool mute = false; double gainDb = 0; bool isMidi = false; };
    struct PluginInfo { int index = 0; std::string name; bool enabled = true; };
    struct ParamInfo { int index = 0; std::string name; double value = 0; std::string text; };      // value 0..1 (the knob's travel)

    class Host
    {
    public:
        virtual ~Host() = default;
        // one script = one undo step: begin before the first change, end after the last (ok = false: the host undoes it)
        virtual void beginUndo (const std::string& /*scriptName*/) {}
        virtual void endUndo (bool /*ok*/) {}
        virtual void log (const std::string& /*line*/) {}

        virtual std::vector<TrackInfo> tracks() { return {}; }
        virtual bool setTrackName (int /*index*/, const std::string&) { return false; }
        virtual bool setTrackVolumeDb (int /*index*/, double) { return false; }
        virtual bool setTrackMute (int /*index*/, bool) { return false; }
        virtual bool setTrackSolo (int /*index*/, bool) { return false; }
        virtual double cursor() { return 0; }                          // seconds
        virtual bool setCursor (double /*seconds*/) { return false; }
        virtual double tempo() { return 120; }
        virtual bool addMarker (double /*seconds*/, const std::string& /*name*/) { return false; }

        // clips of a track, in start order as the host keeps them
        virtual std::vector<ClipInfo> clips (int /*track*/) { return {}; }
        virtual bool setClipMute (int /*track*/, int /*clip*/, bool) { return false; }
        virtual bool setClipGainDb (int /*track*/, int /*clip*/, double) { return false; }
        virtual bool moveClip (int /*track*/, int /*clip*/, double /*startSeconds*/) { return false; }       // keeps its length
        virtual bool splitClip (int /*track*/, int /*clip*/, double /*seconds*/) { return false; }
        virtual bool deleteClip (int /*track*/, int /*clip*/) { return false; }
        // the plug-ins of a track's chain (not the fader, not the meter)
        virtual std::vector<PluginInfo> plugins (int /*track*/) { return {}; }
        virtual bool setPluginEnabled (int /*track*/, int /*plugin*/, bool) { return false; }
        virtual std::vector<ParamInfo> params (int /*track*/, int /*plugin*/) { return {}; }
        virtual bool setParam (int /*track*/, int /*plugin*/, int /*param*/, double /*value01*/) { return false; }
    };
}
