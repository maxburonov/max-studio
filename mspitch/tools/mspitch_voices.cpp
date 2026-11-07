// The user's own vocal recordings: what is in them, and the breath model trained on them.
//   mspitch_voices scan   <folder> <out.csv> [report.md]  - every .wav: pitch (pYIN + MaxF0), sibilants, breath
//                                                         candidates (with their numbers); a markdown summary
//   mspitch_voices train  <candidates.csv> <model.json>   - the breath model, from these recordings only
//   mspitch_voices check  <candidates.csv> <model.json>   - how the model agrees with the rules, file by file held out
// Breath labels: there is no hand-made truth yet, so the training labels are the clear cases the rules give in these
// recordings (score >= 0.85 = breath, <= 0.15 = not), and the model learns how breaths look in THIS singer's
// recordings (their level, colour, place). Unclear candidates are not used for training. When the user marks some
// breaths by ear, those labels replace these (column "label" in the csv: 1 / 0 / empty).
#include "mspitch/analysis/Breaths.h"
#include "mspitch/analysis/Notes.h"
#include "mspitch/core/Units.h"
#include "mspitch/core/WavIO.h"
#include "mspitch/ml/HarmonicNet.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace mspitch;

namespace
{
    double pct (std::vector<double> v, double q) { if (v.empty()) return 0; std::sort (v.begin(), v.end()); return v[(size_t) (q * (double) (v.size() - 1))]; }

    struct Row { std::string file; double start = 0, end = 0, ruleScore = 0; BreathFeatures f; int label = -1; };

    std::vector<Row> readCsv (const std::string& path)
    {
        std::vector<Row> rows; std::ifstream in (path); std::string line;
        std::getline (in, line);                                   // header
        while (std::getline (in, line))
        {
            std::vector<std::string> c; std::stringstream ss (line); std::string x;
            while (std::getline (ss, x, ',')) c.push_back (x);
            if (c.size() < 12) continue;
            Row r; r.file = c[0]; r.start = std::stod (c[1]); r.end = std::stod (c[2]); r.ruleScore = std::stod (c[3]);
            double* v[] = { &r.f.durationS, &r.f.levelAboveFloorDb, &r.f.levelBelowVoiceDb, &r.f.highLowRatioDb, &r.f.centroidHz, &r.f.flatness, &r.f.gapToNextVoiceS, &r.f.gapFromLastVoiceS };
            for (int i = 0; i < 8; ++i) *v[i] = std::stod (c[(size_t) 4 + (size_t) i]);
            r.f.centroidHz *= 1000.0;                             // (the CSV has it in kHz; the feature is in Hz)
            if (c.size() > 12 && ! c[12].empty()) r.label = std::stoi (c[12]);
            rows.push_back (r);
        }
        return rows;
    }

