#pragma once
// A small JSON reader (ours; standard C++20): enough for the engine's project files. Numbers are doubles.
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace maxengine
{
    struct Json
    {
        enum Kind { null, boolean, number, string, array, object } kind = null;
        bool b = false;
        double n = 0;
        std::string s;
        std::vector<Json> a;
        std::vector<std::pair<std::string, Json>> o;      // in file order

        const Json* find (const std::string& key) const;
        double num (const std::string& key, double fallback) const;
        bool flag (const std::string& key, bool fallback) const;
        std::string str (const std::string& key, const std::string& fallback = {}) const;
        const std::vector<Json>& arr (const std::string& key) const;      // empty when missing

        // throws std::runtime_error with the place of the first mistake
        static Json parse (const std::string& text);
        static Json parseFile (const std::string& path);
    };
}
