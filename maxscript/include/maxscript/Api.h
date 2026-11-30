#pragma once
// The Max Script API as one text: what Max AI is told (so it cannot invent functions), what docs/script/API.md shows, and what the
// tests compare with the functions the sandbox really has (every name below must exist, and every function must be named here).
#include <string>
#include <vector>

namespace maxscript
{
    constexpr int apiVersion = 2;

    // one line per function: `name(args) -> result`: what it does. Indices are 1-based. Volumes in dB, times in seconds, parameter values 0..1.
    inline const char* apiReference()
    {
        return
            "max.tracks() -> list of {index, name, volumeDb, mute, solo}: the audio tracks\n"
            "max.setTrackName(track, name) -> ok\n"
            "max.setTrackVolumeDb(track, db) -> ok\n"
            "max.setTrackMute(track, bool) -> ok\n"
            "max.setTrackSolo(track, bool) -> ok\n"
            "max.clips(track) -> list of {index, name, start, length, mute, gainDb, isMidi}\n"
            "max.setClipMute(track, clip, bool) -> ok\n"
            "max.setClipGainDb(track, clip, db) -> ok (audio clips)\n"
            "max.moveClip(track, clip, startSeconds) -> ok: the clip keeps its length\n"
            "max.splitClip(track, clip, seconds) -> ok\n"
            "max.deleteClip(track, clip) -> ok\n"
            "max.plugins(track) -> list of {index, name, enabled}: the effects and instruments of the track\n"
            "max.setPluginEnabled(track, plugin, bool) -> ok\n"
            "max.params(track, plugin) -> list of {index, name, value, text}: value is 0..1\n"
            "max.setParam(track, plugin, param, value) -> ok: param is the index or the name (not case sensitive), value 0..1\n"
            "max.cursor() -> seconds\n"
            "max.setCursor(seconds) -> ok\n"
            "max.tempo() -> beats per minute at the cursor\n"
            "max.addMarker(seconds, name) -> ok\n"
            "max.log(...) -> nothing: shows text to the user (print does the same)\n";
    }

    // the function names in apiReference(), in order
    inline std::vector<std::string> apiNames()
    {
        std::vector<std::string> out;
        const std::string text = apiReference();
        std::size_t at = 0;
        while ((at = text.find ("max.", at)) != std::string::npos)
        {
            const bool lineStart = at == 0 || text[at - 1] == '\n';
            const auto end = text.find ('(', at);
            if (lineStart && end != std::string::npos) out.push_back (text.substr (at + 4, end - at - 4));
            at = text.find ('\n', at);
            if (at == std::string::npos) break;
        }
        return out;
    }
}