    int scan (const std::string& dir, const std::string& csv, const std::string& report)
    {
        std::vector<fs::path> files;
        for (auto& e : fs::directory_iterator (dir))
            if (e.is_regular_file()) { auto x = e.path().extension().string(); std::transform (x.begin(), x.end(), x.begin(), ::tolower); if (x == ".wav") files.push_back (e.path()); }
        std::sort (files.begin(), files.end());
        std::ofstream out (csv);
        out << "file,start,end,rule_score,duration_s,above_floor_db,below_voice_db,high_low_db,centroid_khz,flatness,gap_next_s,gap_last_s,label\n";
        std::ofstream md;
        if (! report.empty())
        {
            md.open (report);
            md << "| file | length | Hz | ch | pitch p5-p95 (Hz) | median | voice | notes | vibrato notes | slides | off 12-TET (median c) | sibilants | breath candidates | MaxF0 vs pYIN differ (>50 c) |\n"
                  "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
        }
        HarmonicNet net; net.loadBuiltIn();
        for (auto& p : files)
        {
            Signal sig; std::string err;
            if (! readWav (p.string(), sig, -1, &err)) { std::printf ("%s: %s\n", p.filename().string().c_str(), err.c_str()); continue; }
            // (channel count, from the header)
            int ch = 0; { std::ifstream h (p, std::ios::binary); unsigned char b[64] {}; h.read ((char*) b, 64); for (int i = 12; i + 8 < 64; ++i) if (b[i] == 'f' && b[i + 1] == 'm' && b[i + 2] == 't') { ch = b[i + 10] | b[i + 11] << 8; break; } }
            auto t = PYin().analyse (sig);
            auto m = neuralTrack (sig, t, net, NeuralMode::model);
            auto sib = detectSibilants (sig, t);
            auto cands = findBreathCandidates (sig, t, sib);
            auto notes = splitNotes (t);
            for (auto& b : cands)
            {
                const auto v = b.features.vec();
                out << p.filename().string() << "," << b.start << "," << b.end << "," << b.score;
                for (double x : v) out << "," << x;
                out << ",\n";
            }
            std::vector<double> hz, off; long differ = 0, both = 0;
            for (size_t f = 0; f < t.frames.size(); ++f)
                if (t.frames[f].voiced)
                {
                    hz.push_back (t.frames[f].hz);
                    const double d = std::fmod (std::fmod (t.frames[f].cents, 100.0) + 100.0, 100.0);
                    off.push_back (std::min (d, 100.0 - d));
                    ++both; if (std::abs (m.frames[f].cents - t.frames[f].cents) > 50) ++differ;
                }
            int vib = 0, slides = 0;
            for (auto& n : notes)
            {
                // vibrato: the curve crosses its own slow line 4-8 times a second with > 20 c swing; a slide: the
                // first 80 ms move > 80 c
                std::vector<double> c;
                for (int f = n.firstFrame; f <= n.lastFrame; ++f) if (t.frames[(size_t) f].voiced) c.push_back (t.frames[(size_t) f].cents);
                if (c.size() < 40) continue;
                int cross = 0; double lo = 1e9, hi = -1e9;
                for (size_t i = 10; i + 10 < c.size(); ++i)
                {
                    double a = 0; for (size_t k = i - 10; k <= i + 10; ++k) a += c[k]; a /= 21.0;
                    const double d = c[i] - a; lo = std::min (lo, d); hi = std::max (hi, d);
                    double a2 = 0; for (size_t k = i - 9; k <= i + 11 && k < c.size(); ++k) a2 += c[k]; a2 /= 21.0;
                    if ((c[i] - a) * (c[i + 1] - a2) < 0) ++cross;
                }
                const double rate = cross / 2.0 / ((double) c.size() * t.hopSeconds);
                if (hi - lo > 40 && rate > 3.5 && rate < 8.5) ++vib;
                if (std::abs (c[std::min<size_t> (16, c.size() - 1)] - c[0]) > 80) ++slides;
            }
            const double p5 = pct (hz, 0.05), p95 = pct (hz, 0.95), med = pct (hz, 0.5);
            const char* voice = med < 165 ? "low (male?)" : med < 260 ? "middle" : "high (female?)";
            std::printf ("%s: %.1f s, %zu breath candidates\n", p.filename().string().c_str(), sig.durationSeconds(), cands.size());
            if (md.is_open())
            {
                char line[600];
                std::snprintf (line, sizeof line, "| %s | %d:%02d | %.0f | %d | %.0f-%.0f | %.0f | %s | %zu | %d | %d | %.1f | %zu | %zu | %.2f%% |\n",
                               p.filename().string().c_str(), (int) sig.durationSeconds() / 60, (int) sig.durationSeconds() % 60, sig.sampleRate, ch, p5, p95, med, voice,
                               notes.size(), vib, slides, pct (off, 0.5), sib.segments.size(), cands.size(), both ? 100.0 * differ / both : 0.0);
                md << line;
            }
            std::fflush (stdout);
        }
        return 0;
    }

