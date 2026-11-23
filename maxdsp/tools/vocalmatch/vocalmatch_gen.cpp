// Match to Reference: synthetic singer pairs with known answers, for training the note model and measuring.
//   vocalmatch_gen train <firstSeed> <count> <out.csv>   features + the true class of every analysed note
//   vocalmatch_gen eval  <firstSeed> <count> <out.json>  decisions, pitch before / after the render, alignment
//   vocalmatch_gen wav   <seed> <dir>                    reference.wav, vocal.wav, matched.wav (listening)
//
// A pair: a reference singer sings a melody in a key (its own tuning, A4 = 440 +-20 cents, light vibrato); the vocal
// is another voice (other formants, tilt, maybe an octave away) singing the same words, with looser timing and
// another tempo (+-10 %), and per note one of:
//   mistake   - the reference's note, sung 10..90 cents off (or in tune)           -> should go to the reference
//   on purpose- another note of the key held steadily, or a run of quick notes       -> should stay
//   harmony   - a whole phrase a third / fifth away in the key (+ small mistakes)   -> should go to the key's note
#include "maxdsp/vocal/HarmonicNet.h"
#include "maxdsp/vocal/Notes.h"
#include "maxdsp/vocal/PYin.h"
#include "maxdsp/vocal/Rebuild.h"
#include "maxdsp/vocal/Synth.h"
#include "maxdsp/vocal/Units.h"
#include "maxdsp/vocal/VocalMatch.h"
#include "maxdsp/vocal/MatchCheck.h"
#include <chrono>
#include "maxdsp/vocal/WavIO.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <random>
#include <string>

using namespace maxdsp::vocal;

namespace
{
    enum Truth { mistake = 0, onPurpose = 1, harmony = 2 };

    struct Pair
    {
        SynthScore ref, vocal;
        std::vector<int> truth;            // per vocal synth note
        std::vector<double> target;        // per vocal synth note: where its centre should end up (cents)
        std::vector<double> refStart;      // per vocal synth note: the reference note's start (alignment check)
        std::vector<double> refCentreTrue; // per vocal synth note: the reference note in the vocal's octave
    };

    Pair makePair (uint32_t seed)
    {
        std::mt19937 rng (seed * 7919u + 13u);
        auto U = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        auto N = [&] (double s) { return std::normal_distribution<double> (0.0, s) (rng); };
        auto I = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (rng); };
        Pair p;
        const int root = I (0, 11);
        const bool minor = U (0, 1) < 0.4;
        static const int majS[7] = { 0, 2, 4, 5, 7, 9, 11 }, minS[7] = { 0, 2, 3, 5, 7, 8, 10 };
        const int* steps = minor ? minS : majS;
        const double tuning = U (-20, 20);
        const bool refHigh = U (0, 1) < 0.5;
        const int rootMidi = (refHigh ? 57 : 45) + root - (root >= 6 ? 12 : 0);   // female root A3..G#4, male an octave lower
        auto degreeCents = [&] (int deg) {
            const int o = (int) std::floor (deg / 7.0), d = deg - o * 7;
            return (rootMidi + 12 * o + steps[d]) * 100.0 + tuning;
        };
        const double octave = U (0, 1) < 0.7 ? 0.0 : (refHigh ? -1200.0 : 1200.0);
        const double tempoDraw = U (0.9, 1.1);
        const double tempo = std::getenv ("VM_SAME_TEMPO") ? 1.0 : tempoDraw;     // a project: both on one timeline
        p.ref.sampleRate = p.vocal.sampleRate = 44100.0;
        p.ref.seed = seed; p.vocal.seed = seed + 99991u;
        p.ref.noiseDb = -62; p.vocal.noiseDb = U (-62, -50);
        p.ref.breathDb = -50; p.vocal.breathDb = -48;
        p.ref.formantShift = refHigh ? 1.12 : 0.95;
        p.vocal.formantShift = (refHigh ? 1.12 : 0.95) * (octave < 0 ? 0.88 : octave > 0 ? 1.12 : U (0.9, 1.1));
        p.ref.tilt = 0.9; p.vocal.tilt = U (0.7, 1.15);
        p.ref.name = "ref"; p.vocal.name = "vocal";

        double t = 0.4, tv = 0.4 * tempo + 0.05;
        int deg = I (2, 6);
        const int phrases = I (3, 4);
        static const double durs[] = { 0.2, 0.25, 0.35, 0.5, 0.5, 0.7, 1.0 };
        for (int ph = 0; ph < phrases; ++ph)
        {
            const int count = I (4, 7);
            const bool harmonyPhrase = U (0, 1) < 0.18;
            const int hOff = std::array<int, 4> { 2, -2, 4, 2 }[(size_t) I (0, 3)];
            for (int k = 0; k < count; ++k)
            {
                deg = std::clamp (deg + I (-2, 2), 0, 7);
                const double dur = durs[I (0, 6)];
                SynthNote r;
                r.start = t; r.duration = dur;
                r.cents = degreeCents (deg) + N (4);
                r.vowel = I (0, 4);
                r.vibratoDepth = dur >= 0.5 ? U (10, 40) : 0.0;
                r.vibratoRate = U (5.0, 6.5);
                r.glideIn = k > 0 ? U (0.0, 0.05) : 0.0;
                p.ref.notes.push_back (r);
                const double refC = r.cents + octave;

                const double vs = std::max (tv, (p.vocal.notes.empty() ? 0.0 : p.vocal.notes.back().start + p.vocal.notes.back().duration)) ;
                double vstart = std::max (vs, t * tempo + 0.05 + N (0.035));
                const double vdur = std::max (0.12, dur * tempo * U (0.9, 1.05));
                auto add = [&] (double start, double d, double cents, int truth, double target, double vib) {
                    if (d > 0.18 && U (0, 1) < 0.35)
                    {
                        SynthNote sc; sc.start = start; sc.duration = 0.04; sc.cents = cents - U (100, 300); sc.vowel = r.vowel;
                        p.vocal.notes.push_back (sc);
                        p.truth.push_back (truth); p.target.push_back (target); p.refStart.push_back (r.start + (start - vstart) / tempo); p.refCentreTrue.push_back (refC);
                        start += 0.04; d -= 0.04;
                    }
                    SynthNote v;
                    v.start = start; v.duration = d; v.cents = cents; v.vowel = r.vowel;
                    v.vibratoDepth = vib; v.vibratoRate = U (4.8, 6.8);
                    v.glideIn = (! p.vocal.notes.empty() && start - (p.vocal.notes.back().start + p.vocal.notes.back().duration) < 0.02) ? U (0.02, 0.07) : 0.0;
                    if (! p.vocal.notes.empty() && p.vocal.notes.back().duration == 0.04 && std::abs (p.vocal.notes.back().start + 0.04 - start) < 1e-9) v.glideIn = 0.035;
                    p.vocal.notes.push_back (v);
                    p.truth.push_back (truth); p.target.push_back (target); p.refStart.push_back (r.start + (start - vstart) / tempo); p.refCentreTrue.push_back (refC);
                };
                const double vib = vdur >= 0.4 ? U (0, 70) : 0.0;
                const double x = U (0, 1);
                if (harmonyPhrase)
                {
                    const double h = degreeCents (deg + hOff) + octave;
                    add (vstart, vdur, h + N (25), harmony, h, vib);
                }
                else if (x < 0.62)
                {
                    const double off = U (0, 1) < 0.15 ? N (4) : (U (0, 1) < 0.5 ? -1 : 1) * U (10, 90);
                    add (vstart, vdur, refC + off, mistake, refC, vib);
                }
                else if (x < 0.82)
                {
                    int dd = 0;
                    while (dd == 0) dd = I (-3, 3);
                    // a note of the key, or (30 %) a chromatic one - a blue note, a passing note: also on purpose
                    const double other = U (0, 1) < 0.3 ? degreeCents (deg) + octave + dd * 100.0 : degreeCents (deg + dd) + octave;
                    add (vstart, vdur, other + N (7), onPurpose, other + 0.0, vib * 0.5);
                    p.target.back() = p.vocal.notes.back().cents;    // kept as sung
                }
                else if (vdur >= 0.3)
                {
                    const int m = I (3, 5);
                    const double each = vdur / m;
                    static const int runShape[5] = { 1, 0, -1, 0, 1 };
                    for (int q = 0; q < m; ++q)
                    {
                        const int step = runShape[(q + (int) seed) % 5];
                        if (step == 0)
                        {
                            // a run's note on the reference's own note is that note: sung off, it is a mistake
                            add (vstart + q * each, each * 0.95, refC + N (25), mistake, refC, 0.0);
                            continue;
                        }
                        const double c = degreeCents (deg + step) + octave + N (6);
                        add (vstart + q * each, each * 0.95, c, onPurpose, c, 0.0);
                    }
                }
                else
                {
                    const double off = (U (0, 1) < 0.5 ? -1 : 1) * U (10, 70);
                    add (vstart, vdur, refC + off, mistake, refC, vib);
                }
                t += dur + (U (0, 1) < 0.6 ? 0.0 : U (0.02, 0.08));
                tv = vstart + vdur;
            }
            t += U (0.4, 0.8);
        }
        return p;
    }

    struct Labelled { int truth = -1, synth = -1; };

    // the synth note a detected note mostly covers
    Labelled label (const MatchNote& n, const GroundTruth& gt, const Pair& p)
    {
        std::map<int, int> votes;
        for (int k = n.note.firstFrame; k <= n.note.lastFrame; ++k)
            if (k < (int) gt.noteIndex.size() && gt.noteIndex[(size_t) k] >= 0) ++votes[gt.noteIndex[(size_t) k]];
        Labelled l;
        int best = 0;
        for (auto& [i, c] : votes) if (c > best) { best = c; l.synth = i; }
        if (l.synth >= 0 && best * 2 >= (n.note.lastFrame - n.note.firstFrame + 1)) l.truth = p.truth[(size_t) l.synth];
        else l.synth = -1;
        return l;
    }

    double noteCentreIn (const F0Track& t, const Note& n)
    {
        std::vector<double> v;
        const int len = n.lastFrame - n.firstFrame + 1;
        for (int k = n.firstFrame + len / 5; k <= n.lastFrame - len / 5 && k < (int) t.frames.size(); ++k)
            if (t.frames[(size_t) k].voiced) v.push_back (t.frames[(size_t) k].cents);
        if (v.empty()) return 0.0;
        std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
        return v[v.size() / 2];
    }
}

