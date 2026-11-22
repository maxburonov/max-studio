// keyfind <rate> <mono float32 raw file> [seconds per window]: the key of a recording (maxdsp/KeyFinder.h), whole and,
// with a window given, piece by piece. Raw file: `python3 -c "..."` or sox; no WAV reader here on purpose (maxdsp has none).
#include "maxdsp/KeyFinder.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "usage: keyfind <rate> <mono float32 raw> [window seconds]\n"); return 2; }
    const double sr = std::atof (argv[1]);
    std::FILE* f = std::fopen (argv[2], "rb");
    if (f == nullptr) { std::fprintf (stderr, "cannot read %s\n", argv[2]); return 1; }
    std::vector<float> x; float buf[4096]; size_t n;
    while ((n = std::fread (buf, sizeof (float), 4096, f)) > 0) x.insert (x.end(), buf, buf + n);
    std::fclose (f);
    auto show = [] (const char* what, const maxdsp::key::Result& r)
    {
        if (! r.valid) { std::printf ("%s: not enough pitched sound\n", what); return; }
        std::printf ("%s: %s, tuning %+.1f c, confidence %.2f (next: %s); %.0f s\n", what, r.name().c_str(), r.tuningCents, r.confidence, r.secondName().c_str(), r.seconds);
    };
    show ("whole", maxdsp::key::find (x.data(), x.size(), sr));
    if (argc > 3)
    {
        const size_t w = (size_t) (std::atof (argv[3]) * sr);
        for (size_t at = 0; at + w / 2 < x.size(); at += w)
        {
            char name[64]; std::snprintf (name, sizeof name, "%5.0f s", (double) at / sr);
            show (name, maxdsp::key::find (x.data() + at, std::min (w, x.size() - at), sr));
        }
    }
    return 0;
}
