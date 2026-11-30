#include "maxscript/Library.h"
#include "maxscript/Sandbox.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace maxscript
{
    std::string Library::header (const std::string& source, const std::string& tag)
    {
        // only the comment lines at the top of the file count
        std::istringstream in (source);
        std::string line;
        const std::string want = "-- @" + tag;
        while (std::getline (in, line))
        {
            if (! line.empty() && line.back() == '\r') line.pop_back();
            const auto a = line.find_first_not_of (" \t");
            if (a == std::string::npos) continue;
            if (line.compare (a, 2, "--") != 0) break;
            if (line.compare (a, want.size(), want) == 0 && (a + want.size() == line.size() || line[a + want.size()] == ' '))
            {
                auto v = line.substr (std::min (line.size(), a + want.size()));
                const auto b = v.find_first_not_of (" \t");
                if (b == std::string::npos) return {};
                v = v.substr (b);
                while (! v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
                return v;
            }
        }
        return {};
    }

    const Script* Library::find (const std::string& name) const
    {
        for (auto& s : list) if (s.name == name) return &s;
        return nullptr;
    }

    bool Library::remove (const std::string& name)
    {
        const auto it = std::find_if (list.begin(), list.end(), [&] (const Script& s) { return s.name == name; });
        if (it == list.end()) return false;
        list.erase (it); return true;
    }

    AddResult Library::add (const std::string& name, const std::string& source)
    {
        AddResult r;
        std::string err;
        auto key = functionKey (source, &err);
        if (key.empty()) { r.status = AddStatus::SyntaxError; r.error = err; return r; }
        if (const auto b = header (source, "builtin"); ! b.empty() && builtins.count (b) > 0)
        {
            r.status = AddStatus::SameAsBuiltin; r.other = b; return r;
        }
        for (auto& s : list)
            if (s.key == key && s.name != name) { r.status = AddStatus::DuplicateOf; r.other = s.name; return r; }
        Script s;
        s.name = name; s.source = source; s.key = std::move (key);
        s.title = header (source, "title"); if (s.title.empty()) s.title = name;
        s.description = header (source, "about");
        for (auto& old : list)
            if (old.name == name) { old = std::move (s); r.status = AddStatus::Updated; return r; }
        list.push_back (std::move (s));
        r.status = AddStatus::Added;
        return r;
    }

    ScanReport Library::scanFolder (const std::string& folder)
    {
        namespace fs = std::filesystem;
        ScanReport rep;
        std::vector<fs::path> files;
        std::error_code ec;
        for (fs::recursive_directory_iterator it (folder, fs::directory_options::skip_permission_denied, ec), end; ! ec && it != end; it.increment (ec))
            if (it->is_regular_file (ec) && it->path().extension() == ".lua") files.push_back (it->path());
        std::sort (files.begin(), files.end());                 // (a fixed order: the same folder always gives the same first copy)
        for (auto& f : files)
        {
            ++rep.files;
            std::ifstream in (f, std::ios::binary);
            std::stringstream ss; ss << in.rdbuf();
            const auto rel = fs::relative (f, folder, ec).generic_string();
            auto name = f.stem().string();
            const auto text = ss.str();
            // the same file name in two folders: the same code = one script; other code = two scripts (the second named by its path)
            if (const auto* have = find (name))
            {
                const auto key = functionKey (text);
                if (! key.empty() && key == have->key) { ++rep.duplicates; rep.lines.push_back (rel + ": does the same as \"" + name + "\" - listed once"); continue; }
                if (! key.empty()) name = rel.substr (0, rel.size() - 4);
            }
            const auto r = add (name, text);
            if (r.status == AddStatus::Added || r.status == AddStatus::Updated)
                for (auto& sc : list) if (sc.name == name) sc.path = f.string();
            switch (r.status)
            {
                case AddStatus::Added: ++rep.added; break;
                case AddStatus::Updated: ++rep.updated; rep.lines.push_back (rel + ": the same name again, newer text taken"); break;
                case AddStatus::DuplicateOf: ++rep.duplicates; rep.lines.push_back (rel + ": does the same as \"" + r.other + "\" - listed once"); break;
                case AddStatus::SameAsBuiltin: ++rep.sameAsBuiltin; rep.lines.push_back (rel + ": already a built-in command (" + r.other + ")"); break;
                case AddStatus::SyntaxError: ++rep.broken; rep.lines.push_back (rel + ": " + r.error); break;
            }
        }
        return rep;
    }
}
