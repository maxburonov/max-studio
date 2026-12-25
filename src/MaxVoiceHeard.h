#pragma once
// Max Voice "WHAT IT HEARD" (design/324_max_voice.png, drawn in the approved 324_mod look): measured from the vocal
// itself - nothing guessed. Runs on a background thread over the track's clips ("Learn whole song").
//   Voice     : median pitch of the sung (voiced) frames (pYIN), and its range (low / mid / high)
//   Level     : integrated loudness (BS.1770, as the loudness meter) and the sample peak
//   Sibilance : the most the voice stands over the target in 4.5 - 10 kHz (dB, where)
//   Mud       : the same in 180 - 800 Hz
//   Breaths   : how many Max Breath's detector finds
//   Key       : the key the sung notes fit best (pitch-class histogram against the Krumhansl-Kessler profiles)
// The row is left out when it could not be measured (too little voice).
#include "Common.h"
#include "Loudness.h"
#include "maxdsp/BreathControl.h"
#include "maxdsp/MaxVoice.h"
#include "maxdsp/vocal/PYin.h"

namespace MaxVoiceHeard
{
    struct Result { StringPairArray rows; StringArray order; };

    inline String noteName (double hz)
    {
        if (hz <= 0) return {};
        const int n = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return String (names[((n % 12) + 12) % 12]) + String (n / 12 - 5 + Prefs::middleC());      // (2026-12-26, dsp-13)
    }

    inline String keyOf (const std::array<double, 12>& pc)
    {
        static const double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        static const char* names[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        auto corr = [&] (const double* prof, int root)
        {
            double mx = 0, my = 0; for (int i = 0; i < 12; ++i) { mx += pc[(size_t) i]; my += prof[i]; } mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i) { const double x = pc[(size_t) ((i + root) % 12)] - mx, y = prof[i] - my; sxy += x * y; sxx += x * x; syy += y * y; }
            return sxx > 0 && syy > 0 ? sxy / std::sqrt (sxx * syy) : -1.0;
        };
        double best = -2; String key;
        for (int r = 0; r < 12; ++r)
        {
            if (auto c = corr (major, r); c > best) { best = c; key = String (names[r]) + " major"; }
            if (auto c = corr (minor, r); c > best) { best = c; key = String (names[r]) + " minor"; }
        }
        return best > 0.5 ? key : String();
    }

    // the biggest excess of the voice over the target inside [lo, hi] Hz
    inline String excess (const std::vector<float>& voice, const std::vector<float>& target, double lo, double hi)
    {
        if (voice.size() != target.size() || voice.empty()) return {};
        // both curves are compared on their shape: the mean over 300 Hz - 3 kHz is taken off each
        auto meanOf = [] (const std::vector<float>& v) { double s = 0; int n = 0;
            for (int i = 0; i < (int) v.size(); ++i) { const double f = maxdsp::VoiceMatchEq::gridHz (i); if (f >= 300 && f <= 3000) { s += v[(size_t) i]; ++n; } } return n > 0 ? s / n : 0.0; };
        const double mv = meanOf (voice), mt = meanOf (target);
        double best = -100, at = 0;
        for (int i = 0; i < (int) voice.size(); ++i)
        {
            const double f = maxdsp::VoiceMatchEq::gridHz (i);
            if (f < lo || f > hi) continue;
            const double d = (voice[(size_t) i] - mv) - (target[(size_t) i] - mt);
            if (d > best) { best = d; at = f; }
        }
        if (at <= 0) return {};
        const String where = at >= 1000 ? String (at / 1000.0, 1) + " kHz" : String (roundToInt (at)) + " Hz";
        if (best < 1.0) return "none (" + String (best, 1) + " dB)";
        return String (best < 3 ? "slight" : best < 6 ? "clear" : "strong") + ", +" + String (best, 1) + " dB at " + where;
    }

