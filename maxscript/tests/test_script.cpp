// Max Script: sandbox and the duplicate-free library. Worked out by hand; no reference needed.
#include <catch_amalgamated.hpp>
#include "maxscript/Sandbox.h"
#include "maxscript/Library.h"
#include <filesystem>
#include <fstream>

using namespace maxscript;

namespace
{
    struct Fake : Host
    {
        std::vector<TrackInfo> t { { 0, "Vox", -3.0, false, false }, { 1, "Bass", 0.0, false, false }, { 2, "Drums", -6.0, false, false } };
        std::vector<std::string> logs, calls; int begun = 0, endedOk = 0, endedBad = 0; double cur = 1.5; std::vector<std::pair<double, std::string>> markers;
        void beginUndo (const std::string& n) override { ++begun; calls.push_back ("begin " + n); }
        void endUndo (bool ok) override { ok ? ++endedOk : ++endedBad; }
        void log (const std::string& l) override { logs.push_back (l); }
        std::vector<TrackInfo> tracks() override { return t; }
        bool setTrackName (int i, const std::string& s) override { t[(size_t) i].name = s; return true; }
        bool setTrackVolumeDb (int i, double d) override { t[(size_t) i].volumeDb = d; return true; }
        bool setTrackMute (int i, bool b) override { t[(size_t) i].mute = b; return true; }
        bool setTrackSolo (int i, bool b) override { t[(size_t) i].solo = b; return true; }
        double cursor() override { return cur; }
        bool setCursor (double s) override { cur = s; return true; }
        bool addMarker (double s, const std::string& n) override { markers.push_back ({ s, n }); return true; }
    };
}

TEST_CASE ("script: the host's tracks are seen and changed, one script is one undo step")
{
    Fake h;
    const auto r = run ("for _, t in ipairs(max.tracks()) do\n if t.volumeDb < 0 then max.setTrackVolumeDb(t.index, t.volumeDb + 1) end\nend\n"
                        "max.setTrackName(2, 'Bass DI'); max.setTrackMute(3, true); max.addMarker(max.cursor() + 2, 'Verse'); print('done', 3, true)",
                        "demo", h);
    REQUIRE (r.ok); INFO (r.error);
    CHECK (h.t[0].volumeDb == -2.0); CHECK (h.t[1].volumeDb == 0.0); CHECK (h.t[2].volumeDb == -5.0);
    CHECK (h.t[1].name == "Bass DI"); CHECK (h.t[2].mute);
    REQUIRE (h.markers.size() == 1); CHECK (h.markers[0].first == 3.5); CHECK (h.markers[0].second == "Verse");
    REQUIRE (h.logs.size() == 1); CHECK (h.logs[0] == "done\t3\ttrue");
    CHECK (h.begun == 1); CHECK (h.endedOk == 1); CHECK (h.endedBad == 0);
}

TEST_CASE ("script: an error ends the undo step as failed and names the script and line")
{
    Fake h;
    auto r = run ("max.setTrackName(1, 'x')\nerror('boom')", "bad", h);
    CHECK (! r.ok); CHECK (r.error.find ("bad:2:") != std::string::npos); CHECK (r.error.find ("boom") != std::string::npos);
    CHECK (h.endedBad == 1); CHECK (h.endedOk == 0);
    h = Fake();
    r = run ("max.setTrackName(9, 'x')", "range", h);
    CHECK (! r.ok); CHECK (r.error.find ("no track 9 (the project has 3)") != std::string::npos);
    r = run ("this is not lua", "syntax", h);
    CHECK (! r.ok);
}

TEST_CASE ("script: no files, no clock, no loading of other code")
{
    Fake h;
    for (const char* name : { "io", "os", "debug", "package", "require", "dofile", "loadfile", "load", "collectgarbage" })
    {
        const std::string code = std::string ("assert(") + name + " == nil, '" + name + " is there')";
        const auto r = run (code, "sandbox", h);
        INFO (name << ": " << r.error);
        CHECK (r.ok);
    }
    CHECK (run ("assert(string.dump == nil)", "dump", h).ok);
    CHECK (run ("assert(math.floor(2.5) == 2 and #table.concat({'a','b'}) == 2 and utf8.len('ab') == 2)", "libs", h).ok);
    // a binary chunk in the script's own text is refused (text only)
    CHECK (! run (std::string ("\x1bLua"), "bin", h).ok);
}

TEST_CASE ("script: a loop that never ends and a script that eats memory are stopped")
{
    Fake h;
    Limits lim; lim.maxInstructions = 200'000;
    auto r = run ("while true do end", "loop", h, lim);
    CHECK (! r.ok); CHECK (r.error.find ("ran too long") != std::string::npos); CHECK (h.endedBad == 1);
    // also inside a coroutine
    r = run ("local c = coroutine.wrap(function() while true do end end) c()", "co", h, lim);
    CHECK (! r.ok);
    Limits mem; mem.maxMemory = 4u << 20;
    r = run ("local t = {} for i = 1, 1e9 do t[i] = string.rep('x', 1000) .. i end", "mem", h, mem);
    CHECK (! r.ok);
    r = run ("local s = string.rep('x', 100000000)", "rep", h, mem);
    CHECK (! r.ok);
}

