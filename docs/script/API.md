# Max Script API (version 2)

Generated from `maxscript/include/maxscript/Api.h` (the same text Max AI is given; a test checks that these functions and the sandbox's are the same list).
Indices are 1-based, volumes in dB, times in seconds, parameter values 0..1. A script runs as ONE undo step; an error undoes what it did.

```
max.tracks() -> list of {index, name, volumeDb, mute, solo}: the audio tracks
max.setTrackName(track, name) -> ok
max.setTrackVolumeDb(track, db) -> ok
max.setTrackMute(track, bool) -> ok
max.setTrackSolo(track, bool) -> ok
max.clips(track) -> list of {index, name, start, length, mute, gainDb, isMidi}
max.setClipMute(track, clip, bool) -> ok
max.setClipGainDb(track, clip, db) -> ok (audio clips)
max.moveClip(track, clip, startSeconds) -> ok: the clip keeps its length
max.splitClip(track, clip, seconds) -> ok
max.deleteClip(track, clip) -> ok
max.plugins(track) -> list of {index, name, enabled}: the effects and instruments of the track
max.setPluginEnabled(track, plugin, bool) -> ok
max.params(track, plugin) -> list of {index, name, value, text}: value is 0..1
max.setParam(track, plugin, param, value) -> ok: param is the index or the name (not case sensitive), value 0..1
max.cursor() -> seconds
max.setCursor(seconds) -> ok
max.tempo() -> beats per minute at the cursor
max.addMarker(seconds, name) -> ok
max.log(...) -> nothing: shows text to the user (print does the same)
```

Besides `max.*` a script has the plain Lua base, `table`, `string` (no `dump`), `math`, `utf8`, `coroutine`. No `io`, `os`, `debug`, `package`, `load`, `dofile`, `require`.
Header lines at the top of a script file: `-- @title ...`, `-- @about ...`, `-- @builtin <id>` (the script only repeats a built-in command: not listed).
