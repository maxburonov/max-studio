#pragma once
// What a script may touch: the project, through this one interface (the app implements it; the tests use a fake).
// A script never sees files, the network, the clock or the audio thread.
#include <string>
#include <vector>

namespace maxscript
{
    struct TrackInfo { int index = 0; std::string name; double volumeDb = 0; bool mute = false, solo = false; };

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
    };
}