    // logistic regression (standardised inputs, L2), gradient descent
    BreathModel fit (const std::vector<const Row*>& rows, const std::vector<int>& y)
    {
        BreathModel m; const int D = BreathFeatures::count; const size_t n = rows.size();
        m.mean.assign (D, 0.0); m.sd.assign (D, 1.0); m.w.assign (D, 0.0); m.b = 0;
        for (auto* r : rows) { auto v = r->f.vec(); for (int d = 0; d < D; ++d) m.mean[(size_t) d] += v[(size_t) d] / (double) n; }
        for (auto* r : rows) { auto v = r->f.vec(); for (int d = 0; d < D; ++d) m.sd[(size_t) d] += std::pow (v[(size_t) d] - m.mean[(size_t) d], 2) / (double) n; }
        for (auto& s : m.sd) s = std::sqrt (std::max (1e-9, s - 1.0));
        for (int it = 0; it < 3000; ++it)
        {
            std::vector<double> g (D, 0.0); double gb = 0;
            for (size_t i = 0; i < n; ++i)
            {
                auto v = rows[i]->f.vec(); double z = m.b;
                for (int d = 0; d < D; ++d) z += m.w[(size_t) d] * (v[(size_t) d] - m.mean[(size_t) d]) / m.sd[(size_t) d];
                const double e = 1.0 / (1.0 + std::exp (-z)) - y[i];
                for (int d = 0; d < D; ++d) g[(size_t) d] += e * (v[(size_t) d] - m.mean[(size_t) d]) / m.sd[(size_t) d];
                gb += e;
            }
            for (int d = 0; d < D; ++d) m.w[(size_t) d] -= 0.1 * (g[(size_t) d] / (double) n + 0.01 * m.w[(size_t) d]);
            m.b -= 0.1 * gb / (double) n;
        }
        return m;
    }

    void labelled (const std::vector<Row>& rows, std::vector<const Row*>& x, std::vector<int>& y)
    {
        for (auto& r : rows)
        {
            const int lab = r.label >= 0 ? r.label : r.ruleScore >= 0.85 ? 1 : r.ruleScore <= 0.15 ? 0 : -1;
            if (lab < 0) continue;
            x.push_back (&r); y.push_back (lab);
        }
    }

    int train (const std::string& csv, const std::string& out)
    {
        auto rows = readCsv (csv);
        std::vector<const Row*> x; std::vector<int> y;
        labelled (rows, x, y);
        const long pos = std::count (y.begin(), y.end(), 1);
        if (pos < 5 || (long) y.size() - pos < 5) { std::printf ("too few clear cases to train (%ld breath, %ld not)\n", pos, (long) y.size() - pos); return 1; }
        auto m = fit (x, y);
        std::map<std::string, int> files; for (auto& r : rows) files[r.file]++;
        char info[300];
        std::snprintf (info, sizeof info, "the user's own vocals: %zu files, %zu candidates, %ld breath / %ld not used for training", files.size(), rows.size(), pos, (long) y.size() - pos);
        m.trainedOn = info;
        if (! m.save (out)) return 1;
        std::printf ("saved %s (%s)\n", out.c_str(), info);
        return 0;
    }

    int check (const std::string& csv)
    {
        // every file held out once: trained on the others, scored on it
        auto rows = readCsv (csv);
        std::map<std::string, std::vector<const Row*>> byFile;
        for (auto& r : rows) byFile[r.file].push_back (&r);
        long agree = 0, total = 0, unclearBreath = 0, unclear = 0;
        for (auto& [file, mine] : byFile)
        {
            std::vector<Row> others; for (auto& r : rows) if (r.file != file) others.push_back (r);
            std::vector<const Row*> x; std::vector<int> y; labelled (others, x, y);
            if (std::count (y.begin(), y.end(), 1) < 5 || std::count (y.begin(), y.end(), 0) < 5) continue;
            auto m = fit (x, y);
            for (auto* r : mine)
            {
                const double s = m.score (r->f);
                const int lab = r->label >= 0 ? r->label : r->ruleScore >= 0.85 ? 1 : r->ruleScore <= 0.15 ? 0 : -1;
                if (lab >= 0) { ++total; if ((s >= 0.5) == (lab == 1)) ++agree; }
                else { ++unclear; if (s >= 0.5) ++unclearBreath; }
            }
        }
        std::printf ("held-out files: the model agrees with the clear cases in %ld of %ld (%.1f%%); of %ld unclear candidates it calls %ld breaths\n",
                     agree, total, total ? 100.0 * agree / total : 0.0, unclear, unclearBreath);
        return 0;
    }
}

int main (int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    if (cmd == "scan" && argc >= 4) return scan (argv[2], argv[3], argc > 4 ? argv[4] : "");
    if (cmd == "train" && argc >= 4) return train (argv[2], argv[3]);
    if (cmd == "check" && argc >= 3) return check (argv[2]);
    std::printf ("usage: mspitch_voices scan <folder> <out.csv> [report.md] | train <candidates.csv> <model.json> | check <candidates.csv>\n");
    return 1;
}
