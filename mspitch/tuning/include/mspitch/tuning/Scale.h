#pragma once
// A microtonal scale: note centres inside one period (usually the octave, 1200 cents) with names, a root (tonic)
// and the system it belongs to. Nothing here is tied to 12 notes: a centre can sit on any cent.
// Profiles are data (JSON). A profile no specialist has confirmed yet carries placeholder = true and must be shown
// as an example, never as real maqom data.
#include <optional>
#include <string>
#include <vector>

namespace mspitch
{
    struct ScaleDegree
    {
        std::string name;       // "Segoh", "D", "Rast" ...
        double cents = 0.0;     // above the root, 0 <= cents < period
    };

    struct ScaleMatch
    {
        int degree = -1;            // index into degrees
        double targetCents = 0.0;   // absolute cents of that centre (nearest octave copy)
        double deviation = 0.0;     // input - target (cents): > 0 = sharp
    };

    struct Scale
    {
        std::string id, name;
        std::string system = "custom";      // "12tet", "uzbek-maqom", "turkish-makam", "arabic-maqam", "custom"
        bool placeholder = false;           // not confirmed by specialists: an example only
        std::string notes;                  // free text: source, who confirmed it ...
        double rootCents = 6000.0;          // absolute cents of the tonic (6000 = C4); any octave works
        double periodCents = 1200.0;
        std::vector<ScaleDegree> degrees;   // sorted by cents

        bool isValid (std::string* why = nullptr) const;
        void normalise();                                   // folds into [0, period), sorts, drops duplicates (< 0.01 c)

        // the centre closest to an absolute pitch (any octave)
        ScaleMatch nearest (double absoluteCents) const;
        // absolute cents of degree d in the octave that holds `nearAbsolute`
        double degreeCents (int d, double nearAbsolute) const;

        void transpose (double cents) { rootCents += cents; }

        static Scale twelveTet (double rootCents = 6000.0);
    };

    // JSON: { "format": "mspitch-scale", "version": 1, "id", "name", "system", "placeholder", "notes",
    //         "root": { "cents": 6200 }, "period": 1200, "degrees": [ { "name": "D", "cents": 0 }, ... ] }
    std::string scaleToJson (const Scale& s);
    std::optional<Scale> scaleFromJson (const std::string& json, std::string* error = nullptr);
    bool saveScale (const Scale& s, const std::string& path);
    std::optional<Scale> loadScale (const std::string& path, std::string* error = nullptr);
}