int main (int argc, char** argv)
{
    if (argc < 4) { std::fprintf (stderr, "usage: vocalmatch_gen train|eval <first> <count> <out> | wav <seed> <dir>\n"); return 1; }
    const std::string mode = argv[1];
    if (mode == "wav")
    {
        const auto p = makePair ((uint32_t) std::stoul (argv[2]));
        const std::string dir = argv[3];
        const auto r = synthesize (p.ref), v = synthesize (p.vocal);
        auto a = analyseMatch (v, r);
        MatchSettings s;
        decideMatch (a, s);
        writeWav (dir + "/reference.wav", r);
        writeWav (dir + "/vocal.wav", v);
        writeWav (dir + "/matched.wav", renderMatch (v, a, s));
        std::printf ("key %s, tuning %+.1f c, octave %+.0f, align cost %.3f\n", a.keyName().c_str(), a.tuningCents, a.octaveCents, a.alignCost);
        for (auto& n : a.notes)
            std::printf ("%6.2f-%6.2f  %-8s  user %8.1f ref %8.1f -> %8.1f  p=(%.2f %.2f %.2f)\n", n.note.start, n.note.end,
                         decisionName (n.decision), n.userCents, n.refCents, n.targetCents, n.prob[0], n.prob[1], n.prob[2]);
        return 0;
    }
    if (mode == "selftest")
    {
        // vocalmatch_gen selftest <voice.wav> <outdir> <transposeCents> <quarterPc|-1> <seed> [start s] [length s]
        // A pair with a known answer, made from one voice: the reference = the voice moved to another key / tuning (and
        // one degree raised by a quarter tone when quarterPc >= 0); the vocal = that reference with known mistakes
        // (notes detuned 15..60 c, some wrong by 70..140 c, melismas flattened by 60 %). Both are made with the WORLD
        // engine (not the one that repairs). Then Match to Reference repairs the vocal; the result is compared with the
        // reference: pitch (held notes, melismas, all) and spectrum (log-spectral distance, band levels).
        const std::string dir = argv[3];
        const double transpose = std::atof (argv[4]);
        const int quarterPc = std::atoi (argv[5]);
        std::mt19937 rng ((uint32_t) std::atoi (argv[6]));
        const double from = argc > 7 ? std::atof (argv[7]) : 20.0, len = argc > 8 ? std::atof (argv[8]) : 60.0;
        Signal full; if (! readWav (argv[2], full, -1, nullptr)) return 1;
        Signal base; base.sampleRate = full.sampleRate;
        const size_t s0 = (size_t) (from * full.sampleRate), s1 = std::min (full.samples.size(), (size_t) ((from + len) * full.sampleRate));
        base.samples.assign (full.samples.begin() + (long) std::min (s0, s1), full.samples.begin() + (long) s1);
        HarmonicNet h; h.loadBuiltIn();
        auto track = [&] (const Signal& x) { return neuralTrack (x, PYin().analyse (x), h, NeuralMode::hybrid, h.voicingAssist, {}); };
        const auto bt = track (base);
        const size_t n = bt.frames.size();
        const double hop = bt.hopSeconds;
        auto U = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        auto smoothStep = [&] (std::vector<double>& v, int a, int b, double val, int ramp)
        {
            for (int k = std::max (0, a - ramp); k <= std::min ((int) n - 1, b + ramp); ++k)
            {
                const double w = k < a ? (double) (k - (a - ramp)) / ramp : k > b ? (double) ((b + ramp) - k) / ramp : 1.0;
                v[(size_t) k] += val * std::clamp (w, 0.0, 1.0);
            }
        };
        const int ramp = (int) std::lround (0.02 / hop);
        // the reference: transposed, one degree a quarter tone up
        std::vector<double> refShift (n, transpose);
        const auto notes = splitNotes (bt);
        if (quarterPc >= 0)
            for (auto& nt : notes)
                if ((((int) std::lround (nt.centreCents / 100.0)) % 12 + 12) % 12 == quarterPc) smoothStep (refShift, nt.firstFrame, nt.lastFrame, 50.0, ramp);
        // the mistakes
        std::vector<double> err (n, 0.0);
        int detuned = 0, wrong = 0;
        for (auto& nt : notes)
        {
            const double r = U (0, 1);
            if (r < 0.55) { smoothStep (err, nt.firstFrame, nt.lastFrame, (U (0, 1) < 0.5 ? -1 : 1) * U (15, 60), ramp); ++detuned; }
            else if (r < 0.63 && nt.end - nt.start >= 0.2) { smoothStep (err, nt.firstFrame, nt.lastFrame, (U (0, 1) < 0.5 ? -1 : 1) * U (70, 140), ramp); ++wrong; }
        }
        // melismas flattened: 60 % of the movement around the 150 ms average taken away where the pitch moves fast
        std::vector<double> c (n, 0.0), avg (n, 0.0);
        for (size_t k = 0; k < n; ++k) c[k] = bt.frames[k].voiced ? bt.frames[k].cents : 0.0;
        const int w15 = (int) std::lround (0.075 / hop), w5 = (int) std::lround (0.05 / hop);
        for (int k = 0; k < (int) n; ++k)
        {
            double s = 0; int m = 0;
            for (int d = -w15; d <= w15; ++d) if (k + d >= 0 && k + d < (int) n && c[(size_t) (k + d)] > 0) { s += c[(size_t) (k + d)]; ++m; }
            avg[(size_t) k] = m ? s / m : 0.0;
        }
        std::vector<char> moving (n, 0);
        for (int k = w5; k + w5 < (int) n; ++k)
            if (c[(size_t) (k - w5)] > 0 && c[(size_t) (k + w5)] > 0 && std::abs (c[(size_t) (k + w5)] - c[(size_t) (k - w5)]) > 60.0) moving[(size_t) k] = 1;
        double flat = 0;
        for (int k = 0; k < (int) n; ++k)
        {
            bool near = false;
            for (int d = -w5; d <= w5 && ! near; ++d) if (k + d >= 0 && k + d < (int) n && moving[(size_t) (k + d)]) near = true;
            if (near && c[(size_t) k] > 0 && avg[(size_t) k] > 0) { err[(size_t) k] += -0.6 * (c[(size_t) k] - avg[(size_t) k]); flat += hop; }
        }
        auto edit = [&] (const std::vector<double>& sh)
        {
            PitchEdit e; e.hopSeconds = hop;
            e.sourceHz.resize (n); e.shiftCents = sh; e.formantCents.assign (n, 0.0); e.gainDb.assign (n, 0.0); e.protect.assign (n, false);
            for (size_t k = 0; k < n; ++k) { e.sourceHz[k] = bt.frames[k].voiced ? centsToHz (bt.frames[k].cents) : 0.0; if (! bt.frames[k].voiced) e.shiftCents[k] = 0.0; }
            return e;
        };
        WorldShifter world;
        const Signal ref = world.render (base, edit (refShift));
        std::vector<double> vs (n); for (size_t k = 0; k < n; ++k) vs[k] = refShift[k] + err[k];
        const Signal voc = world.render (base, edit (vs));
        writeWav (dir + "/reference.wav", ref, 24); writeWav (dir + "/vocal.wav", voc, 24);
        // the repair
        auto a = analyseMatch (voc, ref);
        a.refStartInVocal = 0.0;
        MatchSettings st;
        if (std::getenv ("VM_NOSCALE")) st.onScale = false;
        if (const char* x = std::getenv ("VM_STEADY")) st.steady = std::atof (x);
        decideMatch (a, st);
        const Signal out = renderMatch (voc, a, st);
        writeWav (dir + "/repaired.wav", out, 24);
        {
            std::ofstream of (dir + "/orn.csv");
            of << "t,orn,shift\n";
            const auto ed = matchEdit (a, st);
            for (size_t k = 0; k < a.ornament.size(); k += 2) of << k * hop << "," << (std::isnan (a.ornament[k]) ? 0.0 : a.ornament[k]) << "," << (k < ed.shiftCents.size() ? ed.shiftCents[k] : 0.0) << "\n";
        }
        std::string degs; for (double d : a.degrees) { char b[16]; std::snprintf (b, sizeof b, "%.0f ", d); degs += b; }
        std::printf ("case %s transpose %+.0f quarter %d seed %s | notes %zu: detuned %d, wrong %d, melisma flattened %.1f s\n", argv[2], transpose, quarterPc, argv[6], notes.size(), detuned, wrong, flat);
        std::printf ("  learned: key %s, tuning %+.1f c, %s degrees: %s\n", a.keyName().c_str(), a.tuningCents, a.scaleLearned ? "learned" : "profile", degs.c_str());
        // pitch: the truth is the reference's pitch (same timing)
        const auto rt = track (ref), vt = track (voc), ot = track (out);
        const size_t m = std::min ({ n, rt.frames.size(), vt.frames.size(), ot.frames.size() });
        std::vector<double> truth (m, 0.0);
        for (size_t k = 0; k < m; ++k) truth[k] = bt.frames[k].voiced ? bt.frames[k].cents + refShift[k] : 0.0;
        {
            // the known pitch of both takes (the WORLD renders follow it exactly): for measuring trackers too
            std::ofstream tf (dir + "/truth.csv");
            tf << "t,reference,vocal,moving\n";
            for (size_t k = 0; k < n; ++k)
                tf << k * hop << "," << (bt.frames[k].voiced ? bt.frames[k].cents + refShift[k] : 0.0) << ","
                   << (bt.frames[k].voiced ? bt.frames[k].cents + vs[k] : 0.0) << "," << (int) moving[k] << "\n";
        }
        auto stat = [&] (const F0Track& t, int what, double& medOut, double& over)
        {
            std::vector<double> e;
            for (auto& nt : notes)
            {
                const int L = nt.lastFrame - nt.firstFrame + 1;
                if (what == 0 && nt.end - nt.start < 0.3) continue;
                const int k0 = what == 0 ? nt.firstFrame + L / 5 : nt.firstFrame, k1 = what == 0 ? nt.lastFrame - L / 5 : nt.lastFrame;
                if (what == 0)
                {
                    // 200 ms averages
                    const int w = (int) std::lround (0.1 / hop);
                    for (int k = k0; k <= k1 && k < (int) m; k += 4)
                    {
                        double sa = 0, sb = 0; int q = 0;
                        for (int d = -w; d <= w; ++d) if (k + d >= 0 && k + d < (int) m && t.frames[(size_t) (k + d)].voiced && truth[(size_t) (k + d)] > 0)
                        { sa += t.frames[(size_t) (k + d)].cents; sb += truth[(size_t) (k + d)]; ++q; }
                        if (q > w) e.push_back (std::abs (sa - sb) / q);
                    }
                }
            }
            if (what == 1 || what == 2)
                for (size_t k = 0; k < m; ++k)
                    if (truth[k] > 0 && t.frames[k].voiced && (what == 2 || moving[k]))
                    {
                        double d = std::abs (t.frames[k].cents - truth[k]);
                        if (std::abs (d - 1200.0) < 100.0) continue;     // the tracker's octave slips are not counted
                        e.push_back (d);
                    }
            if (e.empty()) { medOut = 0; over = 0; return; }
            std::sort (e.begin(), e.end());
            medOut = e[e.size() / 2];
            const double lim = what == 0 ? 20.0 : 50.0;
            over = 100.0 * (double) std::count_if (e.begin(), e.end(), [&] (double x) { return x > lim; }) / (double) e.size();
        };
        const char* names[3] = { "held notes (200 ms) median / over 20 c", "melismas median / over 50 c", "all frames median / over 50 c" };
        for (int w = 0; w < 3; ++w)
        {
            double mb, ob, ma, oa;
            stat (vt, w, mb, ob); stat (ot, w, ma, oa);
            std::printf ("  %-40s vocal %5.1f c %5.1f %%  ->  repaired %5.1f c %5.1f %%\n", names[w], mb, ob, ma, oa);
        }
        // the spectrum is measured by tools/vocalmatch/spectral.py on reference.wav / vocal.wav / repaired.wav
        return 0;
    }
    if (mode == "aligntest")
    {
        // vocalmatch_gen aligntest <voice.wav> <dir> <formantCents> <seed> [start s] [length s]
        // A pair with a known time alignment and another voice colour: the reference = the voice (WORLD, unchanged); the
        // vocal = the same with its formants moved (a bigger / smaller voice), small pitch errors, and its timing bent
        // (a random walk of up to +-300 ms). Writes reference.wav, vocal.wav, warp.csv (vocal time -> reference time).
        // Then "alignmeasure <dir>" measures the alignment against it (with content features from VM_CV_VOCAL / VM_CV_REF).
        const std::string dir = argv[3];
        const double formant = std::atof (argv[4]);
        std::mt19937 rng ((uint32_t) std::atoi (argv[5]));
        const double from = argc > 6 ? std::atof (argv[6]) : 20.0, len = argc > 7 ? std::atof (argv[7]) : 60.0;
        Signal full; if (! readWav (argv[2], full, -1, nullptr)) return 1;
        Signal base; base.sampleRate = full.sampleRate;
        const size_t s0 = (size_t) (from * full.sampleRate), s1 = std::min (full.samples.size(), (size_t) ((from + len) * full.sampleRate));
        base.samples.assign (full.samples.begin() + (long) std::min (s0, s1), full.samples.begin() + (long) s1);
        HarmonicNet h; h.loadBuiltIn();
        const auto bt = neuralTrack (base, PYin().analyse (base), h, NeuralMode::hybrid, h.voicingAssist, {});
        const size_t n = bt.frames.size();
        PitchEdit e; e.hopSeconds = bt.hopSeconds;
        e.sourceHz.resize (n); e.shiftCents.assign (n, 0.0); e.formantCents.assign (n, 0.0); e.gainDb.assign (n, 0.0); e.protect.assign (n, false);
        for (size_t k = 0; k < n; ++k) e.sourceHz[k] = bt.frames[k].voiced ? centsToHz (bt.frames[k].cents) : 0.0;
        WorldShifter world;
        const Signal ref = world.render (base, e);
        auto U = [&] (double a, double b) { return std::uniform_real_distribution<double> (a, b) (rng); };
        for (auto& nt : splitNotes (bt))
        {
            const double d = U (0, 1) < 0.5 ? U (-40, 40) : 0.0;
            for (int k = nt.firstFrame; k <= nt.lastFrame && k < (int) n; ++k) e.shiftCents[(size_t) k] = d;
        }
        for (size_t k = 0; k < n; ++k) if (! bt.frames[k].voiced) e.shiftCents[k] = 0.0;
        e.formantCents.assign (n, formant);
        // (the formant move must reach the unvoiced parts too: the edit is not an identity anywhere)
        const Signal coloured = world.render (base, e);
        // the timing: anchors every 1.2..2.4 s, the offset a bounded random walk
        std::vector<TimingAnchor> an;
        double t = 0.0, off = 0.0;
        const double dur = (double) coloured.samples.size() / coloured.sampleRate;
        an.push_back ({ 0.0, 0.0, 0.0, -1 });
        while (true)
        {
            t += U (1.2, 2.4);
            if (t >= dur - 1.0) break;
            off = std::clamp (off + U (-0.15, 0.15), -0.3, 0.3);
            an.push_back ({ t, t + off, t, -1 });
        }
        an.push_back ({ dur, dur, dur, -1 });
        const auto warped = timeWarp (coloured, { coloured }, an);
        writeWav (dir + "/reference.wav", ref, 24);
        writeWav (dir + "/vocal.wav", warped.empty() ? coloured : warped[0], 24);
        std::ofstream wf (dir + "/warp.csv");
        wf << "vocal_t,reference_t\n";
        for (double to = 0.0; to < dur; to += 0.01)
        {
            // output time -> input time: invert the piecewise-linear from -> to
            double ti = to;
            for (size_t i = 0; i + 1 < an.size(); ++i)
                if (to >= an[i].to && to <= an[i + 1].to)
                {
                    const double w = (to - an[i].to) / std::max (1e-9, an[i + 1].to - an[i].to);
                    ti = an[i].from + w * (an[i + 1].from - an[i].from);
                    break;
                }
            wf << to << "," << ti << "\n";
        }
        std::printf ("aligntest: %zu anchors, formant %+.0f c\n", an.size(), formant);
        return 0;
    }
    if (mode == "alignmeasure")
    {
        const std::string dir = argv[2];
        Signal v, r;
        if (! readWav (dir + "/vocal.wav", v, -1, nullptr) || ! readWav (dir + "/reference.wav", r, -1, nullptr)) return 1;
        HarmonicNet h; h.loadBuiltIn();
        const auto vt = neuralTrack (v, PYin().analyse (v), h, NeuralMode::hybrid, h.voicingAssist, {});
        const auto rt = neuralTrack (r, PYin().analyse (r), h, NeuralMode::hybrid, h.voicingAssist, {});
        auto readCv = [] (const char* path, ContentFeatures& cf)
        {
            std::ifstream f (path, std::ios::binary);
            int32_t rows = 0, dim = 0;
            if (! f.read ((char*) &rows, 4) || ! f.read ((char*) &dim, 4)) return false;
            cf.dim = dim; cf.frameSeconds = 0.02; cf.data.resize ((size_t) rows * (size_t) dim);
            return (bool) f.read ((char*) cf.data.data(), (std::streamsize) (cf.data.size() * 4));
        };
        ContentFeatures cv, cr;
        const bool withCv = std::getenv ("VM_CV_VOCAL") && std::getenv ("VM_CV_REF") && readCv (std::getenv ("VM_CV_VOCAL"), cv) && readCv (std::getenv ("VM_CV_REF"), cr);
        double cost = 0;
        const auto path = alignTakes (v, vt, r, rt, &cost, withCv ? &cv : nullptr, withCv ? &cr : nullptr);
        std::ifstream wf (dir + "/warp.csv"); std::string line; std::getline (wf, line);
        std::vector<double> truth; double a, b; char c;
        while (wf >> a >> c >> b) truth.push_back (b);
        std::vector<double> err, errV;
        for (size_t k = 0; k < path.size(); ++k)
        {
            const double tv = k * vt.hopSeconds, tr = path[k] * rt.hopSeconds;
            const size_t i = (size_t) std::lround (tv / 0.01);
            if (i >= truth.size()) break;
            const double e = std::abs (tr - truth[i]) * 1000.0;
            err.push_back (e);
            if (vt.frames[k].voiced) errV.push_back (e);
        }
        auto pct = [] (std::vector<double> x, double p) { if (x.empty()) return 0.0; std::sort (x.begin(), x.end()); return x[(size_t) (p * (x.size() - 1))]; };
        auto over = [] (const std::vector<double>& x, double lim) { return x.empty() ? 0.0 : 100.0 * (double) std::count_if (x.begin(), x.end(), [&] (double y) { return y > lim; }) / (double) x.size(); };
        std::printf ("alignment %s: sung frames median %.0f ms, 90%% %.0f ms, over 50 ms %.1f %%, over 100 ms %.1f %% (all frames median %.0f ms)\n",
                     withCv ? "with content features" : "sound + pitch", pct (errV, 0.5), pct (errV, 0.9), over (errV, 50), over (errV, 100), pct (err, 0.5));
        return 0;
    }
    // Max Voice research: vocalmatch_gen voice <reference.wav> <singer.wav> <out.wav>; VM_REF_PITCH / VM_VOC_PITCH: RMVPE text
    // (t, hz, confidence per 10 ms), VM_REF_CV / VM_VOC_CV: layer-9 features (int32 rows, int32 dim, float32). The reference
    // sung in the singer's timbre (buildVoiceTimbre), every channel of the reference file.
    if (mode == "voice")
    {
        auto readPitch = [] (const char* path, std::vector<double>& hz, std::vector<double>& conf)
        {
            std::ifstream f (path); double t, h, c; std::vector<double> H, Cc;
            while (f >> t >> h >> c) { H.push_back (h); Cc.push_back (c); }
            // 10 ms -> 5 ms (the edit's hop): an unvoiced neighbour keeps the frame unvoiced
            hz.assign (H.size() * 2, 0.0); conf.assign (H.size() * 2, 0.0);
            for (size_t k = 0; k < hz.size(); ++k)
            {
                const size_t i = k / 2, j = std::min (H.size() - 1, i + (k % 2));
                hz[k] = H[i] > 0 && H[j] > 0 ? std::sqrt (H[i] * H[j]) : (k % 2 ? 0.0 : H[i]);
                conf[k] = 0.5 * (Cc[i] + Cc[j]);
            }
            return ! hz.empty();
        };
        auto readCvF = [] (const char* path, ContentFeatures& cf)
        {
            std::ifstream f (path, std::ios::binary); int32_t rows = 0, dim = 0;
            if (! f.read ((char*) &rows, 4) || ! f.read ((char*) &dim, 4)) return false;
            cf.dim = dim; cf.frameSeconds = 0.02; cf.data.resize ((size_t) rows * (size_t) dim);
            return (bool) f.read ((char*) cf.data.data(), (std::streamsize) (cf.data.size() * 4));
        };
        Signal ref, sing;
        if (! readWav (argv[2], ref, -1, nullptr) || ! readWav (argv[3], sing, -1, nullptr)) { std::printf ("cannot read\n"); return 1; }
        std::vector<double> rh, rc, vh, vc; ContentFeatures rcv, vcv;
        if (! readPitch (std::getenv ("VM_REF_PITCH"), rh, rc) || ! readPitch (std::getenv ("VM_VOC_PITCH"), vh, vc)
            || ! readCvF (std::getenv ("VM_REF_CV"), rcv) || ! readCvF (std::getenv ("VM_VOC_CV"), vcv)) { std::printf ("missing inputs\n"); return 1; }
        // the reference's unsure frames: left as they are (a tracker unsure = breath, noise, a bleed)
        for (size_t k = 0; k < rh.size(); ++k) if (rc[k] < 0.5) rh[k] = 0.0;
        RebuildSettings rs;
        if (const char* x = std::getenv ("VM_POOLCONF")) rs.poolConfidence = std::atof (x);
        RebuildReport rep;
        auto tt = buildVoiceTimbre (ref, rh, rcv, sing, vh, vc, vcv, 0.005, rs, &rep);
        // research switches (275): VM_NO_PULSE=1 the reference's own pulse shape, VM_NO_RESID=1 its own residual
        if (std::getenv ("VM_NO_PULSE") && std::atoi (std::getenv ("VM_NO_PULSE"))) tt.pulse.clear();
        if (std::getenv ("VM_NO_RESID") && std::atoi (std::getenv ("VM_NO_RESID"))) tt.residualToo = false;
        std::fprintf (stderr, "voice: %zu frames given the singer's timbre, pool %zu, neighbours' similarity %.3f, pitch %.2f st, residual %+.1f dB\n",
                      rep.rebuiltFrames, rep.poolFrames, rep.medianSimilarity, rep.medianPitchSemitones, (double) tt.residualDb);
        PitchEdit e; e.hopSeconds = 0.005; e.sourceHz = rh; e.shiftCents.assign (rh.size(), 0.0); e.timbre = &tt;
        std::vector<Signal> chans;
        for (int ch = 0; ch < 2; ++ch) { Signal c; if (readWav (argv[2], c, ch, nullptr)) chans.push_back (c); }
        HarmonicShifter::Params hp; HarmonicShifter h (hp);
        const auto out = h.renderChannels (ref, chans, e);
        for (size_t ch = 0; ch < out.size(); ++ch) writeWav (std::string (argv[4]) + (ch == 0 ? "_L.wav" : "_R.wav"), out[ch], 32);
        return 0;
    }
    if (mode == "shift")     // vocalmatch_gen shift <vocal.wav> <edit.csv> <out.wav>: the engine alone on a saved edit (left
    {                        // channel; engine C; VM_EDGE_HOPS / VM_NO_EDGE_FADE / VM_SPLIT / VM_NO_RESID_SHIFT)
        Signal v; std::string err;
        if (! readWav (argv[2], v, 0, &err)) { std::fprintf (stderr, "read: %s\n", err.c_str()); return 1; }
        PitchEdit e;
        std::ifstream f (argv[3]); std::string line; std::getline (f, line);
        double t0 = 0, t1 = 0; size_t n = 0;
        while (std::getline (f, line))
        {
            double t, hz, sh, cf;
            if (std::sscanf (line.c_str(), "%lf,%lf,%lf,%lf", &t, &hz, &sh, &cf) != 4) continue;
            if (n == 0) t0 = t; if (n == 1) t1 = t;
            e.sourceHz.push_back (hz); e.shiftCents.push_back (sh); ++n;
        }
        e.hopSeconds = t1 - t0;
        HarmonicShifter::Params hp;
        if (const char* x = std::getenv ("VM_EDGE_HOPS")) hp.edgeHops = std::atoi (x);
        if (std::getenv ("VM_NO_EDGE_FADE")) hp.fadeEdges = false;
        if (std::getenv ("VM_NO_TRACT")) hp.tractPhase = false;
        if (const char* x = std::getenv ("VM_PERIODS")) hp.periods = std::atof (x);
        if (std::getenv ("VM_SPLIT")) hp.splitSteps = true;
        if (std::getenv ("VM_NO_RESID_SHIFT")) hp.shiftResidual = false;
        HarmonicShifter h (hp);
        writeWav (argv[4], h.render (v, e), 32);
        return 0;
    }
    if (mode == "real")      // vocalmatch_gen real <vocal.wav> <reference.wav> <outdir>: a real pair, both from the same start
    {
        Signal v, r;
        std::string err;
        if (! readWav (argv[2], v, -1, &err) || ! readWav (argv[3], r, -1, &err)) { std::fprintf (stderr, "read: %s\n", err.c_str()); return 1; }
        const std::string dir = argc > 4 ? argv[4] : ".";
        // research: the app's neural parts from files (VM_CV_VOCAL / VM_CV_REF: content features, int32 rows, int32 dim,
        // float32 data, 20 ms; VM_PITCH_VOCAL / VM_PITCH_REF: "t hz confidence" per 10 ms, our track's voicing kept
        // unless VM_PITCH_VOICING=1)
        auto readCv = [] (const char* path, ContentFeatures& cf)
        {
            std::ifstream f (path, std::ios::binary);
            int32_t rows = 0, dim = 0;
            if (! f.read ((char*) &rows, 4) || ! f.read ((char*) &dim, 4)) return false;
            cf.dim = dim; cf.frameSeconds = 0.02; cf.data.resize ((size_t) rows * (size_t) dim);
            return (bool) f.read ((char*) cf.data.data(), (std::streamsize) (cf.data.size() * 4));
        };
        ContentFeatures cvV, cvR;
        MatchExtras ex;
        if (const char* pv = std::getenv ("VM_CV_VOCAL"))
            if (const char* pr = std::getenv ("VM_CV_REF"))
                if (readCv (pv, cvV) && readCv (pr, cvR)) { ex.vocalContent = &cvV; ex.referenceContent = &cvR; std::fprintf (stderr, "content features %d / %d rows\n", cvV.rows(), cvR.rows()); }
        // (the neural pitch as the app gives it: Hz per 10 ms, the app's RMVPE run; the merge is maxdsp's own)
        auto readHz = [] (const char* path, std::vector<double>& hz)
        {
            std::ifstream f (path);
            double tt, h, c;
            while (f >> tt >> h >> c) hz.push_back (h);
            return ! hz.empty();
        };
        std::vector<double> hzV, hzR;
        if (const char* pv = std::getenv ("VM_PITCH_VOCAL")) if (readHz (pv, hzV)) ex.vocalNeuralHz = &hzV;
        if (const char* pr = std::getenv ("VM_PITCH_REF")) if (readHz (pr, hzR)) ex.referenceNeuralHz = &hzR;
        std::vector<double> hzF;
        if (const char* pf = std::getenv ("VM_FILL_VOCAL")) if (readHz (pf, hzF)) ex.vocalFillHz = &hzF;
        auto a = analyseMatch (v, r, [] (double x) { std::fprintf (stderr, "\r%3d %%", (int) (x * 100)); return true; }, ex);
        std::fprintf (stderr, "\n");
        a.refStartInVocal = 0.0;
        MatchSettings s;
        if (const char* x = std::getenv ("VM_NOLA")) s.nola = std::atof (x);
        if (const char* x = std::getenv ("VM_AMOUNT")) s.amount = std::atof (x);
        if (const char* x = std::getenv ("VM_SCALECAP")) s.scaleCapCents = std::atof (x);
        if (const char* x = std::getenv ("VM_EXPR")) s.expression = std::atof (x);
        if (const char* x = std::getenv ("VM_OWNWAY")) s.ownWay = std::atof (x);
        if (const char* x = std::getenv ("VM_STEADY")) s.steady = std::atof (x);
        if (const char* x = std::getenv ("VM_ENGINE")) s.engine = std::atoi (x);
        if (std::getenv ("VM_REFKEY")) s.toReferenceKey = true;
        if (std::getenv ("VM_NOSCALE")) s.onScale = false;
        if (const char* x = std::getenv ("VM_SCALETOL")) s.scaleToleranceCents = std::atof (x);
        if (const char* x = std::getenv ("VM_DRIFTCAP")) s.driftCapCents = std::atof (x);
        if (std::getenv ("VM_NO_PARTORN")) s.partOrnaments = false;
        // Max Rebuild research: a timbre track from maxdsp/tools/vocalmatch/neural/rebuild.py (int32 frames, int32 grid
        // points, float32 grid Hz, then records: int32 frame, float32 mix, float32 dB x grid points)
        static TimbreTrack timbre;
        bool haveTimbre = false;
        if (const char* tf = std::getenv ("VM_TIMBRE"))
            if (std::FILE* f = std::fopen (tf, "rb"))
            {
                int32_t K = 0, G = 0; float gh = 50.0f;
                if (std::fread (&K, 4, 1, f) == 1 && std::fread (&G, 4, 1, f) == 1 && std::fread (&gh, 4, 1, f) == 1 && K > 0 && G > 0)
                {
                    timbre.gridHz = gh; timbre.mix.assign ((size_t) K, 0.0f); timbre.db.assign ((size_t) K, {});
                    int32_t k = 0; float m = 0; int n = 0;
                    while (std::fread (&k, 4, 1, f) == 1 && std::fread (&m, 4, 1, f) == 1)
                    {
                        std::vector<float> d ((size_t) G);
                        if (std::fread (d.data(), 4, (size_t) G, f) != (size_t) G) break;
                        if (k >= 0 && k < K) { timbre.mix[(size_t) k] = m; timbre.db[(size_t) k] = std::move (d); ++n; }
                    }
                    haveTimbre = n > 0;
                    std::fprintf (stderr, "timbre track: %d frames rebuilt\n", n);
                }
                std::fclose (f);
            }
        // the same built in C++ (Rebuild.h): VM_REBUILD_CV = int32 rows, int32 dim, float32 layer-9 features (20 ms),
        // VM_REBUILD_CONF = RMVPE text (t, hz, confidence per 10 ms)
        if (const char* cvf = std::getenv ("VM_REBUILD_CV"))
        {
            ContentFeatures ct;
            {
                std::ifstream f (cvf, std::ios::binary);
                int32_t rows = 0, dim = 0;
                if (f.read ((char*) &rows, 4) && f.read ((char*) &dim, 4))
                {
                    ct.dim = dim; ct.data.resize ((size_t) rows * (size_t) dim);
                    if (! f.read ((char*) ct.data.data(), (std::streamsize) (ct.data.size() * 4))) ct.data.clear();
                }
            }
            std::vector<double> conf;
            if (const char* cf = std::getenv ("VM_REBUILD_CONF"))
            {
                std::ifstream in (cf); double t, h, c; std::vector<double> ts, cs;
                while (in >> t >> h >> c) { ts.push_back (t); cs.push_back (c); }
                decideMatch (a, s);
                const auto e0 = matchEdit (a, s);
                conf.resize (e0.sourceHz.size());
                for (size_t k = 0; k < conf.size(); ++k)
                {
                    const double x = k * e0.hopSeconds / 0.01;
                    const size_t i = std::min (cs.size() - 1, (size_t) x), j = std::min (cs.size() - 1, i + 1);
                    conf[k] = cs.empty() ? 1.0 : cs[i] + (cs[j] - cs[i]) * (x - (double) i);
                }
            }
            decideMatch (a, s);
            const auto e0 = matchEdit (a, s);
            RebuildReport rep;
            RebuildSettings rs;
            if (const char* x = std::getenv ("VM_RB_ROUGH")) rs.rough = std::atoi (x) != 0;
            if (const char* x = std::getenv ("VM_RB_RESID")) rs.residual = std::atoi (x) != 0;
            if (const char* x = std::getenv ("VM_RB_PULSE")) rs.pulse = std::atoi (x) != 0;
            timbre = buildTimbre (v, e0, conf, ct, rs, &rep);
            haveTimbre = rep.rebuiltFrames > 0;
            if (const char* dt = std::getenv ("VM_RB_DUMP"))       // "t0,t1": the track per hop there
            {
                double t0 = 0, t1 = 0; std::sscanf (dt, "%lf,%lf", &t0, &t1);
                for (size_t k = (size_t) (t0 / 0.005); k < (size_t) (t1 / 0.005) && k < timbre.mix.size(); ++k)
                    std::fprintf (stderr, "hop %.3f hz %.1f shift %.0f mix %.2f breath %.1f dB corr@1k %.1f\n", k * 0.005, e0.sourceHz[k], e0.shiftCents[k], timbre.mix[k],
                                  k < timbre.residualHopDb.size() ? timbre.residualHopDb[k] : 0.0f, timbre.correctionDb (k, 1000.0));
            }
            std::fprintf (stderr, "rebuild (C++): %zu frames, pool %zu, places %zu, similarity %.3f, pitch %.2f st, rough %zu, noise median %.1f dB\n", rep.rebuiltFrames,
                          rep.poolFrames, rep.places.size(), rep.medianSimilarity, rep.medianPitchSemitones, rep.roughFrames, rep.noiseMedianDb);
            if (std::FILE* f = std::fopen ((dir + "/rebuild_cpp.timbre").c_str(), "wb"))
            {
                const int32_t K = (int32_t) timbre.mix.size(), G = timbre.db.empty() ? 0 : (int32_t) (16000.0 / timbre.gridHz) + 1; const float gh = (float) timbre.gridHz;
                std::fwrite (&K, 4, 1, f); std::fwrite (&G, 4, 1, f); std::fwrite (&gh, 4, 1, f);
                for (int32_t k = 0; k < K; ++k)
                    if (timbre.mix[(size_t) k] > 0.0f) { std::fwrite (&k, 4, 1, f); std::fwrite (&timbre.mix[(size_t) k], 4, 1, f); std::fwrite (timbre.db[(size_t) k].data(), 4, timbre.db[(size_t) k].size(), f); }
                std::fclose (f);
            }
        }
        if (haveTimbre && ! std::getenv ("VM_TIMBRE_VARIANTS_ONLY")) s.timbre = &timbre;
        decideMatch (a, s);
        std::printf ("key %s, tuning %+.1f c, octave %+.0f, align cost %.3f, notes %zu\n", a.keyName().c_str(), a.tuningCents, a.octaveCents, a.alignCost, a.notes.size());
        std::ofstream csv (dir + "/notes.csv");
        csv << "start,end,decision,user,ref,off,target,p_mistake,p_own,p_harmony,ref_voiced,ref_notes";
        for (int i = 0; i < NoteFeatures::count; ++i) csv << "," << NoteFeatures::name (i);
        csv << "\n";
        for (auto& n : a.notes)
        {
            csv << n.note.start << "," << n.note.end << "," << decisionName (n.decision) << "," << n.userCents << "," << n.refCents << "," << (n.userCents - n.refCents)
                << "," << n.targetCents << "," << n.prob[0] << "," << n.prob[1] << "," << n.prob[2] << "," << n.refVoiced << "," << n.refNotes;
            for (double x : n.features.v) csv << "," << x;
            csv << "\n";
        }
        {
            std::ofstream fr (dir + "/frames.csv");
            fr << "t,user,ref,orn\n";
            for (size_t k = 0; k < a.user.frames.size(); k += 2)
            {
                const long rk = std::lround (a.refFrameOfUser[k]);
                const bool rv = rk >= 0 && rk < (long) a.ref.frames.size() && a.ref.frames[(size_t) rk].voiced;
                fr << k * a.user.hopSeconds << "," << (a.user.frames[k].voiced ? a.user.frames[k].cents : 0.0) << "," << (rv ? a.ref.frames[(size_t) rk].cents + a.octaveCents : 0.0) << "," << (std::isnan (a.ornament[k]) ? 0.0 : a.ornament[k]) << "\n";
            }
        }
        {
            // the ornaments: how close the vocal's curve is to the reference's shape there, before and after (the mono
            // render tracked the same way as the analysis)
            double cover = 0;
            for (auto& sp : a.ornamentSpans) cover += (sp.second - sp.first + 1) * a.user.hopSeconds;
            const auto mono = renderMatch (v, a, s);
            if (std::getenv ("VM_CHECK"))
            {
                const auto t0 = std::chrono::steady_clock::now();
                const auto ck = checkMatch (v, mono, a.tuningCents);
                std::printf ("check (%.1f s): steady %d, falsh %d (%.1f %%), crackles %d, steps %d, robot %d\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(),
                             ck.steadyStretches, ck.falshStretches, 100.0 * ck.falshShare, ck.crackles, ck.steps, ck.robots);
                if (std::getenv ("VM_REPAIR"))
                {
                    auto cur = ck; auto s2 = s; std::vector<MatchSettings::Patch> pl;
                    for (int round = 1; round <= 2; ++round)
                    {
                        for (auto& m : cur.marks)
                        {
                            if (m.kind == CheckMark::falsh) pl.push_back ({ m.time, m.time + 0.2, -m.value, 0 });
                            else if (m.kind == CheckMark::crackle) pl.push_back ({ m.time - 0.05, m.time + 0.05, 0.0, 1 });
                        }
                        s2.patches = &pl;
                        const auto mono2 = renderMatch (v, a, s2);
                        cur = checkMatch (v, mono2, a.tuningCents);
                        writeWav (dir + "/repaired" + std::to_string (round) + ".wav", mono2, 24);
                        std::printf ("repair round %d (%zu patches): steady %d, falsh %d (%.1f %%), crackles %d, steps %d, robot %d\n", round, pl.size(), cur.steadyStretches, cur.falshStretches,
                                     100.0 * cur.falshShare, cur.crackles, cur.steps, cur.robots);
                    }
                }
            }
            HarmonicNet h; h.loadBuiltIn();
            const auto rt2 = neuralTrack (mono, PYin().analyse (mono), h, NeuralMode::hybrid, h.voicingAssist, {});
            {
                std::ofstream af (dir + "/after.csv");      // the render's own pitch, per frame
                af << "t,cents\n";
                for (size_t k = 0; k < rt2.frames.size(); ++k) af << k * rt2.hopSeconds << "," << (rt2.frames[k].voiced ? rt2.frames[k].cents : 0.0) << "\n";
            }
            std::vector<double> eb, ea;
            for (auto& sp : a.ornamentSpans)
                for (int k = sp.first; k <= sp.second; ++k)
                {
                    const double want = a.ornament[(size_t) k];
                    if (std::isnan (want) || ! a.user.frames[(size_t) k].voiced || k >= (int) rt2.frames.size() || ! rt2.frames[(size_t) k].voiced) continue;
                    eb.push_back (std::abs (a.user.frames[(size_t) k].cents - want));
                    ea.push_back (std::abs (rt2.frames[(size_t) k].cents - want));
                }
            auto med = [] (std::vector<double> x) { if (x.empty()) return 0.0; std::sort (x.begin(), x.end()); return x[x.size() / 2]; };
            auto p90 = [] (std::vector<double> x) { if (x.empty()) return 0.0; std::sort (x.begin(), x.end()); return x[x.size() * 9 / 10]; };
            std::printf ("ornaments: %zu stretches, %.1f s (%d left alone: another line); vocal vs the reference's shape there: median %.1f -> %.1f c, 90th percentile %.1f -> %.1f c\n",
                         a.ornamentSpans.size(), cover, a.ornamentsKept, med (eb), med (ea), p90 (eb), p90 (ea));
        }
        {
            const auto ed = matchEdit (a, s);
            std::ofstream ef (dir + "/edit.csv");
            ef << "t,hz,shift,conf\n";
            for (size_t k = 0; k < ed.shiftCents.size(); ++k) ef << k * ed.hopSeconds << "," << ed.sourceHz[k] << "," << ed.shiftCents[k] << "," << a.user.frames[k].confidence << "\n";
        }
        // research: several renders from one analysis (VM_VARIANTS="name,engine,steady,onScale,nola;..."), 32-bit float
        if (const char* vv = std::getenv ("VM_VARIANTS"))
        {
            std::vector<Signal> chans;
            for (int ch = 0; ch < 2; ++ch) { Signal c; if (readWav (argv[2], c, ch, nullptr)) chans.push_back (c); }
            std::string all = vv;
            size_t p0 = 0;
            while (p0 < all.size())
            {
                const size_t p1 = std::min (all.find (';', p0), all.size());
                const std::string item = all.substr (p0, p1 - p0);
                p0 = p1 + 1;
                char nm[64] = {}; int eng = 2, onS = 1, tim = 0, rb = 0; double st = 0.8, nl = 1.0, ex = 0.0, ow = 0.5, ep = -1.0;
                if (std::sscanf (item.c_str(), "%63[^,],%d,%lf,%d,%lf,%lf,%d,%lf,%lf,%d", nm, &eng, &st, &onS, &nl, &ex, &tim, &ow, &ep, &rb) < 4) continue;
                MatchSettings vs2 = s; vs2.engine = eng; vs2.steady = st; vs2.onScale = onS != 0; vs2.nola = nl; vs2.timing = tim; vs2.expression = ex; vs2.ownWay = ow; vs2.expressionPitch = ep;
                vs2.timbre = rb != 0 && haveTimbre ? &timbre : nullptr;
                decideMatch (a, vs2);
                {
                    int c[5] = {}; for (auto& m : a.notes) ++c[(int) m.decision];
                    std::fprintf (stderr, "variant %s: tuned %d, kept %d, harmony %d, in tune %d, no reference %d\n", nm, c[0], c[1], c[2], c[3], c[4]);
                }
                const auto out = renderMatchChannels (v, chans, a, vs2);
                for (size_t ch = 0; ch < out.size(); ++ch) writeWav (dir + "/var_" + nm + (ch == 0 ? "_L" : "_R") + ".wav", out[ch], 32);
                std::fprintf (stderr, "variant %s rendered\n", nm);
            }
            decideMatch (a, s);
        }
        if (std::getenv ("VM_ONLY_VARIANTS")) return 0;
        for (int timing : { 0, 1 })
        {
            s.timing = timing;
            // every channel of the file (as the app does), the mono mix as the guide
            std::vector<Signal> chans;
            for (int ch = 0; ch < 2; ++ch) { Signal c; if (readWav (argv[2], c, ch, nullptr)) chans.push_back (c); }
            if (chans.empty()) chans.push_back (v);
            const auto out = renderMatchChannels (v, chans, a, s);
            const std::string name = dir + (timing ? "/matched_timing_gentle" : "/matched");
            for (size_t ch = 0; ch < out.size(); ++ch) writeWav (name + (out.size() > 1 ? (ch == 0 ? "_L" : "_R") : "") + ".wav", out[ch], 24);
        }
        return 0;
    }
    if (mode == "path")
    {
        const auto p = makePair ((uint32_t) std::stoul (argv[2]));
        const auto r = synthesize (p.ref), v = synthesize (p.vocal);
        auto a = analyseMatch (v, r);
        std::printf ("align cost %.3f\n", a.alignCost);
        if (std::getenv ("VM_DUMP"))
        {
            for (size_t k = 0; k < a.user.frames.size(); k += 20)
            {
                const double rf = a.refFrameOfUser[k];
                const auto rk = (size_t) std::clamp ((long) std::lround (rf), 0L, (long) a.ref.frames.size() - 1);
                std::printf ("t %5.2f  u %7.1f  ->  r %5.2f  %7.1f\n", k * 0.005, a.user.frames[k].cents, rf * 0.005, a.ref.frames[rk].cents);
            }
            for (auto& n : p.ref.notes) std::printf ("refnote %.2f %.2f %.0f\n", n.start, n.duration, n.cents);
            std::printf ("ref len %.2f vocal len %.2f\n", a.ref.frames.size() * 0.005, a.user.frames.size() * 0.005);
        }
        for (size_t i = 0; i < p.vocal.notes.size(); ++i)
        {
            const auto& n = p.vocal.notes[i];
            const int k = (int) std::lround ((n.start + 0.03) / a.user.hopSeconds);
            const double got = k < (int) a.refFrameOfUser.size() ? a.refFrameOfUser[(size_t) k] * a.ref.hopSeconds - 0.03 : -1;
            std::printf ("vocal %6.2f  ref %6.2f  aligned %6.2f  err %+.2f  truth %d\n", n.start, p.refStart[i], got, got - p.refStart[i], p.truth[i]);
        }
        return 0;
    }
    const uint32_t first = (uint32_t) std::stoul (argv[2]), count = (uint32_t) std::stoul (argv[3]);
    const std::string out = argv[4];
    std::ofstream f (out);
    if (mode == "train")
    {
        f << "seed,truth";
        for (int i = 0; i < NoteFeatures::count; ++i) f << "," << NoteFeatures::name (i);
        f << "\n";
    }
    // eval sums
    double cm[3][5] = {};
    double errBefore[3] = {}, errAfter[3] = {}, errOneToOne[3] = {}, nErr[3] = {}, alignErr = 0, nAlign = 0, alignBad = 0;
    double vibCorr = 0, nVib = 0;
    const int timingMode = std::getenv ("VM_TIMING") ? std::atoi (std::getenv ("VM_TIMING")) : 0;
    double onBefore = 0, onAfter = 0, onN = 0, onMissing = 0, allNotes = 0, onWorse = 0;
    for (uint32_t s = first; s < first + count; ++s)
    {
        const auto p = makePair (s);
        GroundTruth gt;
        const auto r = synthesize (p.ref), v = synthesize (p.vocal, &gt);
        auto a = analyseMatch (v, r);
        if (mode == "train")
        {
            for (auto& n : a.notes)
            {
                if (n.refVoiced < 0.4) continue;
                const auto l = label (n, gt, p);
                if (l.truth < 0) continue;
                f << s << "," << l.truth;
                for (double x : n.features.v) f << "," << x;
                f << "\n";
            }
            std::fprintf (stderr, "\rseed %u", s);
            continue;
        }
        MatchSettings st;
        st.amount = 1.0;
        st.timing = timingMode;
        a.refStartInVocal = 0.0;              // the pair shares a timeline (both start at 0)
        decideMatch (a, st);
        const bool alignOnly = std::getenv ("VM_ALIGN_ONLY") != nullptr;
        const auto rendered = alignOnly ? v : renderMatch (v, a, st);
        const auto rt = PYin().analyse (rendered);
        if (timingMode > 0)
        {
            // note starts: where they were and where they are in the render, against the reference note's true start
            const auto anchors = matchTiming (a, st, v.durationSeconds());
            const auto outNotes = splitNotes (rt);
            for (auto& n : a.notes) { const auto l = label (n, gt, p); if (l.truth >= 0) allNotes += 1; }
            for (auto& an : anchors)
            {
                const auto l = label (a.notes[(size_t) an.note], gt, p);
                if (l.truth < 0) continue;
                const double R = p.refStart[(size_t) l.synth];
                double best = 1e9, got = 0;
                for (auto& o : outNotes) if (std::abs (o.start - an.to) < best) { best = std::abs (o.start - an.to); got = o.start; }
                if (best > 0.06) { onMissing += 1; continue; }
                const double b = std::abs (a.notes[(size_t) an.note].note.start - R), af = std::abs (got - R);
                onBefore += b; onAfter += af; onN += 1;
                if (af > b + 0.01) onWorse += 1;
            }
            std::fprintf (stderr, "\rseed %u", s);
            continue;
        }
        for (auto& n : a.notes)
        {
            const auto l = label (n, gt, p);
            if (l.truth < 0) continue;
            // alignment: where the vocal note's start lands in the reference against the true reference note start
            {
                const int k = std::min ((int) a.refFrameOfUser.size() - 1, n.note.firstFrame + 4);
                const double got = a.refFrameOfUser[(size_t) k] * a.ref.hopSeconds - 0.02;
                const double e = std::abs (got - p.refStart[(size_t) l.synth]);
                alignErr += std::min (e, 1.0); nAlign += 1; if (e > 0.1) alignBad += 1;
            }
            if (n.refVoiced < 0.4) continue;
            const int col = n.decision == MatchDecision::tuned || n.decision == MatchDecision::inTune ? 0
                          : n.decision == MatchDecision::kept ? 1 : n.decision == MatchDecision::harmony ? 2 : 3;
            cm[l.truth][col] += 1;
            const double want = p.target[(size_t) l.synth];
            const double after = noteCentreIn (rt, n.note);
            if (after <= 0) continue;
            errBefore[l.truth] += std::abs (n.userCents - want);
            errAfter[l.truth] += std::abs (after - want);
            errOneToOne[l.truth] += std::abs (n.refCents - want);     // what tuning every note to the reference would give
            nErr[l.truth] += 1;
            // the vibrato: the curve around the centre before and after (only moved notes with some movement)
            if (std::abs (n.shiftCents()) > 5 && n.note.end - n.note.start > 0.45)
            {
                double sxy = 0, sxx = 0, syy = 0; int c = 0;
                for (int k = n.note.firstFrame + 20; k <= n.note.lastFrame - 20; ++k)
                    if (a.user.frames[(size_t) k].voiced && k < (int) rt.frames.size() && rt.frames[(size_t) k].voiced)
                    {
                        const double x = a.user.frames[(size_t) k].cents - n.userCents, y = rt.frames[(size_t) k].cents - after;
                        sxy += x * y; sxx += x * x; syy += y * y; ++c;
                    }
                if (c > 20 && sxx > c * 25.0) { vibCorr += sxy / std::sqrt (sxx * syy + 1e-9); nVib += 1; }
            }
        }
        std::fprintf (stderr, "\rseed %u", s);
    }
    std::fprintf (stderr, "\n");
    if (mode == "eval" && timingMode > 0)
    {
        f << "{\n  \"pairs\": " << count << ", \"timing\": " << timingMode << ",\n  \"notes\": " << allNotes << ", \"placed\": " << onN
          << ", \"not_found_in_render\": " << onMissing << ",\n  \"start_error_before_ms\": " << 1000.0 * onBefore / std::max (1.0, onN)
          << ", \"start_error_after_ms\": " << 1000.0 * onAfter / std::max (1.0, onN) << ", \"worse_by_10ms\": " << onWorse << "\n}\n";
        return 0;
    }
    if (mode == "eval")
    {
        static const char* tn[3] = { "mistake", "on_purpose", "harmony" };
        f << "{\n  \"pairs\": " << count << ",\n  \"confusion\": {\n";
        for (int i = 0; i < 3; ++i)
        {
            f << "    \"" << tn[i] << "\": {\"tuned\": " << cm[i][0] << ", \"kept\": " << cm[i][1] << ", \"harmony\": " << cm[i][2] << ", \"no_reference\": " << cm[i][3] << "}" << (i < 2 ? ",\n" : "\n");
        }
        f << "  },\n  \"cents_from_ideal\": {\n";
        for (int i = 0; i < 3; ++i)
            f << "    \"" << tn[i] << "\": {\"notes\": " << nErr[i] << ", \"before\": " << errBefore[i] / std::max (1.0, nErr[i])
              << ", \"after\": " << errAfter[i] / std::max (1.0, nErr[i]) << ", \"one_to_one\": " << errOneToOne[i] / std::max (1.0, nErr[i]) << "}" << (i < 2 ? ",\n" : "\n");
        f << "  },\n  \"align_mean_s\": " << alignErr / std::max (1.0, nAlign) << ", \"align_over_100ms\": " << alignBad / std::max (1.0, nAlign)
          << ",\n  \"vibrato_corr\": " << vibCorr / std::max (1.0, nVib) << ", \"vibrato_notes\": " << nVib << "\n}\n";
    }
    return 0;
}
