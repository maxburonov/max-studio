# Max Script: Lua scripts in Max Studio

User, 2026-11-30: "ulash kerak" (add it) - and "faqat bir xil funksiyalar 2 marta takrorlanmasligi kerak ... bir xil scriptlar 10 tagacha"
(his other DAW's script folder holds up to 10 copies of identical scripts: the same function must never be listed twice).

## Licence
Lua 5.4.7, MIT (third_party/lua/LICENSE.txt, sources unchanged; `lua.c`, `onelua.c`, `ltests.*`, `linit.c`, `loadlib.c`, `liolib.c`,
`loslib.c`, `ldblib.c` left out: no io / os / debug / package). Compiled as C++ (allowed by the Lua authors) so a script error
unwinds with exceptions and our C++ functions clean up.

## Parts
1. **maxscript/** (standard C++20, no JUCE; `cmake -S maxscript -B /tmp/msb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/msb && /tmp/msb/maxscript_tests`) - DONE 2026-11-30
   - `Host` interface: the only door of a script to the project (tracks, cursor, tempo, markers, log, undo begin / end).
   - `run()`: fresh Lua state per run; base (no dofile / loadfile / load / collectgarbage), table, string (no dump), math, utf8, coroutine;
     text chunks only; budget of VM instructions (default 20 million, counted every 1000, also inside coroutines) and of memory
     (default 32 MB, refused in the allocator); the run is one undo step, an error ends it as failed (the host undoes it).
   - `Library` - no duplicates: the key of a script is its compiled code with every name, comment, line number and local
     variable name stripped (`lua_dump(strip)`), so copies with other file names / comments / spacing / local names are ONE script
     (listed under the first name in sorted path order). Same name + other code = the new text replaces; same file name in two
     folders with other code = two scripts (the second named by its path). A header line `-- @builtin <id>` (top comment lines
     only) marks a script that only repeats a built-in command: not listed. `scanFolder` reads every `*.lua` below a folder,
     reports each skipped file in a readable line, changes and deletes nothing on disk.
2. App host (Tracktion): implement `Host` over the project (names, volume, mute / solo, cursor, markers), one undo transaction per
   script; add_subdirectory(maxscript) and link. NOT yet.
3. Scripts window + Action List entries (PNG mockup first): folder list, Run, "N copies hidden" note with the list of skipped files. NOT yet.
3b. Import from a repo (user 2026-11-30 19:19): the user gives a GitHub address (`owner/repo`, optional folder / tag); the app downloads the
   repo's zip (https://github.com/<owner>/<repo>/archive/<ref>.zip, public repos, no account) into its own scripts folder (one folder per
   repo, ref + commit remembered), runs the SAME duplicate-free scan (a script already held, from any repo or by hand, is not
   listed again; the report names which repo it is already from), then a compatibility check: a script that uses a global our API
   does not have (compile + run once in the sandbox on an empty fake host, or scan its free names) is listed as "written for another
   API - not run" and never offered. Nothing runs on import; the user reads the source (and licence file if any) and presses Enable.
   Update = download again, new text replaces by name, still no duplicates. Scripts written for other programs' APIs are NOT
   translated (no compatibility layer: our API is ours; the UI does not name other programs).
3c. Repo list (user showed another program's package manager with ~40 repos): we would have the same idea in our own form - a list of repo
   addresses, each with its own small index file in OUR format (name, file, version, licence, API version); nothing of the other program's
   index format or packages is read. Only scripts written for the Max API can be listed; each script keeps its own licence, shown before Enable.
4. Max AI: "write me a script" (the AI answers with Lua; the user reads it and saves it). NOT yet.
5. Bigger API (clips, plug-in parameters, selection) - small first, widen later (removing a function breaks users' scripts).

## Measured (server, Release, Catch2: 8 cases, 89 assertions, all pass)
- host calls reach the fake host with the right values; one undo step per run; an error names script and line; a bad track number says "no track 9 (the project has 3)".
- io, os, debug, package, require, dofile, loadfile, load, collectgarbage, string.dump are nil; a binary chunk is refused.
- `while true do end` stopped at 200 000 instructions (also in a coroutine); a table-filling loop and `string.rep(.., 1e8)` stopped at a 4 MB memory limit.
- keys: a copy with other comments / spacing / local names has the same key; 4 instead of 3 in a loop or another log text has a different key.
- ten copies in three folders with CRLF line ends -> 1 script; a folder scan with 14 files (10 copies, 3 same-named, 1 broken, 1 .txt) -> 3 scripts, 10 duplicates, 1 broken, all 15 files still on disk, a second scan adds nothing.
- Not measured: the app host, scripts on the Mac, Lua speed in the app.
