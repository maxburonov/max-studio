// Max Breath (real-time breath levelling): a synthetic vocal (sung tone, breaths, a too-short breath, an "s") through
// the plug-in core in 512-sample blocks; the output is lined up by the reported latency and compared region by region.
#include "maxdsp/BreathControl.h"
#include <catch_amalgamated.hpp>
#include <cmath>
#include <random>
#include <string>
#include <vector>

using maxdsp::BreathControl;

namespace
{
    constexpr double sr = 44100.0, pi = 3.14159265358979323846;
    struct Part { const char* what; double seconds; };

    struct Song { std::vector<float> x; std::vector<std::pair<size_t, size_t>> voice, breath, shortBreath, ess; };

    double rms (const std::vector<float>& v, size_t a, size_t b)
    {
        double p = 0; for (size_t i = a; i < b; ++i) p += (double) v[i] * v[i];
        return std::sqrt (p / (double) (b - a));
    }

    void setRms (std::vector<float>& v, size_t a, size_t b, double db)
    {
        const double k = std::pow (10.0, db / 20.0) / std::max (1e-12, rms (v, a, b));
        for (size_t i = a; i < b; ++i) v[i] = (float) (v[i] * k);
    }

    Song makeSong (double breathDb)
    {
        std::mt19937 rng (7); std::normal_distribution<double> n (0.0, 1.0);
        const Part parts[] = { {"room",0.8},{"v",1.5},{"b",0.4},{"v",1.0},{"room",0.6},{"short",0.08},{"v",1.0},{"s",0.2},{"v",1.0},{"b",0.3},{"v",0.8} };
        Song s; double phase = 0, lp = 0, hp1 = 0, hp2 = 0, t = 0;
        for (auto& p : parts)
        {
            const size_t a = s.x.size(), len = (size_t) (p.seconds * sr);
            for (size_t i = 0; i < len; ++i, t += 1.0 / sr)
            {
                double y = 0;
                const std::string w = p.what;
                if (w == "v")
                {
                    const double f0 = 220.0 * std::pow (2.0, 0.3 / 12.0 * std::sin (2 * pi * 5.5 * t));
                    phase += 2 * pi * f0 / sr;
                    for (int h = 1; h <= 20; ++h) y += std::sin (h * phase) / h;
                }
                else if (w == "s") { const double z = n (rng); y = z - 2 * hp1 + hp2; hp2 = hp1; hp1 = z; }   // bright
                else { lp += 0.25 * (n (rng) - lp); y = lp; }                                                // breathy, dull
                s.x.push_back ((float) y);
            }
            const size_t b = s.x.size();
            const std::string w = p.what;
            if (w == "room") { std::fill (s.x.begin() + (long) a, s.x.end(), 0.0f); continue; }
            setRms (s.x, a, b, w == "v" ? -12.0 : w == "s" ? -32.0 : breathDb);
            (w == "v" ? s.voice : w == "b" ? s.breath : w == "short" ? s.shortBreath : s.ess).push_back ({ a, b });
        }
        for (auto& v : s.x) v += (float) (n (rng) * std::pow (10.0, -66.0 / 20.0));       // the room
        return s;
    }

    float lastAvgCut = 0; bool lastLearned = false; int lastMaskEntries = 0;
    std::vector<float> run (const std::vector<float>& in, const BreathControl::Settings& st, int& latency, int& found)
    {
        BreathControl bc; bc.prepare (sr, 512); bc.set (st);
        latency = bc.latencySamples();
        std::vector<float> l = in, r = in;
        l.resize (in.size() + (size_t) latency, 0.0f); r.resize (l.size(), 0.0f);       // the tail the latency holds back
        for (size_t i = 0; i < l.size(); i += 512)
        {
            const int n = (int) std::min<size_t> (512, l.size() - i);
            float* ch[2] = { l.data() + i, r.data() + i };
            bc.process (ch, 2, n);
        }
        found = bc.breathsFound.load();
        lastAvgCut = bc.avgCutDb.load(); lastLearned = bc.learned.load();
        lastMaskEntries = 0; for (int i = 0; i < BreathControl::historySize; ++i) if (bc.historyMask[i].load() > 0.5f) ++lastMaskEntries;
        std::vector<float> out (in.size(), 0.0f);
        for (size_t i = 0; i < in.size(); ++i) out[i] = l[i + (size_t) latency];
        return out;
    }

    double diffDb (const std::vector<float>& in, const std::vector<float>& out, std::pair<size_t, size_t> r, size_t trim)
    {
        const size_t a = r.first + trim, b = r.second - trim;
        return 20.0 * std::log10 (rms (out, a, b) / rms (in, a, b));
    }
}

