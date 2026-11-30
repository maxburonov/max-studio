#pragma once
#include "maxscript/Host.h"
#include <cstdint>
#include <string>
#include <vector>

namespace maxscript
{
    struct Limits
    {
        long long maxInstructions = 20'000'000;      // a script that runs longer is stopped (a loop that never ends)
        std::size_t maxMemory = 32u << 20;           // bytes Lua may hold at once
    };

    struct RunResult { bool ok = false; std::string error; };

    // Runs `source` in a fresh Lua state: base (without dofile, loadfile, load, collectgarbage), table, string (without dump),
    // math, utf8, coroutine - no io / os / debug / package. The script's table `max` is the Host:
    //   max.tracks() -> { {index, name, volumeDb, mute, solo}, ... }   max.setTrackName(i, s)  max.setTrackVolumeDb(i, db)
    //   max.setTrackMute(i, b)  max.setTrackSolo(i, b)  max.cursor()  max.setCursor(sec)  max.tempo()  max.addMarker(sec, name)
    //   max.log(...)  (print is max.log too).  Track indices are 1-based in Lua.
    // The whole run is one undo step; an error ends it with ok = false.
    RunResult run (const std::string& source, const std::string& scriptName, Host& host, const Limits& limits = {});

    // The script as the compiler sees it with every name, line number and comment taken away (Lua's stripped bytecode):
    // two scripts with the same key do the same thing. Empty + error when the text does not compile.
    std::vector<std::uint8_t> functionKey (const std::string& source, std::string* error = nullptr);
}
