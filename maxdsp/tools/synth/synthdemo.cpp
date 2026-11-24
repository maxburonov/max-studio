// Renders a short phrase of a factory sound to a wav, to listen to:  synthdemo "Shakuhachi Solo" out.wav
#include "maxdsp/SynthPresets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
using namespace maxdsp::synth;
int main (int argc, char** argv)
{
    if (argc < 3) return 1; const int sr = 48000; Preset pr; bool found = false;
    for (auto& p : factoryPresets()) if (p.name == argv[1]) { pr = p; found = true; }
    if (!found) { std::fprintf (stderr, "no such sound\n"); return 2; }
    const bool dry = argc > 3 && std::string (argv[3]) == "note";   // one steady dry note (MIDI 68, 4 s) to measure against a reference
    if (dry) { pr.patch.fx = FxParams {}; pr.patch.arp.on = false; pr.patch.phrase.on = false; }
    Engine e; e.prepare (sr, 512); e.setPatch (pr.patch); e.setTempo (110);
    struct Ev { double t; int note; bool on; }; std::vector<Ev> ev;
    auto note = [&] (double t, double len, int n) { ev.push_back ({ t, n, true }); ev.push_back ({ t + len, n, false }); };
    const std::string c = pr.category;
    const bool evf = argc > 4 && std::string (argv[3]) == "events";   // notes from a text file: <start s> <length s> <midi note> per line (see mid2events.py)
    if (evf) { pr.patch.arp.on = false; pr.patch.phrase.on = false; FILE* in = std::fopen (argv[4], "r"); if (! in) return 3; double t, l; int n; while (std::fscanf (in, "%lf %lf %d", &t, &l, &n) == 3) note (0.1 + t, l, n); std::fclose (in); if (ev.empty()) return 4; }
    else if (dry) note (0.2, 4.0, 68);
    else if (c == "Flutes") { note (0.3, 2.0, 69); note (2.25, 1.0, 72); note (3.2, 1.2, 74); note (4.35, 0.6, 72); note (4.9, 3.2, 67); note (8.3, 1.4, 69); note (9.6, 3.0, 62); }
    else if (c == "Drums") { for (int i = 0; i < 8; ++i) note (0.2 + i * 0.5, 0.1, 48); }
    else if (c == "Bass") { for (int i = 0; i < 8; ++i) { note (0.2 + i * 0.5, 0.38, i % 4 == 3 ? 43 : 38 + (i % 2) * 5); } }
    else if (c == "Leads") { note (0.3, 0.7, 72); note (1.1, 0.5, 76); note (1.7, 0.5, 79); note (2.3, 2.2, 76); note (4.7, 1.2, 74); note (6.0, 2.5, 72); }
    else if (c == "Plucks" || c == "Arp & Seq") { if (pr.patch.arp.on) { note (0.2, 7.0, 48); note (0.2, 7.0, 55); } else for (int i = 0; i < 12; ++i) note (0.2 + i * 0.4, 0.3, 60 + std::vector<int> { 0, 4, 7, 12, 7, 4 }[(size_t) i % 6]); }
    else { for (int r = 0; r < 3; ++r) { const int root = std::vector<int> { 48, 53, 55 }[(size_t) r]; const double t = 0.2 + r * 3.0; for (int n : { 0, 7, 12, 16, 19 }) note (t, 2.8, root + n); } }
    std::sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.t < b.t; });
    const int total = (int) ((ev.back().t + 4.5) * sr); std::vector<float> L ((size_t) total), R ((size_t) total); size_t k = 0;
    for (int i = 0; i < total; i += 128)
    {
        while (k < ev.size() && ev[k].t * sr < i + 128) { if (ev[k].on) e.noteOn (ev[k].note, 0.8f); else e.noteOff (ev[k].note); ++k; }
        e.process (L.data() + i, R.data() + i, std::min (128, total - i));
    }
    FILE* f = std::fopen (argv[2], "wb"); const int bytes = total * 4; auto w32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); }; auto w16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f); w32 (16); w16 (1); w16 (2); w32 (sr); w32 (sr * 4); w16 (4); w16 (16); std::fwrite ("data", 1, 4, f); w32 (bytes);
    for (int i = 0; i < total; ++i) for (float x : { L[(size_t) i], R[(size_t) i] }) { const int16_t s = (int16_t) std::lround (std::max (-1.0f, std::min (1.0f, x)) * 32767.0f); std::fwrite (&s, 2, 1, f); }
    std::fclose (f); return 0;
}