TEST_CASE ("script: the same code is the same function - names, comments, spacing and local names do not matter")
{
    const auto a = functionKey ("-- first copy\nlocal n = 0\nfor i = 1, 3 do n = n + i end\nmax.log('sum', n)\n");
    const auto b = functionKey ("-- a copy somewhere else, other comment\n\nlocal total   = 0   -- sum\nfor k = 1, 3 do\n    total = total + k\nend\nmax.log('sum', total)");
    const auto c = functionKey ("local n = 0\nfor i = 1, 4 do n = n + i end\nmax.log('sum', n)\n");       // 4, not 3: other code
    const auto d = functionKey ("local n = 0\nfor i = 1, 3 do n = n + i end\nmax.log('total', n)\n");     // other text
    REQUIRE (! a.empty());
    CHECK (a == b);
    CHECK (a != c);
    CHECK (a != d);
    std::string err;
    CHECK (functionKey ("if then", &err).empty()); CHECK (! err.empty());
}

TEST_CASE ("library: ten copies of one script are listed once; other code and updates behave")
{
    Library lib;
    const std::string base = "-- @title Clean names\n-- @about Trims the names\nfor _, t in ipairs(max.tracks()) do max.setTrackName(t.index, (t.name:gsub('%s+$', ''))) end\n";
    CHECK (lib.add ("clean_names", base).status == AddStatus::Added);
    for (int i = 1; i < 10; ++i)
    {
        // other file name, other comments, other local name in the lambda
        const auto copy = "-- copy " + std::to_string (i) + "\nfor _, tr in ipairs(max.tracks()) do max.setTrackName(tr.index, (tr.name:gsub('%s+$', ''))) end\n";
        const auto r = lib.add ("clean_names_" + std::to_string (i), copy);
        CHECK (r.status == AddStatus::DuplicateOf); CHECK (r.other == "clean_names");
    }
    CHECK (lib.scripts().size() == 1);
    CHECK (lib.scripts()[0].title == "Clean names"); CHECK (lib.scripts()[0].description == "Trims the names");
    // other code under a new name: a second script
    CHECK (lib.add ("mute_all", "for _, t in ipairs(max.tracks()) do max.setTrackMute(t.index, true) end").status == AddStatus::Added);
    CHECK (lib.scripts().size() == 2);
    // the same name with new code: the new text replaces
    CHECK (lib.add ("mute_all", "for _, t in ipairs(max.tracks()) do max.setTrackMute(t.index, false) end").status == AddStatus::Updated);
    CHECK (lib.scripts().size() == 2); CHECK (lib.find ("mute_all")->source.find ("false") != std::string::npos);
    // a broken one is not listed
    const auto bad = lib.add ("oops", "for do");
    CHECK (bad.status == AddStatus::SyntaxError); CHECK (lib.scripts().size() == 2);
}

TEST_CASE ("library: a script that says it repeats a built-in command is not listed")
{
    Library lib;
    lib.setBuiltins ({ "nextGridLine", "prevGridLine" });
    const auto r = lib.add ("move_next_grid", "-- @builtin nextGridLine\nmax.setCursor(max.cursor() + 1)\n");
    CHECK (r.status == AddStatus::SameAsBuiltin); CHECK (r.other == "nextGridLine");
    CHECK (lib.scripts().empty());
    // an unknown id is just a comment; the header counts only at the top of the file
    CHECK (lib.add ("a", "-- @builtin somethingElse\nmax.setCursor(1)\n").status == AddStatus::Added);
    CHECK (lib.add ("b", "max.setCursor(2)\n-- @builtin nextGridLine\n").status == AddStatus::Added);
}

TEST_CASE ("library: a folder of copies (sub-folders, many names) is listed once, nothing on disk is touched")
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "maxscript_test_folder";
    fs::remove_all (root);
    fs::create_directories (root / "pack1"); fs::create_directories (root / "pack2" / "old"); fs::create_directories (root / "pack3");
    auto write = [&] (const fs::path& p, const std::string& text) { std::ofstream (p, std::ios::binary) << text; };
    const std::string solo = "for _, t in ipairs(max.tracks()) do max.setTrackSolo(t.index, false) end\n";
    for (int i = 0; i < 10; ++i)
    {
        const fs::path dir = i < 4 ? root / "pack1" : i < 8 ? root / "pack2" / "old" : root / "pack3";
        write (dir / ("unsolo_" + std::to_string (i) + ".lua"), "-- copy " + std::to_string (i) + "\r\n" + solo);
    }
    write (root / "pack1" / "same_name.lua", "max.setCursor(1)\n");
    write (root / "pack3" / "same_name.lua", "max.setCursor(1) -- identical\n");           // the same name, the same code
    write (root / "pack2" / "same_name.lua", "max.setCursor(2)\n");                         // the same name, other code: a second script
    write (root / "pack2" / "broken.lua", "for do");
    write (root / "pack2" / "readme.txt", "not a script");
    Library lib;
    const auto rep = lib.scanFolder (root.string());
    CHECK (rep.files == 14);
    CHECK (rep.broken == 1);
    CHECK (rep.duplicates == 9 + 1);
    CHECK (lib.scripts().size() == 3);                        // unsolo, same_name (1), same_name (2)
    CHECK (lib.find ("same_name") != nullptr); CHECK (lib.find ("pack2/same_name") != nullptr);
    int count = 0; for (auto& e : fs::recursive_directory_iterator (root)) if (e.is_regular_file()) ++count;
    CHECK (count == 15);                                      // every file is still there
    // a second scan of the same folder adds nothing
    const auto again = lib.scanFolder (root.string());
    CHECK (lib.scripts().size() == 3); CHECK (again.added == 0);
    fs::remove_all (root);
}
