#include "mspitch/analysis/Notes.h"
#include <algorithm>
#include <cmath>

namespace mspitch
{
    namespace
    {
        double median (std::vector<double> v)
        {
            if (v.empty()) return 0.0;
            std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
            return v[v.size() / 2];
        }
    }

    std::vector<Note> splitNotes (const F0Track& t, const NoteSplitParams& p)
    {
        std::vector<Note> notes;
        const auto& fr = t.frames;
        const int n = (int) fr.size();
        if (n == 0 || t.hopSeconds <= 0) return notes;
        const int bridge = (int) std::lround (p.bridgeSeconds / t.hopSeconds);
        const int half = std::max (1, (int) std::lround (p.smoothSeconds / t.hopSeconds / 2));
        const int minFrames = std::max (2, (int) std::lround (p.minNoteSeconds / t.hopSeconds));

        auto finish = [&] (int a, int b)
        {
            if (b < a) return;
            Note x; x.firstFrame = a; x.lastFrame = b;
            std::vector<double> c; double lo = 1e9, hi = -1e9, db = 0, conf = 0; int k = 0;
            for (int i = a; i <= b; ++i)
                if (fr[(size_t) i].voiced)
                {
                    c.push_back (fr[(size_t) i].cents); lo = std::min (lo, fr[(size_t) i].cents); hi = std::max (hi, fr[(size_t) i].cents);
                    db += fr[(size_t) i].rmsDb; conf += fr[(size_t) i].confidence; ++k;
                }
            if (k == 0) return;
            x.centreCents = median (c); x.lowCents = lo; x.highCents = hi; x.rmsDb = db / k; x.confidence = conf / k;
            x.start = fr[(size_t) a].time; x.end = fr[(size_t) b].time + t.hopSeconds;
            notes.push_back (x);
        };

        for (int i = 0; i < n;)
        {
            if (! fr[(size_t) i].voiced) { ++i; continue; }
            // a voiced run (short gaps bridged)
            int e = i, gap = 0;
            for (int j = i; j < n; ++j)
            {
                if (fr[(size_t) j].voiced) { e = j; gap = 0; }
                else if (++gap > bridge) break;
            }
            // the smoothed curve over the run
            std::vector<double> sm ((size_t) (e - i + 1), 0.0);
            for (int j = i; j <= e; ++j)
            {
                double s = 0; int k = 0;
                for (int q = std::max (i, j - half); q <= std::min (e, j + half); ++q) if (fr[(size_t) q].voiced) { s += fr[(size_t) q].cents; ++k; }
                sm[(size_t) (j - i)] = k > 0 ? s / k : 0.0;
            }
            // walk: a note keeps going while the smoothed pitch stays near its running centre
            std::vector<std::pair<int, int>> pieces;
            int a = i; double sum = sm[0]; int cnt = 1;
            for (int j = i + 1; j <= e; ++j)
            {
                const double centre = sum / cnt, v = sm[(size_t) (j - i)];
                if (std::abs (v - centre) > p.splitCents && cnt >= 2) { pieces.push_back ({ a, j - 1 }); a = j; sum = v; cnt = 1; }
                else { sum += v; ++cnt; }
            }
            pieces.push_back ({ a, e });
            // a piece that is mostly a slide (the smoothed pitch keeps moving) belongs to the note it slides into
            auto isGlide = [&] (const std::pair<int, int>& pc)
            {
                const int len = pc.second - pc.first + 1;
                if (len * t.hopSeconds > 0.4) return false;
                // the raw curve moves a lot and never settles: no 60 ms stretch stays within +-25 cents
                std::vector<double> c;
                for (int q = pc.first; q <= pc.second; ++q) if (fr[(size_t) q].voiced) c.push_back (fr[(size_t) q].cents);
                if (c.size() < 3) return true;
                const int need = std::max (3, (int) std::lround (0.06 / t.hopSeconds));
                for (size_t a0 = 0; a0 + (size_t) need <= c.size(); ++a0)
                {
                    double lo2 = 1e9, hi2 = -1e9;
                    for (size_t q = a0; q < a0 + (size_t) need; ++q) { lo2 = std::min (lo2, c[q]); hi2 = std::max (hi2, c[q]); }
                    if (hi2 - lo2 <= 50.0) return false;        // it settles somewhere: a real (short) note
                }
                std::vector<double> sorted = c;
                std::sort (sorted.begin(), sorted.end());
                return sorted[sorted.size() * 9 / 10] - sorted[sorted.size() / 10] > 2.0 * p.splitCents;
            };
            for (size_t k = 0; k + 1 < pieces.size();)
                if (isGlide (pieces[k])) { pieces[k + 1].first = pieces[k].first; pieces.erase (pieces.begin() + (long) k); }
                else ++k;
            // short pieces (scoops) join the neighbour
            for (bool merged = true; merged && pieces.size() > 1;)
            {
                merged = false;
                for (size_t k = 0; k < pieces.size(); ++k)
                {
                    if (pieces[k].second - pieces[k].first + 1 >= minFrames) continue;
                    if (k + 1 < pieces.size() && (k == 0 || pieces[k + 1].second - pieces[k + 1].first > pieces[k - 1].second - pieces[k - 1].first))
                    { pieces[k + 1].first = pieces[k].first; pieces.erase (pieces.begin() + (long) k); }
                    else if (k > 0) { pieces[k - 1].second = pieces[k].second; pieces.erase (pieces.begin() + (long) k); }
                    else continue;
                    merged = true; break;
                }
            }
            // each boundary moves to where the curve crosses half way between the two notes' centres
            // (the smoothed curve lags behind the real change)
            auto pieceMedian = [&] (const std::pair<int, int>& pc)
            {
                std::vector<double> c;
                for (int q = pc.first; q <= pc.second; ++q) if (fr[(size_t) q].voiced) c.push_back (fr[(size_t) q].cents);
                return median (c);
            };
            for (size_t k = 0; k + 1 < pieces.size(); ++k)
            {
                const double ma = pieceMedian (pieces[k]), mb = pieceMedian (pieces[k + 1]), mid = 0.5 * (ma + mb);
                const int lo = pieces[k].first + minFrames / 2, hi = pieces[k + 1].second - minFrames / 2;
                for (int q = std::max (lo, pieces[k + 1].first - 3 * half); q <= std::min (hi, pieces[k + 1].first + 3 * half); ++q)
                {
                    if (! fr[(size_t) q].voiced) continue;
                    if ((mb > ma) ? fr[(size_t) q].cents >= mid : fr[(size_t) q].cents <= mid)
                    { pieces[k].second = q - 1; pieces[k + 1].first = q; break; }
                }
            }
            // a slide left on its own after that joins the note it leads into
            for (size_t k = 0; k + 1 < pieces.size();)
                if (isGlide (pieces[k])) { pieces[k + 1].first = pieces[k].first; pieces.erase (pieces.begin() + (long) k); }
                else ++k;
            // last tidy: pieces with (nearly) the same centre are one note; a sliver left by the boundary move joins
            // the neighbour nearer in pitch
            for (bool again = true; again && pieces.size() > 1;)
            {
                again = false;
                for (size_t k = 0; k + 1 < pieces.size(); ++k)
                {
                    const double ma = pieceMedian (pieces[k]), mb = pieceMedian (pieces[k + 1]);
                    const int la = pieces[k].second - pieces[k].first + 1, lb = pieces[k + 1].second - pieces[k + 1].first + 1;
                    bool join = std::abs (ma - mb) < 0.6 * p.splitCents;
                    if (! join && (la < minFrames || lb < minFrames))
                    {
                        // the sliver goes to whichever side is nearer in pitch
                        const size_t sliver = la < minFrames ? k : k + 1;
                        const double ms = pieceMedian (pieces[sliver]);
                        const double other = sliver == k ? mb : ma;
                        const double far = sliver == k ? (k > 0 ? pieceMedian (pieces[k - 1]) : 1e9) : (k + 2 < pieces.size() ? pieceMedian (pieces[k + 2]) : 1e9);
                        join = std::abs (ms - other) <= std::abs (ms - far);
                    }
                    if (join) { pieces[k].second = pieces[k + 1].second; pieces.erase (pieces.begin() + (long) k + 1); again = true; break; }
                }
            }
            for (auto& pc : pieces) finish (pc.first, pc.second);
            i = e + 1;
        }
        return notes;
    }
}