TEST_CASE ("Max Breath: breaths go to the set level under the voice, nothing else changes", "[breathcontrol]")
{
    auto song = makeSong (-30.0);                                 // breaths 18 dB under the voice
    BreathControl::Settings st; st.underDb = 30.0; st.reduceDb = 6.0;   // -> about 12 dB down (to 30 under)
    int lat = 0, found = 0;
    auto out = run (song.x, st, lat, found);
    CHECK (lat == (int) std::lround (0.2 * sr));
    CHECK (found == 2);
    // the window's numbers: the mean deepest cut of the breaths heard, the voice learnt, the breaths on the map
    INFO ("avg cut " << lastAvgCut << ", map entries " << lastMaskEntries);
    CHECK (lastLearned);
    CHECK (lastAvgCut < -10.0f); CHECK (lastAvgCut > -15.0f);
    CHECK (lastMaskEntries > 55); CHECK (lastMaskEntries < 80);              // 0.4 s + 0.3 s of breath = 70 entries of 10 ms
    const size_t edge = (size_t) (0.07 * sr);   // (the last window before the next word is given back)
    for (auto& b : song.breath)
    {
        const double d = diffDb (song.x, out, b, edge);
        INFO ("breath " << d << " dB");
        CHECK (d < -9.0); CHECK (d > -15.0);
    }
    for (size_t k = 1; k < song.voice.size(); ++k)               // the first one: the voice level is still unknown
    {
        const double d = diffDb (song.x, out, song.voice[k], (size_t) (0.01 * sr));
        INFO ("voice " << k << ": " << d << " dB");
        CHECK (std::abs (d) < 0.05);
    }
    for (auto& r : song.shortBreath) { const double d = diffDb (song.x, out, r, 0); INFO ("short " << d); CHECK (std::abs (d) < 0.5); }
    for (auto& r : song.ess) { const double d = diffDb (song.x, out, r, 0); INFO ("s " << d); CHECK (std::abs (d) < 0.5); }
}

TEST_CASE ("Max Breath: Reduce takes every breath down, Under the voice takes a loud one further; Listen hears only breaths", "[breathcontrol]")
{
    auto song = makeSong (-30.0);
    const size_t edge = (size_t) (0.07 * sr);   // (the last window before the next word is given back)
    int lat = 0, found = 0;
    BreathControl::Settings st; st.underDb = 15.0; st.reduceDb = 0.0;   // already 18 under, nothing asked -> 0 dB
    auto out = run (song.x, st, lat, found);
    for (auto& b : song.breath) CHECK (std::abs (diffDb (song.x, out, b, edge)) < 0.3);

    st.underDb = 15.0; st.reduceDb = 6.0;                       // already under: Reduce still takes it 6 down
    out = run (song.x, st, lat, found);
    for (auto& b : song.breath) { const double d = diffDb (song.x, out, b, edge); INFO (d); CHECK (d > -6.5); CHECK (d < -5.5); }

    st.underDb = 40.0; st.reduceDb = 6.0;                       // a loud one: to 40 under = 22 down
    out = run (song.x, st, lat, found);
    for (auto& b : song.breath) { const double d = diffDb (song.x, out, b, edge); INFO (d); CHECK (d > -23.5); CHECK (d < -20.5); }

    st = {}; st.listen = true;
    out = run (song.x, st, lat, found);
    for (auto& b : song.breath) CHECK (std::abs (diffDb (song.x, out, b, edge)) < 0.3);
    for (size_t k = 1; k < song.voice.size(); ++k) CHECK (diffDb (song.x, out, song.voice[k], (size_t) (0.05 * sr)) < -40.0);
}

// 2026-11-08: the user's vocals - breaths 30-50 dB under the voice were left as they were (already under the
// target), and the breath before the first line was not touched (no voice learnt yet)
TEST_CASE ("Max Breath: a quiet breath still goes down by Reduce; so does the breath before the first line", "[breathcontrol]")
{
    auto song = makeSong (-50.0);                                 // breaths 38 dB under the voice
    const size_t edge = (size_t) (0.07 * sr);   // (the last window before the next word is given back)
    int lat = 0, found = 0;
    BreathControl::Settings st;                                    // defaults: 30 under, Reduce 12
    auto out = run (song.x, st, lat, found);
    CHECK (found == 2);
    for (auto& b : song.breath) { const double d = diffDb (song.x, out, b, edge); INFO (d); CHECK (d > -13.0); CHECK (d < -11.0); }
    for (auto& r : song.ess) { const double d = diffDb (song.x, out, r, 0); INFO ("s " << d); CHECK (std::abs (d) < 0.5); }
    for (size_t k = 1; k < song.voice.size(); ++k) CHECK (std::abs (diffDb (song.x, out, song.voice[k], (size_t) (0.01 * sr))) < 0.05);

    // a breath at the very start, before anything was sung
    std::vector<float> lead ((size_t) (0.5 * sr), 0.0f);
    std::mt19937 rng (3); std::normal_distribution<double> n (0.0, 1.0); double lp = 0;
    const size_t b0 = (size_t) (0.1 * sr), b1 = (size_t) (0.45 * sr);
    for (size_t i = b0; i < b1; ++i) { lp += 0.25 * (n (rng) - lp); lead[i] = (float) lp; }
    setRms (lead, b0, b1, -45.0);
    lead.insert (lead.end(), song.x.begin(), song.x.end());
    out = run (lead, st, lat, found);
    const double d = diffDb (lead, out, { b0, b1 }, edge);
    INFO ("first breath " << d);
    CHECK (d < -9.0);
}

// a consonant between words (unvoiced, loud: its burst near the singing) is not a breath
TEST_CASE ("Max Breath: a loud unvoiced consonant is left alone", "[breathcontrol]")
{
    auto song = makeSong (-30.0);
    // the second breath made a loud dull "h" (4 dB under the voice)
    auto r = song.breath[1];
    setRms (song.x, r.first, r.second, -16.0);
    int lat = 0, found = 0;
    BreathControl::Settings st;
    auto out = run (song.x, st, lat, found);
    const double d = diffDb (song.x, out, r, (size_t) (0.03 * sr));
    INFO ("consonant " << d);
    CHECK (std::abs (d) < 0.5);
}
