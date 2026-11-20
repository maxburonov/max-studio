#include "maxengine/Json.h"
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace maxengine
{
    namespace
    {
        struct P
        {
            const std::string& t; size_t i = 0;
            [[noreturn]] void fail (const char* what) const { throw std::runtime_error (std::string ("JSON: ") + what + " at character " + std::to_string (i)); }
            void ws() { while (i < t.size() && (t[i] == ' ' || t[i] == '\n' || t[i] == '\t' || t[i] == '\r')) ++i; }
            bool take (char c) { ws(); if (i < t.size() && t[i] == c) { ++i; return true; } return false; }
            std::string str()
            {
                if (! take ('"')) fail ("a string expected");
                std::string out;
                while (i < t.size() && t[i] != '"')
                {
                    char c = t[i++];
                    if (c == '\\' && i < t.size())
                    {
                        const char e = t[i++];
                        c = e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e;      // (\uXXXX is not needed in our files)
                    }
                    out.push_back (c);
                }
                if (i >= t.size()) fail ("a string does not end");
                ++i;
                return out;
            }
            Json value()
            {
                ws();
                if (i >= t.size()) fail ("a value expected");
                Json j;
                const char c = t[i];
                if (c == '{')
                {
                    ++i; j.kind = Json::object;
                    if (take ('}')) return j;
                    do { auto k = str(); if (! take (':')) fail ("':' expected"); j.o.emplace_back (std::move (k), value()); } while (take (','));
                    if (! take ('}')) fail ("'}' expected");
                }
                else if (c == '[')
                {
                    ++i; j.kind = Json::array;
                    if (take (']')) return j;
                    do j.a.push_back (value()); while (take (','));
                    if (! take (']')) fail ("']' expected");
                }
                else if (c == '"') { j.kind = Json::string; j.s = str(); }
                else if (t.compare (i, 4, "true") == 0)  { i += 4; j.kind = Json::boolean; j.b = true; }
                else if (t.compare (i, 5, "false") == 0) { i += 5; j.kind = Json::boolean; }
                else if (t.compare (i, 4, "null") == 0)  { i += 4; }
                else
                {
                    char* end = nullptr;
                    j.n = std::strtod (t.c_str() + i, &end);
                    if (end == t.c_str() + i) fail ("a value expected");
                    i = (size_t) (end - t.c_str()); j.kind = Json::number;
                }
                return j;
            }
        };
        const std::vector<Json> none;
    }

    const Json* Json::find (const std::string& key) const { for (auto& [k, v] : o) if (k == key) return &v; return nullptr; }
    double Json::num (const std::string& key, double f) const { auto* v = find (key); return v != nullptr && v->kind == number ? v->n : f; }
    bool Json::flag (const std::string& key, bool f) const { auto* v = find (key); return v != nullptr && v->kind == boolean ? v->b : f; }
    std::string Json::str (const std::string& key, const std::string& f) const { auto* v = find (key); return v != nullptr && v->kind == string ? v->s : f; }
    const std::vector<Json>& Json::arr (const std::string& key) const { auto* v = find (key); return v != nullptr && v->kind == array ? v->a : none; }

    Json Json::parse (const std::string& text)
    {
        P p { text };
        auto j = p.value();
        p.ws();
        if (p.i != text.size()) p.fail ("something after the end");
        return j;
    }
    Json Json::parseFile (const std::string& path)
    {
        std::ifstream f (path, std::ios::binary);
        if (! f) throw std::runtime_error ("cannot open " + path);
        std::stringstream ss; ss << f.rdbuf();
        return parse (ss.str());
    }
}
