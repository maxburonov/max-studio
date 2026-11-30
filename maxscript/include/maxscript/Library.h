#pragma once
// The script library: the same function is held ONCE (user 2026-11-30: "bir xil scriptlar 10 tagacha" in his other
// DAW's folder). Two scripts are the same when their compiled, name-stripped code is the same (functionKey), so a copy with
// other comments, spacing, file name or local variable names is not listed again. A script may also say, in a header line
// `-- @builtin <id>`, that it only does what a built-in command does: then it is not listed either.
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace maxscript
{
    struct Script
    {
        std::string name;                  // the library's name for it (the file name without .lua)
        std::string title;                 // `-- @title ...` or the name
        std::string description;           // `-- @about ...`
        std::string source;
        std::string path;                  // the file it was read from (empty when added from text)
        std::vector<std::uint8_t> key;
    };

    enum class AddStatus { Added, Updated, DuplicateOf, SameAsBuiltin, SyntaxError };
    struct AddResult { AddStatus status = AddStatus::Added; std::string other; std::string error; };

    struct ScanReport
    {
        int files = 0, added = 0, updated = 0, duplicates = 0, sameAsBuiltin = 0, broken = 0;
        std::vector<std::string> lines;    // one readable line for every file that was not listed as new
    };

    class Library
    {
    public:
        // built-in command ids a script may claim to repeat (`-- @builtin nextGridLine`)
        void setBuiltins (std::set<std::string> ids) { builtins = std::move (ids); }

        // Same name, other code: the new text replaces the old (Updated). Same code under another name: DuplicateOf (kept
        // under the first name). A new name and new code: Added.
        AddResult add (const std::string& name, const std::string& source);

        // every *.lua under `folder` (sub-folders too), in a fixed order; nothing is changed or deleted on disk
        ScanReport scanFolder (const std::string& folder);

        const std::vector<Script>& scripts() const { return list; }
        const Script* find (const std::string& name) const;
        bool remove (const std::string& name);

        static std::string header (const std::string& source, const std::string& tag);   // the text after `-- @tag `, or ""

    private:
        std::vector<Script> list;
        std::set<std::string> builtins;
    };
}
