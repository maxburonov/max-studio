#pragma once
// Max Studio chord recognition (plain C++, no JUCE: tested on its own by tests/chord_eval.cpp).
//
//  1. spectrum (about 0.37 s window, 46 ms hop) up to 2.2 kHz
//  2. harmonic / percussive separation (median filters): drums are taken out of the harmony
//  3. tuning: the song's offset from A = 440 Hz, from the spectral peaks
//  4. per pitch energy (log), split into a treble chroma (C3..C6) and a bass chroma (E1..G3)
//  5. per half beat (the project's beats), so chords change exactly where the music does
//  6. chord templates (maj, m, 7, maj7, m7, dim, sus2, sus4) + the bass note, the key as a mild prior
//  7. Viterbi over the whole song: no flicker, changes preferred on beats
//  8. slash chords (C/E) from the bass, a confidence per chord
#include <vector>
#include <array>
#include <string>
#include <cmath>
#include <complex>
#include <algorithm>
#include <numeric>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cctype>

namespace ChordAI
{
    //==============================================================================
    struct Chord { double startBeat = 0, lengthBeats = 0; std::string name; int root = -1, quality = -1, bass = -1; float confidence = 0; };
    struct Analysis { std::vector<Chord> chords; int keyRoot = -1; bool keyMinor = false; double tuningCents = 0; };

