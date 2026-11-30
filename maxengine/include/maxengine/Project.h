#pragma once
// The engine's project (ours; standard C++20): what is to be played, with no UI and no host library in it.
// So far (docs/engine/PLAN.md part 0 - 2, 4): audio tracks with clips (gain, fades), MIDI clips into instruments, volume,
// pan, mute / solo, folder buses, sends to bus tracks, a master volume.
// Read from a JSON file (tests/engine/cases/*.json) that the yardstick turns into a Tracktion edit too, so both
// engines play the same thing.
#include "maxengine/Processor.h"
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
        // round eight (2026-12-01), each measured against the reference (cases 33 - 35):
        bool reversed = false;                // the same piece of the source (offset .. offset + length) played backwards
        double loopStart = 0, loopLength = 0; // loopLength > 0: the clip repeats this piece of the SOURCE (seconds from the file's start):
                                              // frame t of the clip plays source frame loopStart + ((offset + t) mod loopLength)
        double pan = 0;                       // -1 .. 1; a STEREO source is balanced (left x (1 - pan), right x (1 + pan)), a mono one ignores it
    };

    // MIDI: a note, its start and length in seconds from the start of its clip (the app works the beats out through the tempo
    // map: Tempo), and a clip of them on a track's timeline. A note that starts after the clip's end is not played; one that
    // runs over it is cut there.
    struct MidiNote { double start = 0, length = 0; int note = 60, velocity = 100, channel = 0; };
    struct MidiClip { double start = 0, length = 0; std::vector<MidiNote> notes; bool mute = false; };

    // an automation point: a time and a value, a straight line to the next point. Volume: dB (the line runs in the
    // fader's own scale, as the projects store it - not in dB); pan: -1 .. 1. Before the first point and after the
    // last the value holds.
    struct AutoPoint { double time = 0, value = 0; };

    // a send: a copy of the track to a bus, taken before the fader ("pre") or after the fader and pan
    struct Send { int bus = 0; double gainDb = 0; bool pre = false; bool mute = false; };

    struct Track
    {
        std::string name;
        double volumeDb = 0, pan = 0;         // pan -1 .. 1
        bool mute = false, solo = false;
        std::vector<Clip> clips;
        std::vector<MidiClip> midiClips;      // played into the inserts that accept MIDI (an instrument); a track of them counts as stereo
        bool folder = false;                  // a folder bus: the tracks whose `parent` it is play through its fader
        int parent = -1;                      // the folder this track is in (an index into Project::tracks), or -1
        int returnBus = -1;                   // the bus whose sends come in at this track's start (a bus track), or -1
        std::vector<Send> sends;
        std::vector<AutoPoint> volumeAutomation, panAutomation;      // when not empty they replace volumeDb / pan
        std::vector<Insert> inserts;          // in order, before the fader (and before the pre-fader sends) unless `chain` says
        // the track's chain when it is not the usual one: every insert, send and the fader once, in the order the
        // signal meets them ("a plug-in after the fader", "a send between two plug-ins"). Empty: the inserts, the
        // pre-fader sends, the fader, the other sends.
        struct Step { enum Kind { insert, send, fader } kind = fader; int index = 0; };
        std::vector<Step> chain;
        std::vector<Step> resolvedChain() const;      // throws std::runtime_error when `chain` names something twice or not at all
    };

    struct Project
    {
        double sampleRate = 48000, length = 0;      // length: seconds to render
        PanLaw panLaw = PanLaw::linear;
        double masterVolumeDb = 0;
        std::map<std::string, std::string> sources; // key -> file (absolute, or next to the project file)
        std::vector<Track> tracks;
        std::vector<Insert> masterInserts;          // on the sum of the tracks, before the master volume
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
    // the fader's own scale (0 .. 1 and a little over; 0 dB at about 0.74): where automation lines are straight
    double faderPosition (double db);
    double faderDb (double position);
    // a curve's value at a time
    double automationValue (const std::vector<AutoPoint>&, double time, bool volume);      // volume: dB in, dB out, straight in the fader's scale
    // a fade's gain at alpha 0 .. 1 (0 = silent end)
    float fadeGain (Fade, float alpha);
}
