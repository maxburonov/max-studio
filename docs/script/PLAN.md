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
3b. (DONE 2026-12-01, 0.1.124, syntax-checked only; the download was NOT tried: this server's network blocks github.com zips and the API) Import from a repo (user 2026-11-30 19:19): the user gives a GitHub address (`owner/repo`, optional folder / tag); the app downloads the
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
4. Max AI writes scripts on request (user 2026-12-01 03:13): the user describes what he wants; the AI gets the exact `max.*` API list (so it
   cannot invent functions) plus the names of the scripts already in the library (so it does not write one again), and answers with Lua
   starting with `-- @title` / `-- @about`. Before the user sees it the app compiles it and dry-runs it in the sandbox on a fake host
   (an error goes back to the AI once or twice with the message); then the source is shown, and the user presses Save or Save and Run.
   The library's duplicate rule applies: if the new script does what one already held does, the user is told "you already have it".
   What it can do is what the API offers - for more, the API grows (part 5).
   DONE 2026-12-01 (0.1.123, syntax-checked, not run on the Mac): a Max AI step `{"do":"script","name","title","about","lua"}`. The prompt carries
   `apiReference()` and PROJECT.scripts; the step compiles the Lua, runs it DRY on the real project (`DryHost`: lists are real, every change is
   only checked - so a wrong track / clip / plug-in / parameter shows before the user sees it), saves it to the scripts folder (never over an existing
   file: name_2 ...; the same function as one already held -> "Already in your scripts"), and does NOT run it: the Scripts window opens on it, the
   user reads it and presses Run. A failing script puts SCRIPT ERROR into the step's info, which goes back to the brain in the next round (the
   existing "looked" mechanism, up to 3 rounds): it answers with the corrected script. Test hook MAXSTUDIO_SHOT=scriptai.
5. Bigger API - DONE for clips, plug-ins and parameters (API version 2, 20 functions, docs/script/API.md, `Api.h` = the one text for docs, tests and Max AI). Still to come: selection, automation, buses / sends, MIDI notes. Small first, widen later (removing a function breaks users' scripts).

## Measured (server, Release, Catch2: 8 cases, 89 assertions, all pass)
- host calls reach the fake host with the right values; one undo step per run; an error names script and line; a bad track number says "no track 9 (the project has 3)".
- io, os, debug, package, require, dofile, loadfile, load, collectgarbage, string.dump are nil; a binary chunk is refused.
- `while true do end` stopped at 200 000 instructions (also in a coroutine); a table-filling loop and `string.rep(.., 1e8)` stopped at a 4 MB memory limit.
- keys: a copy with other comments / spacing / local names has the same key; 4 instead of 3 in a loop or another log text has a different key.
- ten copies in three folders with CRLF line ends -> 1 script; a folder scan with 14 files (10 copies, 3 same-named, 1 broken, 1 .txt) -> 3 scripts, 10 duplicates, 1 broken, all 15 files still on disk, a second scan adds nothing.
- Not measured: the app host, scripts on the Mac, Lua speed in the app.

## Round: import from a repo (0.1.124)
- `maxscript::checkCompat(source)`: compiles, then runs the script once in the sandbox against an EMPTY project; a failure naming a global / field / method that Max Script does not have ("uses 'reaper', which Max Script does not have") = NOT COMPATIBLE; a script that only stops because the empty project has no track 1 is fine. Tests: 12 cases / 133 assertions pass.
- `src/ScriptsImport.h`: address parsing (owner/repo, URL, .git, /tree/<ref>); download `https://github.com/<owner>/<repo>/archive/<ref or HEAD>.zip` (no API limit; 30 MB cap; 404 -> "No public repository"); only `.lua` entries (<= 256 KB, <= 400) and a root licence file are read out of the zip in memory, paths with `..` refused, nothing else touches the disk; each script is sorted NEW / ALREADY HAVE (same function in the library or twice in the repo) / BUILT-IN (`-- @builtin`) / NOT COMPATIBLE; the user picks (NEW ticked by default); Add copies into `Scripts/<owner>_<repo>/` keeping folders, never over a different file (_2 ...), plus `LICENSE.txt` and `_source.txt` (address, ref, licence, time). The ordinary scan then lists them, duplicate-free. The Scripts window's "Import from repo..." button opens the dialog and rescans after Add.
- Unverified: the real download on the Mac (redirect to codeload, status codes, JUCE ZipFile on GitHub's zips); the dialog's looks against window B of the mockup.

## Freeze (2026-12-01, user asked "did we go too deep?")
Max Script is FROZEN at 0.1.124 until it has been verified on the Mac: nothing new (no API v3, no own repo index 3c, no more AI features). Order: build -> `MAXSTUDIO_SHOT=scriptrun` / `scriptai` lines -> Window > Scripts (list, Run, Undo, source view) -> a plug-in parameter script and ONE Undo -> Max AI "write a script" -> import of one small repo. Only fixes after that. New features only when the user asks for a concrete use.