    inline const char* const pcNames[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    struct Quality { const char* suffix; std::vector<int> iv; float prior; };
    inline const std::vector<Quality>& qualities()
    {
        static const std::vector<Quality> q {
            { "",     { 0, 4, 7 },     0.000f },
            { "m",    { 0, 3, 7 },     0.000f },
            { "7",    { 0, 4, 7, 10 }, -0.060f },
            { "maj7", { 0, 4, 7, 11 }, -0.060f },
            { "m7",   { 0, 3, 7, 10 }, -0.060f },
            { "dim",  { 0, 3, 6 },     -0.050f },
            { "sus4", { 0, 5, 7 },     -0.10f },
            { "sus2", { 0, 2, 7 },     -0.10f } };
        return q;
    }
    // (2026-12-26, midi-21) every chord that can be typed and played: the eight the detector knows, then the others. The detector
    // keeps to its eight (qualities), so what it finds does not change
    inline const std::vector<Quality>& allQualities()
    {
        static const std::vector<Quality> q = []
        {
            auto v = qualities();
            for (auto& x : std::vector<Quality> { { "aug", { 0, 4, 8 }, 0 }, { "dim7", { 0, 3, 6, 9 }, 0 }, { "m7b5", { 0, 3, 6, 10 }, 0 }, { "6", { 0, 4, 7, 9 }, 0 }, { "m6", { 0, 3, 7, 9 }, 0 },
                                                  { "add9", { 0, 4, 7, 14 }, 0 }, { "9", { 0, 4, 7, 10, 14 }, 0 }, { "m9", { 0, 3, 7, 10, 14 }, 0 }, { "7sus4", { 0, 5, 7, 10 }, 0 }, { "5", { 0, 7 }, 0 } }) v.push_back (x);
            return v;
        }();
        return q;
    }

    inline std::string chordName (int root, int quality, int bass = -1)
    {
        if (root < 0) return "N";
        std::string s = std::string (pcNames[root]) + allQualities()[(size_t) quality].suffix;
        if (bass >= 0 && bass != root) s += std::string ("/") + pcNames[bass];
        return s;
    }

    // (2026-12-26, ideas-B 8) the standard name of a chord that was typed, its sharps and flats as they were written (G#m became Abm)
    inline std::string chordNameAs (const std::string& typed, int root, int quality, int bass)
    {
        const auto note = [] (const std::string& s) { std::string n (1, (char) std::toupper ((unsigned char) s[0])); if (s.size() > 1 && (s[1] == '#' || s[1] == 'b')) n += s[1]; return n; };
        if (root < 0 || typed.empty()) return chordName (root, quality, bass);
        std::string s = note (typed) + allQualities()[(size_t) quality].suffix;
        if (const auto sl = typed.find ('/'); bass >= 0 && bass != root && sl != std::string::npos && sl + 1 < typed.size()) s += "/" + note (typed.substr (sl + 1));
        return s;
    }

    // "C#m7/G#" -> root 1, quality m7, bass 8. false if the name is not a chord. Also reads "Db", "Cmin", "C7sus4"
    // style spellings close enough ("min" = m, "M7" = maj7, "°" no). known: false when the ending or the bass is not a chord's
    // (the triad is given then; the window where a chord is typed says so instead of writing another chord)
    inline bool parseChord (const std::string& nameIn, int& root, int& quality, int& bass, bool* known = nullptr)
    {
        if (known != nullptr) *known = true;
        auto pcOf = [] (const std::string& s, size_t& len) -> int
        {
            static const char* letters = "C D EF G A B";
            if (s.empty()) return -1;
            const char* p = nullptr;
            for (int i = 0; i < 12; ++i) if (letters[i] == (char) std::toupper ((unsigned char) s[0]) && letters[i] != ' ') p = letters + i;
            if (p == nullptr) return -1;
            int pc = (int) (p - letters); len = 1;
            if (s.size() > 1 && (s[1] == '#')) { ++pc; len = 2; }
            else if (s.size() > 1 && s[1] == 'b') { --pc; len = 2; }
            return (pc + 12) % 12;
        };
        std::string name = nameIn;
        bass = -1;
        if (auto sl = name.find ('/'); sl != std::string::npos)
        {
            size_t l = 0;
            bass = pcOf (name.substr (sl + 1), l);
            if (known != nullptr && (bass < 0 || l != name.size() - sl - 1)) *known = false;
            name = name.substr (0, sl);
        }
        size_t rl = 0;
        root = pcOf (name, rl);
        if (root < 0) return false;
        std::string q = name.substr (rl);
        if (q == "min" || q == "-") q = "m";
        if (q == "M7" || q == "Maj7" || q == "maj") q = q == "maj" ? "" : "maj7";
        if (q == "min7" || q == "-7") q = "m7";
        if (q == "M" || q == "maj") q = "";
        if (q == "sus") q = "sus4";
        if (q == "+") q = "aug";
        if (q == "min6" || q == "-6") q = "m6";
        if (q == "min9" || q == "-9") q = "m9";
        if (q == "min7b5" || q == "-7b5") q = "m7b5";
        quality = -1;
        for (size_t i = 0; i < allQualities().size(); ++i) if (q == allQualities()[i].suffix) quality = (int) i;
        if (quality < 0 && known != nullptr) *known = false;
        if (quality < 0)   // unknown extension (11, 13 ...): keep the triad underneath
            quality = (q.size() > 0 && q[0] == 'm' && q.rfind ("maj", 0) != 0) ? 1 : 0;
        if (bass == root) bass = -1;
        return true;
    }

    //==============================================================================
    // a plain radix-2 FFT (magnitudes)
    inline void fftMagnitudes (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const float ang = -2.0f * 3.14159265358979f / (float) len;
            const std::complex<float> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v; a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }

    //==============================================================================
    class Analyser
    {
    public:
        // beatTimes: the time (s) of every beat from the song's start to its end (from the tempo map)
        explicit Analyser (std::vector<double> beatTimes, int beatsPerBar = 4) : beats (std::move (beatTimes)), bpb (beatsPerBar)
        {
            const size_t slots = beats.size() > 1 ? (beats.size() - 1) * 2 : 0;
            treble.assign (slots, {}); bass.assign (slots, {}); energy.assign (slots, 0.0f); weight.assign (slots, 0.0f);
            frameTr.assign (slots, {});
        }

        // audio placed at startTime (s) in the song; mono
        void add (const float* x, size_t n, double sampleRate, double startTime)
        {
            if (n == 0 || beats.size() < 2) return;
            size_t N = 1; while ((double) N < sampleRate * 0.37) N <<= 1;
            const size_t hop = N / 8;
            if (n < N) return;
            const double binHz = sampleRate / (double) N;
            const size_t maxBin = std::min (N / 2, (size_t) (2200.0 / binHz) + 2);
            const size_t frames = (n - N) / hop + 1;

            // 1) magnitude spectra
            std::vector<float> win (N);
            for (size_t i = 0; i < N; ++i) win[i] = 0.5f - 0.5f * std::cos (6.2831853f * (float) i / (float) (N - 1));
            std::vector<float> mag (frames * maxBin);
            std::vector<std::complex<float>> buf (N);
            for (size_t f = 0; f < frames; ++f)
            {
                const float* s = x + f * hop;
                for (size_t i = 0; i < N; ++i) buf[i] = { s[i] * win[i], 0.0f };
                fftMagnitudes (buf);
                for (size_t k = 0; k < maxBin; ++k) mag[f * maxBin + k] = std::abs (buf[k]);
            }

            // 2) harmonic part (median across time vs across frequency)
            std::vector<float> harm (mag.size());
            {
                const int ht = 8, hf = 8;
                std::vector<float> tmp; tmp.reserve (32);
                std::vector<float> H (mag.size()), P (mag.size());
                for (size_t f = 0; f < frames; ++f)
                    for (size_t k = 0; k < maxBin; ++k)
                    {
                        tmp.clear();
                        for (int d = -ht; d <= ht; ++d) { auto ff = (long) f + d; if (ff >= 0 && ff < (long) frames) tmp.push_back (mag[(size_t) ff * maxBin + k]); }
                        std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
                        H[f * maxBin + k] = tmp[tmp.size() / 2];
                        tmp.clear();
                        for (int d = -hf; d <= hf; ++d) { auto kk = (long) k + d; if (kk >= 0 && kk < (long) maxBin) tmp.push_back (mag[f * maxBin + (size_t) kk]); }
                        std::nth_element (tmp.begin(), tmp.begin() + (long) tmp.size() / 2, tmp.end());
                        P[f * maxBin + k] = tmp[tmp.size() / 2];
                    }
                for (size_t i = 0; i < mag.size(); ++i)
                {
                    auto h2 = H[i] * H[i], p2 = P[i] * P[i];
                    harm[i] = mag[i] * (h2 / (h2 + p2 + 1.0e-12f));
                }
            }

            // 3) tuning (cents off A440) from the peaks, kept across clips
            for (size_t f = 0; f < frames; f += 2)
                for (size_t k = 2; k + 1 < maxBin; ++k)
                {
                    auto a = harm[f * maxBin + k - 1], b = harm[f * maxBin + k], c = harm[f * maxBin + k + 1];
                    if (b <= a || b <= c || b < 1.0e-3f) continue;
                    auto d = 0.5 * (a - c) / (a - 2 * b + c);
                    auto hz = ((double) k + d) * binHz;
                    if (hz < 80.0 || hz > 2000.0) continue;
                    auto midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
                    auto off = (midi - std::round (midi)) * 2.0 * 3.14159265358979;
                    tuneRe += b * std::cos (off); tuneIm += b * std::sin (off);
                }

            // 4) frames -> pitch energies -> slots (half beats); the tuning is applied when the song is decoded,
            //    so pitch energies are kept per frame at 1/3 semitone and folded later
            const double tune = tuningCents() / 100.0;
            for (size_t f = 0; f < frames; ++f)
            {
                const double t = startTime + ((double) f * hop + N * 0.5) / sampleRate;
                auto slot = slotAt (t);
                if (slot < 0) continue;
                std::array<float, 12> tr {}, bs {};
                float e = 0;
                // linear energy per pitch, then the overtones of lower notes are taken off (a B3's 3rd harmonic is an
                // F#5 that is not played: it would turn G into Gmaj7)
                float lin[100] = {};
                for (int p = 28; p <= 96; ++p)
                {
                    const double hz = 440.0 * std::pow (2.0, (p - 69 + tune) / 12.0);
                    const double kc = hz / binHz;
                    const double halfW = std::max (1.0, kc * (std::pow (2.0, 1.0 / 24.0) - 1.0));
                    float v = 0;
                    for (long k = (long) std::floor (kc - halfW); k <= (long) std::ceil (kc + halfW); ++k)
                    {
                        if (k < 1 || k >= (long) maxBin) continue;
                        auto w = 1.0 - std::abs ((double) k - kc) / (halfW + 1.0);
                        if (w > 0) v = std::max (v, (float) (harm[f * maxBin + (size_t) k] * w));
                    }
                    lin[p] = v;
                }
                static const int hs[] = { 12, 19, 24, 28, 31, 34, 36 };
                for (int p = 28; p <= 84; ++p)
                    for (int h = 0; h < 7; ++h)
                        if (p + hs[h] <= 96) lin[p + hs[h]] = std::max (0.0f, lin[p + hs[h]] - 0.85f * lin[p] / (float) (h + 2));
                // log energy relative to the frame's loudest pitch: the same song gives the same chroma at any level,
                // and what is left of an overtone stays small next to the notes really played
                float linMax = 1.0e-9f;
                for (int p = 28; p <= 84; ++p) linMax = std::max (linMax, lin[p]);
                for (int p = 28; p <= 84; ++p)
                {
                    auto v = std::log1p (lin[p] / linMax * 20.0f);
                    if (p >= 48) tr[(size_t) (p % 12)] += v;
                    if (p <= 55) bs[(size_t) (p % 12)] = std::max (bs[(size_t) (p % 12)], lin[p] * (p <= 47 ? 1.0f : 0.5f));
                    e += lin[p];   // loudness (for silence), before the normalising
                }
                // the bass: which pitch class stands out in the low register (its floor taken off)
                {
                    auto sorted = bs; std::sort (sorted.begin(), sorted.end());
                    const float floorV = sorted[6], top = sorted[11];
                    for (auto& v : bs) v = top > floorV ? std::max (0.0f, v - floorV) / (top - floorV) : 0.0f;
                }
                for (int i = 0; i < 12; ++i) { treble[(size_t) slot][(size_t) i] += tr[(size_t) i]; bass[(size_t) slot][(size_t) i] += bs[(size_t) i]; }
                frameTr[(size_t) slot].push_back (tr);
                energy[(size_t) slot] += e;
                weight[(size_t) slot] += 1.0f;
            }
        }

        int forceKeyRoot = -1; bool forceKeyMinor = false;   // set to use a known key instead of the one found here

        double tuningCents() const
        {
            if (tuneRe == 0 && tuneIm == 0) return 0;
            return std::atan2 (tuneIm, tuneRe) / (2.0 * 3.14159265358979) * 100.0;
        }

        Analysis finish()
        {
            Analysis out;
            out.tuningCents = tuningCents();
            const size_t S = treble.size();
            if (S == 0) return out;

            // key (Krumhansl-Kessler profiles on the whole song)
            std::array<double, 12> total {};
            for (size_t s = 0; s < S; ++s) for (int i = 0; i < 12; ++i) total[(size_t) i] += treble[s][(size_t) i] + 0.5 * bass[s][(size_t) i];
            const double majP[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
            const double minP[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
            double bestK = -1e9;
            for (int r = 0; r < 12; ++r)
                for (int m = 0; m < 2; ++m)
                {
                    double c = corr (total, m ? minP : majP, r);
                    if (c > bestK) { bestK = c; out.keyRoot = r; out.keyMinor = m == 1; }
                }
            if (forceKeyRoot >= 0) { out.keyRoot = forceKeyRoot; out.keyMinor = forceKeyMinor; }   // e.g. the key heard on the full mix
            std::array<bool, 12> diatonic {};
            {
                const int majS[7] = { 0, 2, 4, 5, 7, 9, 11 }, minS[7] = { 0, 2, 3, 5, 7, 8, 10 };
                for (int i = 0; i < 7; ++i) diatonic[(size_t) ((out.keyRoot + (out.keyMinor ? minS[i] : majS[i])) % 12)] = true;
                if (out.keyMinor) diatonic[(size_t) ((out.keyRoot + 11) % 12)] = true;    // minor keys raise the 7th (B major in E minor)
            }

            // the steady part of the harmony: per beat (2 slots) and pitch class, a low percentile over the frames —
            // a chord note sounds the whole beat, a melody note only a part of it; blended with the plain sum
            constexpr float steadyMix = 0.7f, steadyPercentile = 0.3f;   // tuned on 3 songs vs Logic
            for (size_t s0 = 0; s0 < S; s0 += 2)
                {
                    std::vector<float> vals;
                    std::array<float, 12> steady {};
                    size_t n = 0;
                    for (size_t s = s0; s < std::min (S, s0 + 2); ++s) n += frameTr[s].size();
                    if (n < 3) continue;
                    for (int i = 0; i < 12; ++i)
                    {
                        vals.clear();
                        for (size_t s = s0; s < std::min (S, s0 + 2); ++s) for (auto& f : frameTr[s]) vals.push_back (f[(size_t) i]);
                        auto k = (size_t) (vals.size() * steadyPercentile);
                        std::nth_element (vals.begin(), vals.begin() + (long) k, vals.end());
                        steady[(size_t) i] = vals[k];
                    }
                    for (size_t s = s0; s < std::min (S, s0 + 2); ++s)
                    {
                        auto w = std::max (1.0f, weight[s]);
                        for (int i = 0; i < 12; ++i) treble[s][(size_t) i] = (1.0f - steadyMix) * treble[s][(size_t) i] + steadyMix * steady[(size_t) i] * w;
                    }
                }

            // emissions
            const auto& Q = qualities();
            const int nStates = 12 * (int) Q.size() + 1;           // + "no chord"
            const int NC = nStates - 1;
            float maxE = 0;
            for (size_t s = 0; s < S; ++s) if (weight[s] > 0) maxE = std::max (maxE, energy[s] / weight[s]);
            std::vector<std::vector<float>> em (S, std::vector<float> ((size_t) nStates, 0.0f));
            for (size_t s = 0; s < S; ++s)
            {
                auto tr = treble[s]; auto bs = bass[s];
                float trMax = *std::max_element (tr.begin(), tr.end()), bsSum = std::accumulate (bs.begin(), bs.end(), 0.0f);
                // no chord: real silence (far below the loudest part), or only noise (every pitch class about equal)
                const float trMean0 = std::accumulate (tr.begin(), tr.end(), 0.0f) / 12.0f;
                const bool silent = weight[s] <= 0 || energy[s] / weight[s] < maxE * 0.002f || trMax <= 0
                                 || (trMax < 1.6f * trMean0 && energy[s] / weight[s] < maxE * 0.08f);
                // whiten: subtract a share of the mean (a pitch-class floor), unit length
                float mean = std::accumulate (tr.begin(), tr.end(), 0.0f) / 12.0f;
                for (auto& v : tr) v = std::max (0.0f, v - 0.6f * mean);
                float norm = 0; for (auto v : tr) norm += v * v; norm = std::sqrt (norm) + 1e-9f;
                for (auto& v : tr) v /= norm;
                for (int r = 0; r < 12; ++r)
                    for (size_t q = 0; q < Q.size(); ++q)
                    {
                        float dot = 0, tn = 0;
                        for (auto iv : Q[q].iv) { dot += tr[(size_t) ((r + iv) % 12)]; tn += 1.0f; }
                        // notes that should not be there count against it
                        float outside = 0;
                        for (int i = 0; i < 12; ++i)
                            if (std::find (Q[q].iv.begin(), Q[q].iv.end(), ((i - r) % 12 + 12) % 12) == Q[q].iv.end()) outside += tr[(size_t) i];
                        float sc = dot / std::sqrt (tn) - 0.22f * outside;
                        float bassRoot = bsSum > 0 ? bs[(size_t) r] / bsSum : 0.0f;
                        float bassTone = 0;
                        if (bsSum > 0) for (auto iv : Q[q].iv) bassTone = std::max (bassTone, bs[(size_t) ((r + iv) % 12)] / bsSum);
                        sc += 0.65f * bassRoot + 0.06f * bassTone + Q[q].prior;
                        // the key: a chord whose notes all belong to it is more likely (it decides F#m vs F# when a
                        // power chord leaves the third out); every note outside the key costs a little
                        { int outKey = 0; for (auto iv : Q[q].iv) if (! diatonic[(size_t) ((r + iv) % 12)]) ++outKey;
                          sc += outKey == 0 ? 0.03f : -0.03f * (float) outKey;
                          // in a minor key the chord on the 5th is usually major (V, V7): B, not Bm, in E minor
                          if (out.keyMinor && r == (out.keyRoot + 7) % 12 && (q == 0 || q == 2)) sc += 0.05f; }
                        em[s][(size_t) (r * (int) Q.size() + (int) q)] = silent ? -1.0f : sc;
                    }
                em[s][(size_t) NC] = silent ? 1.0f : 0.25f;
            }

            // Viterbi over half beats: staying is free, a change costs; a change off the beat costs more
            const float beta = 12.0f, change = 5.0f, offBeat = 2.5f, barBonus = 1.0f;
            std::vector<std::vector<int>> back (S, std::vector<int> ((size_t) nStates, 0));
            std::vector<float> score ((size_t) nStates), next ((size_t) nStates);
            for (int k = 0; k < nStates; ++k) score[(size_t) k] = beta * em[0][(size_t) k];
            for (size_t s = 1; s < S; ++s)
            {
                const bool onBeat = s % 2 == 0, onBar = s % (size_t) (2 * bpb) == 0;
                const float cost = change + (onBeat ? 0.0f : offBeat) - (onBar ? barBonus : 0.0f);
                int bestPrev = (int) (std::max_element (score.begin(), score.end()) - score.begin());
                for (int k = 0; k < nStates; ++k)
                {
                    float stay = score[(size_t) k], jump = score[(size_t) bestPrev] - cost;
                    if (stay >= jump) { next[(size_t) k] = stay; back[s][(size_t) k] = k; }
                    else { next[(size_t) k] = jump; back[s][(size_t) k] = bestPrev; }
                    next[(size_t) k] += beta * em[s][(size_t) k];
                }
                std::swap (score, next);
            }
            std::vector<int> path (S);
            path[S - 1] = (int) (std::max_element (score.begin(), score.end()) - score.begin());
            for (size_t s = S - 1; s > 0; --s) path[s - 1] = back[s][(size_t) path[s]];

            // segments; inside each, the bass note beat by beat: where it leaves the root it becomes a slash chord
            // (C | C/E, Am | Am/G); and a confidence per chord
            auto bassAt = [&] (size_t k0, size_t k1) -> int
            {
                std::array<float, 12> b {};
                for (size_t k = k0; k < k1; ++k) for (int i = 0; i < 12; ++i) b[(size_t) i] += bass[k][(size_t) i];
                float t = std::accumulate (b.begin(), b.end(), 0.0f);
                int m = (int) (std::max_element (b.begin(), b.end()) - b.begin());
                return t > 0 && b[(size_t) m] / t > 0.38f ? m : -1;
            };
            size_t a = 0;
            for (size_t s = 1; s <= S; ++s)
            {
                if (s < S && path[s] == path[a]) continue;
                const int st = path[a];
                if (st != NC)
                {
                    const int root = st / (int) Q.size(), qual = st % (int) Q.size();
                    // per beat (2 slots) bass
                    std::vector<int> perBeat;
                    for (size_t k = a; k < s; k += 2) perBeat.push_back (bassAt (k, std::min (s, k + 2)));
                    // smooth: a single different beat between two equal ones follows them
                    for (size_t k = 1; k + 1 < perBeat.size(); ++k) if (perBeat[k - 1] == perBeat[k + 1]) perBeat[k] = perBeat[k - 1];
                    size_t g = 0;
                    for (size_t k = 1; k <= perBeat.size(); ++k)
                    {
                        auto key = [&] (size_t i) { return perBeat[i] < 0 || perBeat[i] == root ? -1 : perBeat[i]; };
                        if (k < perBeat.size() && key (k) == key (g)) continue;
                        Chord c;
                        c.root = root; c.quality = qual; c.bass = key (g);
                        auto k0 = a + g * 2, k1 = std::min (s, a + k * 2);
                        c.startBeat = k0 * 0.5; c.lengthBeats = (k1 - k0) * 0.5;
                        float conf = 0;
                        for (size_t q = k0; q < k1; ++q)
                        {
                            auto& row = em[q];
                            float second = -1e9f;
                            for (int j2 = 0; j2 < NC; ++j2)
                                if (j2 != st && j2 / (int) Q.size() != root) second = std::max (second, row[(size_t) j2]);
                            conf += std::clamp ((row[(size_t) st] - second) * 4.0f + 0.5f, 0.0f, 1.0f);
                        }
                        c.confidence = conf / (float) std::max<size_t> (1, k1 - k0);
                        c.name = chordName (c.root, c.quality, c.bass);
                        if (! out.chords.empty() && out.chords.back().name == c.name
                            && std::abs (out.chords.back().startBeat + out.chords.back().lengthBeats - c.startBeat) < 1e-6)
                            out.chords.back().lengthBeats += c.lengthBeats;
                        else out.chords.push_back (c);
                        g = k;
                    }
                }
                a = s;
            }
            return out;
        }

    private:
        std::vector<double> beats;
        int bpb;
        std::vector<std::array<float, 12>> treble, bass;
        std::vector<std::vector<std::array<float, 12>>> frameTr;   // every frame's treble chroma, per slot (for the steady part)
        std::vector<float> energy, weight;
        double tuneRe = 0, tuneIm = 0;

        long slotAt (double t) const
        {
            if (t < beats.front() || t >= beats.back()) return -1;
            auto it = std::upper_bound (beats.begin(), beats.end(), t);
            auto b = (size_t) (it - beats.begin()) - 1;
            auto frac = (t - beats[b]) / (beats[b + 1] - beats[b]);
            return (long) (b * 2 + (frac >= 0.5 ? 1 : 0));
        }

        static double corr (const std::array<double, 12>& x, const double* prof, int root)
        {
            double mx = 0, mp = 0;
            for (int i = 0; i < 12; ++i) { mx += x[(size_t) i]; mp += prof[i]; }
            mx /= 12; mp /= 12;
            double num = 0, dx = 0, dp = 0;
            for (int i = 0; i < 12; ++i)
            {
                double a = x[(size_t) ((i + root) % 12)] - mx, b = prof[i] - mp;
                num += a * b; dx += a * a; dp += b * b;
            }
            return num / std::sqrt (dx * dp + 1e-12);
        }
    };
}
