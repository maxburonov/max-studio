#include "mspitch/analysis/Breaths.h"
#include "pocketfft_hdronly.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <complex>
#include <fstream>
#include <sstream>

namespace mspitch
{
    namespace
    {
        double percentile (std::vector<double> v, double q)
        {
            if (v.empty()) return -200.0;
            std::sort (v.begin(), v.end());
            return v[(size_t) (q * (double) (v.size() - 1))];
        }
        double sigmoid (double x) { return 1.0 / (1.0 + std::exp (-x)); }
    }

    double breathRuleScore (const BreathFeatures& f)
    {
        // each piece of evidence counts: a breath-like length, clearly above the room but well below the singing,
        // spread / low-ish noise (not a sibilant), next to the voice
        double s = 0;
        s += f.durationS >= 0.12 && f.durationS <= 0.7 ? 1.0 : 0.3;
        s += f.levelAboveFloorDb >= 12 ? 1.0 : f.levelAboveFloorDb >= 8 ? 0.6 : 0.0;
        s += f.levelBelowVoiceDb >= 10 && f.levelBelowVoiceDb <= 45 ? 1.0 : 0.2;
        s += f.highLowRatioDb < 4 ? 1.0 : f.highLowRatioDb < 8 ? 0.4 : 0.0;
        s += f.flatness > 0.15 ? 1.0 : 0.4;
        s += std::min (f.gapToNextVoiceS, f.gapFromLastVoiceS) < 0.25 ? 1.0 : 0.3;
        return sigmoid ((s - 4.0) * 1.6);
    }

    double BreathModel::score (const BreathFeatures& f) const
    {
        if (! valid()) return breathRuleScore (f);
        const auto x = f.vec();
        double z = b;
        for (int i = 0; i < BreathFeatures::count; ++i) z += w[(size_t) i] * (x[(size_t) i] - mean[(size_t) i]) / std::max (1e-9, sd[(size_t) i]);
        return sigmoid (z);
    }

    bool BreathModel::save (const std::string& path) const
    {
        nlohmann::json j; j["format"] = "mspitch-breath-model"; j["w"] = w; j["b"] = b; j["mean"] = mean; j["sd"] = sd; j["trainedOn"] = trainedOn;
        std::ofstream f (path); if (! f) return false; f << j.dump (1); return (bool) f;
    }
    bool BreathModel::load (const std::string& path)
    {
        std::ifstream f (path); if (! f) return false;
        std::stringstream ss; ss << f.rdbuf();
        return loadFromText (ss.str());
    }

    bool BreathModel::loadFromText (const std::string& text)
    {
        auto j = nlohmann::json::parse (text, nullptr, false);
        if (j.is_discarded() || j.value ("format", std::string()) != "mspitch-breath-model") return false;
        w = j["w"].get<std::vector<double>>(); b = j["b"]; mean = j["mean"].get<std::vector<double>>(); sd = j["sd"].get<std::vector<double>>();
        trainedOn = j.value ("trainedOn", std::string());
        return valid() && mean.size() == w.size() && sd.size() == w.size();
    }

