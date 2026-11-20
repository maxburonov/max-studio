#pragma once
// The engine's project (ours; standard C++20): what is to be played, with no UI and no host library in it.
// v0 (docs/engine/PLAN.md part 0 - 2): audio tracks with clips (gain, fades), volume, pan, mute / solo, a master volume.
// Read from a JSON file (tests/engine/cases/*.json) that the yardstick turns into a Tracktion edit too, so both
// engines play the same thing.
#include <map>
#include <string>
#include <vector>

namespace maxengine
{
    enum class PanLaw { linear = 0, minus2point5 = 1, minus3 = 2, minus4point5 = 3, minus6 = 4,
                        comp3 = 5, comp4point5 = 6, comp6 = 7 };      // (the numbers the old projects store)
    enum class Fade { linear = 1, convex = 2, concave = 3, sCurve = 4 };

    struct Clip
    {
        std::string source;                   // a key of Project::sources
        double start = 0, length = 0;         // seconds on the timeline
        double offset = 0;                    // seconds into the source at the clip's start
        double gainDb = 0;
        double fadeIn = 0, fadeOut = 0;       // seconds
        Fade fadeInType = Fade::linear, fadeOutType = Fade::linear;
        bool mute = false;
    };

    struct Track
    {
        std::string name;
        double volumeDb = 0, pan = 0;         // pan -1 .. 1
        bool mute = false, solo = false;
        std::vector<Clip> clips;
    };

    struct Project
    {
        double sampleRate = 48000, length = 0;      // length: seconds to render
        PanLaw panLaw = PanLaw::linear;
        double masterVolumeDb = 0;
        std::map<std::string, std::string> sources; // key -> file (absolute, or next to the project file)
        std::vector<Track> tracks;
        std::string dir;                            // where the project file is

        std::string sourcePath (const std::string& key) const;
        static Project load (const std::string& jsonPath);      // throws std::runtime_error
    };

    // the gains of a fader at `db` panned to `pan` under a law (left, right)
    void panGains (double db, double pan, PanLaw, float& left, float& right);
    // a track's fader + pan as Max Studio plays them (its own rule, review AE1 2026-11-14): the pan law is for MONO
    // sources; a track with a stereo source, and every track under the "linear" (0 dB) law, is balanced instead -
    // 0 dB in the centre, the far side turned down, nothing raised
    void trackGains (double db, double pan, PanLaw, bool stereoSource, float& left, float& right);
    // a fade's gain at alpha 0 .. 1 (0 = silent end)
    float fadeGain (Fade, float alpha);
}
