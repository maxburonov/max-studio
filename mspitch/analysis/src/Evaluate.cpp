#include "mspitch/analysis/Evaluate.h"
#include "mspitch/analysis/Notes.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace mspitch
{
    namespace
    {
        double percentile (std::vector<double> v, double p)
        {
            if (v.empty()) return 0.0;
            std::sort (v.begin(), v.end());
            const double idx = p * (double) (v.size() - 1);
            const size_t lo = (size_t) std::floor (idx), hi = std::min (v.size() - 1, lo + 1);
            return v[lo] + (v[hi] - v[lo]) * (idx - (double) lo);
        }
    }

    F0Metrics evaluate (const F0Track& est, const GroundTruth& g, double guard)
    {
        F0Metrics m;
        std::vector<double> errs, steady;
        int within50 = 0, within10 = 0, steadyVoiced = 0, steadyWithin10 = 0, octave = 0;
        const int guardFrames = (int) std::lround (guard / g.hopSeconds);
        for (size_t i = 0; i < g.cents.size(); ++i)
        {
            const double t = (double) i * g.hopSeconds;
            const long k = est.hopSeconds > 0 ? std::lround (t / est.hopSeconds) : -1;
            const bool haveEst = k >= 0 && k < (long) est.frames.size();
            const bool ev = haveEst && est.frames[(size_t) k].voiced;
            bool nearEdge = false;
            for (int d = -guardFrames; d <= guardFrames && ! nearEdge; ++d)
            {
                const long j = (long) i + d;
                if (j >= 0 && j < (long) g.voiced.size() && g.voiced[(size_t) j] != g.voiced[i]) nearEdge = true;
                // a note change inside a legato line is an edge too
                if (j >= 0 && j < (long) g.noteIndex.size() && g.noteIndex[(size_t) j] != g.noteIndex[i]) nearEdge = true;
            }
            if (g.voiced[i])
            {
                ++m.truthVoiced;
                if (! nearEdge) ++steadyVoiced;
                if (ev)
                {
                    ++m.bothVoiced;
                    const double e = std::abs (est.frames[(size_t) k].cents - g.cents[i]);
                    errs.push_back (e);
                    if (e <= 50) ++within50;
                    if (e <= 10) ++within10;
                    if (e > 600) ++octave;
                    if (! nearEdge) { steady.push_back (e); if (e <= 10) ++steadyWithin10; }
                }
            }
            else
            {
                ++m.truthUnvoiced;
                if (ev && ! nearEdge) ++m.falseAlarms;
            }
        }
        if (! errs.empty())
        {
            double sum = 0; for (auto e : errs) sum += e;
            m.meanAbsCents = sum / (double) errs.size();
            m.medianAbsCents = percentile (errs, 0.5);
            m.p95AbsCents = percentile (errs, 0.95);
            m.maxAbsCents = *std::max_element (errs.begin(), errs.end());
            m.octaveErrors = (double) octave / (double) errs.size();
        }
        if (m.truthVoiced > 0)
        {
            m.rpa50 = (double) within50 / m.truthVoiced;
            m.rpa10 = (double) within10 / m.truthVoiced;
            m.voicingRecall = (double) m.bothVoiced / m.truthVoiced;
        }
        if (m.truthUnvoiced > 0) m.voicingFalseAlarm = (double) m.falseAlarms / m.truthUnvoiced;
        m.steadyMedianAbsCents = percentile (steady, 0.5);
        m.steadyP95AbsCents = percentile (steady, 0.95);
        m.steadyRpa10 = steadyVoiced > 0 ? (double) steadyWithin10 / steadyVoiced : 0.0;
        return m;
    }

    std::string metricsHeader()
    {
        return "| signal | median c | p95 c | mean c | max c | RPA50 | RPA10 | steady median c | steady p95 c | steady RPA10 | octave err | voicing recall | false alarm |\n"
               "|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    }

    std::string metricsRow (const std::string& name, const F0Metrics& m)
    {
        char b[512];
        std::snprintf (b, sizeof b, "| %s | %.2f | %.2f | %.2f | %.1f | %.1f%% | %.1f%% | %.2f | %.2f | %.1f%% | %.2f%% | %.1f%% | %.2f%% |\n",
                       name.c_str(), m.medianAbsCents, m.p95AbsCents, m.meanAbsCents, m.maxAbsCents, 100 * m.rpa50, 100 * m.rpa10,
                       m.steadyMedianAbsCents, m.steadyP95AbsCents, 100 * m.steadyRpa10, 100 * m.octaveErrors, 100 * m.voicingRecall, 100 * m.voicingFalseAlarm);
        return b;
    }

    NoteMetrics evaluateNotes (const std::vector<Note>& notes, const SynthScore& score, double tol)
    {
        NoteMetrics m;
        m.truthNotes = (int) score.notes.size();
        m.estNotes = (int) notes.size();
        std::vector<bool> used (notes.size(), false);
        std::vector<double> on, glideOn, off, centre;
        for (auto& t : score.notes)
        {
            const double ref = t.glideIn > 0 ? t.start + t.glideIn * 0.5 : t.start;
            int best = -1; double bestD = tol;
            for (size_t i = 0; i < notes.size(); ++i)
            {
                if (used[i]) continue;
                const double d = std::abs (notes[i].start - ref);
                if (d <= bestD) { bestD = d; best = (int) i; }
            }
            if (best < 0) continue;
            used[(size_t) best] = true;
            ++m.matched;
            (t.glideIn > 0 ? glideOn : on).push_back (bestD * 1000.0);
            off.push_back (std::abs (notes[(size_t) best].end - (t.start + t.duration)) * 1000.0);
            centre.push_back (std::abs (notes[(size_t) best].centreCents - t.cents));
        }
        m.precision = m.estNotes > 0 ? (double) m.matched / m.estNotes : 0.0;
        m.recall = m.truthNotes > 0 ? (double) m.matched / m.truthNotes : 0.0;
        m.f1 = m.precision + m.recall > 0 ? 2 * m.precision * m.recall / (m.precision + m.recall) : 0.0;
        m.medianOnsetMs = percentile (on, 0.5); m.p95OnsetMs = percentile (on, 0.95);
        m.medianGlideOnsetMs = percentile (glideOn, 0.5); m.p95GlideOnsetMs = percentile (glideOn, 0.95);
        m.medianOffsetMs = percentile (off, 0.5); m.p95OffsetMs = percentile (off, 0.95);
        m.medianCentreCents = percentile (centre, 0.5); m.p95CentreCents = percentile (centre, 0.95);
        return m;
    }

    std::string noteMetricsHeader()
    {
        return "| signal | notes truth / found | onset F1 | precision | recall | onset median ms | onset p95 ms | slide onset median ms | slide p95 ms | offset median ms | offset p95 ms | centre median c | centre p95 c |\n"
               "|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
    }

    std::string noteMetricsRow (const std::string& name, const NoteMetrics& m)
    {
        char b[512];
        std::snprintf (b, sizeof b, "| %s | %d / %d | %.3f | %.3f | %.3f | %.1f | %.1f | %.1f | %.1f | %.1f | %.1f | %.2f | %.2f |\n",
                       name.c_str(), m.truthNotes, m.estNotes, m.f1, m.precision, m.recall, m.medianOnsetMs, m.p95OnsetMs,
                       m.medianGlideOnsetMs, m.p95GlideOnsetMs, m.medianOffsetMs, m.p95OffsetMs, m.medianCentreCents, m.p95CentreCents);
        return b;
    }
}
