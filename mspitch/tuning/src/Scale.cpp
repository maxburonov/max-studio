#include "mspitch/tuning/Scale.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace mspitch
{
    bool Scale::isValid (std::string* why) const
    {
        auto bad = [why] (const char* m) { if (why != nullptr) *why = m; return false; };
        if (! (periodCents > 1.0 && periodCents <= 4800.0)) return bad ("the period must be 1..4800 cents");
        if (degrees.empty()) return bad ("a scale needs at least one note centre");
        for (size_t i = 0; i < degrees.size(); ++i)
        {
            if (! std::isfinite (degrees[i].cents) || degrees[i].cents < 0.0 || degrees[i].cents >= periodCents) return bad ("a centre is outside the period");
            if (i > 0 && degrees[i].cents <= degrees[i - 1].cents) return bad ("centres must be in rising order without repeats");
        }
        if (! std::isfinite (rootCents)) return bad ("the root is not a number");
        return true;
    }

    void Scale::normalise()
    {
        for (auto& d : degrees)
        {
            d.cents = std::fmod (d.cents, periodCents);
            if (d.cents < 0) d.cents += periodCents;
            if (d.cents >= periodCents - 1e-9) d.cents = 0.0;
        }
        std::stable_sort (degrees.begin(), degrees.end(), [] (auto& a, auto& b) { return a.cents < b.cents; });
        degrees.erase (std::unique (degrees.begin(), degrees.end(), [] (auto& a, auto& b) { return std::abs (a.cents - b.cents) < 0.01; }), degrees.end());
    }

    double Scale::degreeCents (int d, double nearAbsolute) const
    {
        const double rel = nearAbsolute - rootCents;
        const double oct = std::floor (rel / periodCents);
        return rootCents + oct * periodCents + degrees[(size_t) d].cents;
    }

    ScaleMatch Scale::nearest (double absoluteCents) const
    {
        ScaleMatch m;
        if (degrees.empty()) return m;
        const double rel = absoluteCents - rootCents;
        const double oct = std::floor (rel / periodCents);
        double best = 1e300;
        // the centres of this period and both neighbours (a pitch just under the root is closest to the next root)
        for (int o = -1; o <= 1; ++o)
            for (int d = 0; d < (int) degrees.size(); ++d)
            {
                const double t = rootCents + (oct + o) * periodCents + degrees[(size_t) d].cents;
                const double dev = absoluteCents - t;
                if (std::abs (dev) < std::abs (best)) { best = dev; m.degree = d; m.targetCents = t; m.deviation = dev; }
            }
        return m;
    }

    Scale Scale::twelveTet (double root)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        Scale s; s.id = "12tet"; s.name = "12-TET"; s.system = "12tet"; s.rootCents = root;
        const int rootPc = (((int) std::lround (root / 100.0)) % 12 + 12) % 12;
        for (int i = 0; i < 12; ++i) s.degrees.push_back ({ names[(rootPc + i) % 12], i * 100.0 });
        return s;
    }

    std::string scaleToJson (const Scale& s)
    {
        nlohmann::json j;
        j["format"] = "mspitch-scale"; j["version"] = 1;
        j["id"] = s.id; j["name"] = s.name; j["system"] = s.system;
        j["placeholder"] = s.placeholder; j["notes"] = s.notes;
        j["root"] = { { "cents", s.rootCents } };
        j["period"] = s.periodCents;
        j["degrees"] = nlohmann::json::array();
        for (auto& d : s.degrees) j["degrees"].push_back ({ { "name", d.name }, { "cents", d.cents } });
        return j.dump (2);
    }

    static std::optional<Scale> scaleFromJsonImpl (const std::string& text, std::string* error);
    // a wrong type anywhere in the file (a string where a number belongs...) is an error message, never a crash
    std::optional<Scale> scaleFromJson (const std::string& text, std::string* error)
    {
        try { return scaleFromJsonImpl (text, error); }
        catch (const std::exception& e) { if (error != nullptr) *error = std::string ("not a valid scale file: ") + e.what(); return std::nullopt; }
    }
    static std::optional<Scale> scaleFromJsonImpl (const std::string& text, std::string* error)
    {
        auto fail = [error] (const std::string& m) -> std::optional<Scale> { if (error != nullptr) *error = m; return std::nullopt; };
        nlohmann::json j = nlohmann::json::parse (text, nullptr, false);
        if (j.is_discarded() || ! j.is_object()) return fail ("not valid JSON");
        if (j.value ("format", std::string()) != "mspitch-scale") return fail ("not an mspitch-scale file");
        if (j.value ("version", 0) > 1) return fail ("made by a newer version");
        Scale s;
        s.id = j.value ("id", std::string());
        s.name = j.value ("name", std::string());
        s.system = j.value ("system", std::string ("custom"));
        s.placeholder = j.value ("placeholder", false);
        s.notes = j.value ("notes", std::string());
        if (j.contains ("root") && j["root"].is_object()) s.rootCents = j["root"].value ("cents", 6000.0);
        s.periodCents = j.value ("period", 1200.0);
        if (! j.contains ("degrees") || ! j["degrees"].is_array()) return fail ("no degrees");
        for (auto& d : j["degrees"])
        {
            if (! d.is_object() || ! d.contains ("cents") || ! d["cents"].is_number()) return fail ("a degree has no cents value");
            s.degrees.push_back ({ d.value ("name", std::string()), d["cents"].get<double>() });
        }
        std::string why;
        if (! s.isValid (&why)) return fail (why);
        return s;
    }

    bool saveScale (const Scale& s, const std::string& path)
    {
        std::ofstream o (path);
        if (! o) return false;
        o << scaleToJson (s);
        return (bool) o;
    }

    std::optional<Scale> loadScale (const std::string& path, std::string* error)
    {
        std::ifstream f (path);
        if (! f) { if (error != nullptr) *error = "cannot open the file"; return std::nullopt; }
        std::stringstream ss; ss << f.rdbuf();
        return scaleFromJson (ss.str(), error);
    }
}