    std::vector<Breath> findBreathCandidates (const Signal& s, const F0Track& t, const SibilantTrack& sib, const BreathParams& p, const BreathModel* model)
    {
        std::vector<Breath> out;
        const size_t nf = t.frames.size();
        if (nf == 0 || s.samples.empty()) return out;
        const double sr = s.sampleRate, hop = t.hopSeconds;
        // the floor (quiet frames) and the singing level (voiced frames)
        std::vector<double> lv, vl;
        for (auto& f : t.frames) { if (! f.voiced && f.rmsDb > -150) lv.push_back (f.rmsDb); if (f.voiced) vl.push_back (f.rmsDb); }
        // the floor: the quiet tenth of the unvoiced frames (digital silence left out)
        const double floorDb = lv.empty() ? -90.0 : percentile (lv, 0.10), voiceDb = percentile (vl, 0.5);
        std::vector<bool> pass (nf, false);
        for (size_t f = 0; f < nf; ++f)
        {
            const auto& fr = t.frames[f];
            const bool isSib = f < sib.sibilant.size() && sib.sibilant[f];
            pass[f] = ! fr.voiced && fr.voicedProb <= p.maxVoicedProb && ! isSib && fr.rmsDb >= floorDb + p.aboveFloorDb;
        }
        // voiced frame positions, for the gaps
        std::vector<int> voicedIdx;
        for (size_t f = 0; f < nf; ++f) if (t.frames[f].voiced) voicedIdx.push_back ((int) f);
        const int bridge = (int) std::lround (p.bridgeSeconds / hop);
        // spectrum helpers
        size_t N = 512; while ((double) N < 0.023 * sr) N *= 2;
        const size_t bins = N / 2 + 1;
        std::vector<double> win (N), x (N);
        for (size_t i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * (double) i / (double) N);
        std::vector<std::complex<double>> X (bins);
        const pocketfft::shape_t shape { N };
        const pocketfft::stride_t st { sizeof (double) }, sc { sizeof (std::complex<double>) };
        const double hzPerBin = sr / (double) N;
        for (int f = 0; f < (int) nf;)
        {
            if (! pass[(size_t) f]) { ++f; continue; }
            int last = f, g = f + 1;
            while (g < (int) nf)
            {
                if (pass[(size_t) g]) { last = g; ++g; continue; }
                if (g - last <= bridge) { ++g; continue; }
                break;
            }
            const double dur = (last - f + 1) * hop;
            if (dur >= p.minSeconds && dur <= p.maxSeconds)
            {
                Breath b;
                b.firstFrame = f; b.lastFrame = last;
                b.start = t.frames[(size_t) f].time - hop * 0.5; b.end = t.frames[(size_t) last].time + hop * 0.5;
                // averaged spectrum over the segment
                std::vector<double> pw (bins, 0.0); double e = 0; int cnt = 0;
                for (int q = f; q <= last; q += 2)
                {
                    const long c = (long) std::lround (t.frames[(size_t) q].time * sr), a = c - (long) N / 2;
                    for (size_t i = 0; i < N; ++i) { const long k = a + (long) i; const double v = k >= 0 && k < (long) s.samples.size() ? s.samples[(size_t) k] : 0.0; x[i] = v * win[i]; e += v * v; }
                    pocketfft::r2c (shape, st, sc, 0, pocketfft::FORWARD, x.data(), X.data(), 1.0);
                    for (size_t k = 1; k < bins; ++k) pw[k] += std::norm (X[k]);
                    ++cnt;
                }
                double lo = 0, hi = 0, wsum = 0, wc = 0, logm = 0, m = 0; int nb = 0;
                for (size_t k = 1; k < bins; ++k)
                {
                    const double hz = (double) k * hzPerBin;
                    if (hz < 80 || hz > 12000) continue;
                    if (hz < 2000) lo += pw[k]; else hi += pw[k];
                    wsum += pw[k]; wc += pw[k] * hz;
                    logm += std::log (pw[k] + 1e-20); m += pw[k]; ++nb;
                }
                const double loBw = 2000.0 - 80.0, hiBw = std::min (12000.0, sr * 0.45) - 2000.0;
                b.features.durationS = dur;
                b.levelDb = 10.0 * std::log10 (e / std::max (1.0, (double) cnt * (double) N) + 1e-20);
                double segLevel = 0; for (int q = f; q <= last; ++q) segLevel += t.frames[(size_t) q].rmsDb; segLevel /= (last - f + 1);
                b.features.levelAboveFloorDb = segLevel - floorDb;
                b.features.levelBelowVoiceDb = voiceDb - segLevel;
                b.features.highLowRatioDb = 10.0 * std::log10 ((hi / hiBw + 1e-20) / (lo / loBw + 1e-20));
                b.features.centroidHz = wsum > 0 ? wc / wsum : 0.0;
                b.features.flatness = nb > 0 && m > 0 ? std::exp (logm / nb) / (m / nb) : 0.0;
                auto nextV = std::upper_bound (voicedIdx.begin(), voicedIdx.end(), last);
                auto prevV = std::lower_bound (voicedIdx.begin(), voicedIdx.end(), f);
                b.features.gapToNextVoiceS = nextV != voicedIdx.end() ? (*nextV - last) * hop : 10.0;
                b.features.gapFromLastVoiceS = prevV != voicedIdx.begin() ? (f - *(prevV - 1)) * hop : 10.0;
                b.score = model != nullptr ? model->score (b.features) : breathRuleScore (b.features);
                out.push_back (b);
            }
            f = last + 1;
        }
        return out;
    }

    std::vector<Breath> detectBreaths (const Signal& s, const F0Track& t, const SibilantTrack& sib, const BreathParams& p, const BreathModel* model)
    {
        auto c = findBreathCandidates (s, t, sib, p, model);
        c.erase (std::remove_if (c.begin(), c.end(), [&p] (const Breath& b)
        {
            return b.score < p.minScore || b.features.durationS < p.minBreathSeconds || b.features.levelBelowVoiceDb < p.minBelowVoiceDb;
        }), c.end());
        return c;
    }
}