    // mono audio (all the clips one after the other); voice / target: the Match EQ's spectra after learning
    // pitchP10 (if given): the 10th percentile of the sung pitch in Hz (0 when too little voice) - Max Voice's low cut follows it
    inline Result analyse (const std::vector<float>& mono, double rate, const std::vector<float>& voiceDb, const std::vector<float>& targetDb,
                           double* pitchP10 = nullptr)
    {
        if (pitchP10 != nullptr) *pitchP10 = 0;
        Result r;
        auto add = [&r] (const String& k, const String& v) { if (v.isNotEmpty()) { r.rows.set (k, v); r.order.add (k); } };
        if (mono.empty() || rate <= 0) return r;
        const int n = (int) mono.size();

        // pitch: pYIN on a 16 kHz copy (enough up to the top of a voice)
        {
            const int dec = jmax (1, (int) std::floor (rate / 16000.0));
            maxdsp::vocal::Signal s; s.sampleRate = rate / dec;
            s.samples.reserve ((size_t) (n / dec + 1));
            for (int i = 0; i + dec <= n; i += dec) { float a = 0; for (int k = 0; k < dec; ++k) a += mono[(size_t) (i + k)]; s.samples.push_back (a / (float) dec); }
            const auto track = maxdsp::vocal::PYin().analyse (s);
            std::vector<double> f0; std::array<double, 12> pc {};
            for (auto& fr : track.frames)
                if (fr.voiced && fr.hz > 0 && fr.confidence > 0.5)
                {
                    f0.push_back (fr.hz);
                    const double midi = 69.0 + 12.0 * std::log2 (fr.hz / 440.0);
                    pc[(size_t) (((int) std::lround (midi) % 12 + 12) % 12)] += 1.0;
                }
            if (f0.size() > 200)    // at least a second of singing
            {
                if (pitchP10 != nullptr)
                {
                    auto c = f0; std::nth_element (c.begin(), c.begin() + (long) c.size() / 10, c.end());
                    *pitchP10 = c[c.size() / 10];
                }
                std::nth_element (f0.begin(), f0.begin() + (long) f0.size() / 2, f0.end());
                const double med = f0[f0.size() / 2];
                add ("Voice", "median " + noteName (med) + " (" + String (roundToInt (med)) + " Hz) " + String (CharPointer_UTF8 ("\xc2\xb7 ")) + (med < 165 ? "low" : med < 260 ? "mid" : "high") + " range");
                add ("Key", keyOf (pc));
            }
        }
        // level
        {
            AudioBuffer<float> b (1, n); b.copyFrom (0, 0, mono.data(), n);
            float lufs = -100, tp = -100;
            LoudnessMeter::measureBuffer (b, rate, lufs, tp);
            const float pk = Decibels::gainToDecibels (b.getMagnitude (0, 0, n), -100.0f);
            if (lufs > -70) add ("Level", String (lufs, 1) + " LUFS " + String (CharPointer_UTF8 ("\xc2\xb7 peaks ")) + String (pk, 1) + " dB");
        }
        add ("Sibilance", excess (voiceDb, targetDb, 4500, 10000));
        add ("Mud", excess (voiceDb, targetDb, 180, 800));
        // breaths: Max Breath's own detector over the whole take
        {
            maxdsp::BreathControl bc; bc.prepare (rate, 1024);
            std::vector<float> blk (1024);
            for (int i = 0; i < n; i += 1024)
            {
                const int m = jmin (1024, n - i);
                std::copy (mono.begin() + i, mono.begin() + i + m, blk.begin());
                float* ch[1] = { blk.data() };
                bc.process (ch, 1, m);
            }
            add ("Breaths", String (bc.breathsFound.load()));
        }
        return r;
    }

    // the Sibilance / Mud rows, from spectra learnt after analyse() (put before "Breaths")
    inline void addSpectrumRows (Result& r, const std::vector<float>& voiceDb, const std::vector<float>& targetDb)
    {
        StringArray order;
        for (auto& k : r.order) if (k != "Breaths") order.add (k);
        for (auto [k, lo, hi] : { std::tuple<const char*, double, double> { "Sibilance", 4500.0, 10000.0 }, { "Mud", 180.0, 800.0 } })
        {
            const auto v = excess (voiceDb, targetDb, lo, hi);
            if (v.isNotEmpty()) { r.rows.set (k, v); order.add (k); }
        }
        if (r.order.contains ("Breaths")) order.add ("Breaths");
        r.order = order;
    }
}
