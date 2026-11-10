// Max Rebuild: see Rebuild.h. The same steps as maxdsp/tools/vocalmatch/neural/rebuild.py.
#include "maxdsp/vocal/Rebuild.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace maxdsp::vocal
{
    namespace
    {
        double ramp (double v, double a, double b) { return std::clamp ((v - a) / (b - a), 0.0, 1.0); }

        // the engine's envelopeAt on the grid (linear in power between harmonics, flat beyond the ends), then a light
        // smoothing across frequency (7 grid points, in power): dB
        std::vector<float> envelopeDb (const std::vector<double>& amp, double f0, size_t G, double gridHz)
        {
            std::vector<double> p (G, 1e-14);
            const size_t H = amp.size();
            if (H == 0) return std::vector<float> (G, -140.0f);
            for (size_t g = 0; g < G; ++g)
            {
                const double pos = std::clamp (g * gridHz / f0, 1.0, (double) H);
                const size_t i = std::clamp ((size_t) std::floor (pos), (size_t) 1, H), j = std::min (i + 1, H);
                const double t = pos - (double) i, a = amp[i - 1] * amp[i - 1], b = amp[j - 1] * amp[j - 1];
                p[g] = a + (b - a) * t;
            }
            std::vector<float> out (G);
            const int w = 3;
            for (size_t g = 0; g < G; ++g)
            {
                double s = 0;
                for (int d = -w; d <= w; ++d) s += p[(size_t) std::clamp ((long) g + d, 0L, (long) G - 1)];
                out[g] = (float) (10.0 * std::log10 (s / (2 * w + 1) + 1e-14));
            }
            return out;
        }

        // the harmonics' power as the engine sums it (the envelope at the harmonic frequencies), dB
        double levelDb (const std::vector<float>& db, double f0, double gridHz, double maxHz)
        {
            double s = 0;
            const size_t G = db.size();
            for (double hz = f0; hz <= maxHz; hz += f0)
            {
                const double pos = std::min (hz / gridHz, (double) G - 1.0);
                const size_t i = (size_t) pos, j = std::min (i + 1, G - 1);
                s += std::pow (10.0, (db[i] + (db[j] - db[i]) * (pos - (double) i)) / 10.0);
            }
            return 10.0 * std::log10 (s + 1e-14);
        }

        double median (std::vector<double> v)
        {
            if (v.empty()) return 0.0;
            std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
            return v[v.size() / 2];
        }
    }

    TimbreTrack buildTimbre (const Signal& voice, const PitchEdit& edit, const std::vector<double>& confidence,
                             const ContentFeatures& content, const RebuildSettings& s, RebuildReport* report)
    {
        TimbreTrack track;
        track.gridHz = s.gridHz;
        const size_t K = edit.sourceHz.size(), C = (size_t) content.rows(), D = (size_t) std::max (1, content.dim);
        track.mix.assign (K, 0.0f); track.db.assign (K, {});
        if (K == 0 || C == 0 || voice.empty()) return track;
        const double hop = edit.hopSeconds, sr = voice.sampleRate;
        const size_t G = (size_t) (s.maxHz / s.gridHz) + 1;
        auto shiftAt = [&] (size_t k) { return k < edit.shiftCents.size() ? edit.shiftCents[k] : 0.0; };
        auto confAt = [&] (size_t k) { return confidence.empty() ? 1.0 : confidence[std::min (k, confidence.size() - 1)]; };
        auto voicedAt = [&] (size_t k) { return edit.sourceHz[k] > 40.0; };
        auto cvOf = [&] (size_t k) { return std::min (C - 1, (size_t) std::lround ((double) k * hop / content.frameSeconds)); };

        // what to rebuild: a big move, or a voice that does not hold the tone; held (max over 7 frames), then softened
        // over 9 frames (45 ms)
        std::vector<double> bad (K, 0.0), held (K, 0.0);
        for (size_t k = 0; k < K; ++k)
            if (voicedAt (k))
                bad[k] = std::max (ramp (std::abs (shiftAt (k)), s.moveFromCents, s.moveFullCents), ramp (s.unsureFrom - confAt (k), 0.0, s.unsureFrom - s.unsureFull));
        for (size_t k = 0; k < K; ++k)
            for (long d = -3; d <= 3; ++d) held[k] = std::max (held[k], bad[(size_t) std::clamp ((long) k + d, 0L, (long) K - 1)]);
        for (size_t k = 0; k < K; ++k)
        {
            double a = 0;
            for (long d = -4; d <= 4; ++d) a += held[(size_t) std::clamp ((long) k + d, 0L, (long) K - 1)];
            bad[k] = voicedAt (k) ? a / 9.0 : 0.0;
        }
        std::vector<size_t> pool, todo;
        for (size_t k = 0; k < K; ++k)
        {
            if (! voicedAt (k)) continue;
            if (bad[k] > 1e-6) todo.push_back (k);
            if (bad[k] < 0.05 && std::abs (shiftAt (k)) < s.poolMoveCents && confAt (k) > s.poolConfidence) pool.push_back (k);
        }
        if (report != nullptr) { report->poolFrames = pool.size(); report->rebuiltFrames = 0; }
        if (pool.size() < (size_t) s.neighbours * 4 || todo.empty()) return track;

        // the frames' envelopes
        auto env = [&] (size_t k)
        {
            const auto amp = harmonicAmplitudes (voice.samples, sr, std::lround ((double) k * hop * sr), edit.sourceHz[k], 3.0, s.maxHz);
            return envelopeDb (amp, edit.sourceHz[k], G, s.gridHz);
        };
        std::vector<std::vector<float>> poolEnv (pool.size());
        std::vector<double> poolSt (pool.size());
        for (size_t i = 0; i < pool.size(); ++i)
        {
            poolEnv[i] = env (pool[i]);
            const double l = levelDb (poolEnv[i], edit.sourceHz[pool[i]], s.gridHz, s.maxHz);
            for (auto& v : poolEnv[i]) v = (float) (v - l);                          // each at 0 dB
            poolSt[i] = 12.0 * std::log2 (edit.sourceHz[pool[i]]);
        }

        // the content features: the take's mean taken off, unit length
        std::vector<double> mean (D, 0.0);
        for (size_t c = 0; c < C; ++c) for (size_t d = 0; d < D; ++d) mean[d] += content.data[c * D + d];
        for (auto& m : mean) m /= (double) C;
        std::vector<float> unit (C * D);
        for (size_t c = 0; c < C; ++c)
        {
            double n = 0;
            for (size_t d = 0; d < D; ++d) { const double v = content.data[c * D + d] - mean[d]; unit[c * D + d] = (float) v; n += v * v; }
            n = 1.0 / (std::sqrt (n) + 1e-9);
            for (size_t d = 0; d < D; ++d) unit[c * D + d] = (float) (unit[c * D + d] * n);
        }
        // the content frames the pool uses (one similarity per pair of content frames)
        std::vector<size_t> poolCv (pool.size()), usedCv;
        std::vector<long> slot (C, -1);
        for (size_t i = 0; i < pool.size(); ++i)
        {
            const size_t c = cvOf (pool[i]);
            if (slot[c] < 0) { slot[c] = (long) usedCv.size(); usedCv.push_back (c); }
            poolCv[i] = (size_t) slot[c];
        }
        std::vector<float> sim (usedCv.size());
        size_t simFor = (size_t) -1;
        const long notNear = std::lround (s.notNearSeconds / hop);
        std::vector<double> sims, dists;
        std::vector<std::pair<float, size_t>> cand;
        for (size_t k : todo)
        {
            const size_t c = cvOf (k);
            if (c != simFor)
            {
                const float* q = &unit[c * D];
                for (size_t u = 0; u < usedCv.size(); ++u)
                {
                    const float* p = &unit[usedCv[u] * D];
                    float a = 0; for (size_t d = 0; d < D; ++d) a += q[d] * p[d];
                    sim[u] = a;
                }
                simFor = c;
            }
            const double st = 12.0 * std::log2 (edit.sourceHz[k]) + shiftAt (k) / 100.0;
            double width = s.pitchWindowSemitones;
            for (double w : { s.pitchWindowSemitones, 2.0 * s.pitchWindowSemitones, 1e9 })
            {
                size_t n = 0;
                for (double p : poolSt) if (std::abs (p - st) <= w) ++n;
                width = w;
                if (n >= 8) break;
            }
            cand.clear();
            for (size_t i = 0; i < pool.size(); ++i)
            {
                if (std::abs (poolSt[i] - st) > width) continue;
                if (std::abs ((long) pool[i] - (long) k) < notNear) continue;
                cand.emplace_back (sim[poolCv[i]], i);
            }
            if (cand.empty()) continue;
            const size_t nb = std::min (cand.size(), (size_t) std::max (1, s.neighbours));
            std::partial_sort (cand.begin(), cand.begin() + (long) nb, cand.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            std::vector<double> p (G, 0.0);
            double sm = 0, pd = 0;
            for (size_t j = 0; j < nb; ++j)
            {
                const auto& e = poolEnv[cand[j].second];
                for (size_t g = 0; g < G; ++g) p[g] += std::pow (10.0, e[g] / 10.0);
                sm += cand[j].first; pd += std::abs (poolSt[cand[j].second] - st);
            }
            const auto own = env (k);
            const double lvl = levelDb (own, edit.sourceHz[k], s.gridHz, s.maxHz);
            std::vector<float> corr (G);
            for (size_t g = 0; g < G; ++g)
                corr[g] = (float) std::clamp (10.0 * std::log10 (p[g] / (double) nb + 1e-14) + lvl - own[g], -s.clipDb, s.clipDb);
            track.mix[k] = (float) bad[k];
            track.db[k] = std::move (corr);
            sims.push_back (sm / (double) nb); dists.push_back (pd / (double) nb);
        }
        // smoothed over time (the neighbours change frame to frame): 15 ms
        {
            std::vector<std::vector<float>> sm (K);
            for (size_t k = 0; k < K; ++k)
            {
                if (track.db[k].empty()) continue;
                std::vector<float> a (G, 0.0f); int n = 0;
                for (long d = -1; d <= 1; ++d)
                {
                    const long j = (long) k + d;
                    if (j < 0 || j >= (long) K || track.db[(size_t) j].empty()) continue;
                    for (size_t g = 0; g < G; ++g) a[g] += track.db[(size_t) j][g];
                    ++n;
                }
                for (auto& v : a) v /= (float) n;
                sm[k] = std::move (a);
            }
            for (size_t k = 0; k < K; ++k) if (! sm[k].empty()) track.db[k] = std::move (sm[k]);
        }
        if (report != nullptr)
        {
            for (size_t k = 0; k < K; ++k) if (track.mix[k] > 0.0f && ! track.db[k].empty()) ++report->rebuiltFrames;
            report->medianSimilarity = median (sims);
            report->medianPitchSemitones = median (dists);
            for (size_t k = 0; k < K;)
            {
                if (bad[k] <= 0.5) { ++k; continue; }
                size_t j = k;
                while (j < K && bad[j] > 0.5) ++j;
                if ((double) (j - k) * hop >= 0.15) report->places.emplace_back ((double) k * hop, (double) j * hop);
                k = j;
            }
        }
        for (size_t k = 0; k < K; ++k) if (track.db[k].empty()) track.mix[k] = 0.0f;
        return track;
    }
}
