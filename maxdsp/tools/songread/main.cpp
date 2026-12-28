// songread <dir>: stems as raw float mono 44100 <name>.<kind>.f32, note net posteriors <group names joined with _>.post (n, t[n] f64, frames, onsets f32); prints what was read
#include "maxdsp/SongRead.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <algorithm>
using namespace maxdsp::song; namespace fs = std::filesystem;
int main (int c, char** v)
{
    std::vector<Stem> st; std::vector<fs::path> f; for (auto& e : fs::directory_iterator (v[1])) f.push_back (e.path()); std::sort (f.begin(), f.end());
    for (auto& p : f) if (p.extension() == ".f32") { Stem s; const auto k = p.stem().extension().string(); s.name = p.stem().stem().string(); s.kind = k == ".d" ? Kind::drums : k == ".p" ? Kind::percussion : k == ".b" ? Kind::bass : k == ".v" ? Kind::vocal : Kind::harmony; s.x.resize (fs::file_size (p) / 4); std::ifstream (p, std::ios::binary).read ((char*) s.x.data(), (long) s.x.size() * 4); st.push_back (std::move (s)); }
    std::vector<fs::path> posts; for (auto& p : f) if (p.extension() == ".post") posts.push_back (p); auto t0 = std::chrono::steady_clock::now(); auto el = [&] { return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(); };
    // which posteriors: by the length and the energy written beside them is overkill - the net is asked in the order of the groups; the test driver writes <index>.post
    int k = 0; auto net = [&] (const std::vector<float>& x, Posteriors& P) { const auto p = fs::path (v[1]) / (std::to_string (k++) + ".post"); std::ifstream i (p, std::ios::binary); if (! i) { std::ofstream (p.string() + "need", std::ios::binary).write ((const char*) x.data(), (long) x.size() * 4); P.t = { 0 }; P.frames.assign (88, 0); P.onsets.assign (88, 0); return true; } int64_t n = 0; i.read ((char*) &n, 8); P.t.resize ((size_t) n); P.frames.resize ((size_t) n * 88); P.onsets.resize ((size_t) n * 88); i.read ((char*) P.t.data(), n * 8); i.read ((char*) P.frames.data(), n * 88 * 4); i.read ((char*) P.onsets.data(), n * 88 * 4); return true; };
    auto s = read (st, c > 2 ? atof (v[2]) : 0, net, [&] (float p, const char* t) { fprintf (stderr, "%.0f%% %s %.1f s\n", p * 100, t, el()); return true; });
    printf ("{\"ok\":%d,\"error\":\"%s\",\"bpm\":%.3f,\"off\":%.4f,\"fit\":%.3f,\"bars\":%d,\"key\":[%d,%d],\"loop\":%d,\"swing\":%.3f,\"sec\":[", s.ok, s.error.c_str(), s.bpm, s.off, s.gridFit, s.bars, s.tonic, (int) s.minor, s.loop, s.swing);
    for (size_t i = 0; i < s.sections.size(); ++i) printf ("%s[%d,%d]", i ? "," : "", s.sections[i].first, s.sections[i].second); printf ("],\"ch\":["); for (size_t i = 0; i < s.chords.size(); ++i) printf ("%s[%d,\"%s\"]", i ? "," : "", s.chords[i].root, s.chords[i].minor ? "m" : ""); printf ("],\"drift\":["); for (size_t i = 0; i < s.driftMs.size(); ++i) printf ("%s%.1f", i ? "," : "", s.driftMs[i]);
    printf ("],\"M\":{"); for (size_t i = 0; i < s.parts.size(); ++i) printf ("%s\"%s\":[%.3f,%zu,%d]", i ? "," : "", s.parts[i].name.c_str(), s.parts[i].match, s.parts[i].weakBars.size(), s.parts[i].readRaw);
    printf ("},\"P\":{"); for (size_t i = 0; i < s.parts.size(); ++i) { printf ("%s\"%s\":[", i ? "," : "", s.parts[i].name.c_str()); for (size_t j = 0; j < s.parts[i].notes.size(); ++j) { auto& n = s.parts[i].notes[j]; printf ("%s[%d,%.3f,%.3f,%d]", j ? "," : "", n.pitch, n.beat, n.len, n.vel); } printf ("]"); } printf ("}}\n"); fprintf (stderr, "%.1f s\n", el());
}
