#include "maxdsp/BreathControl.h"
#include "maxdsp/Finite.h"
#include <algorithm>
#include <cmath>

namespace maxdsp
{
    namespace { constexpr double pi = 3.14159265358979323846; inline double toDb (double p) { return 10.0 * std::log10 (p + 1e-12); } }

    void BreathControl::prepare (double sampleRate, int maxBlock)
    {
        (void) maxBlock;
        sr = sampleRate > 0 ? sampleRate : 44100.0;
        hop = std::max (16, (int) std::lround (0.005 * sr));
        win = std::max (hop * 2, (int) std::lround (0.030 * sr));
        lookahead = (int) std::lround (lookaheadSeconds * sr);
        dec = std::max (1, (int) std::lround (sr / 11025.0));
        const size_t n = (size_t) (lookahead + win + 4 * hop + 64);
        mono.assign ((size_t) win, 0.0f);
        delayL.assign (n, 0.0f); delayR.assign (n, 0.0f);
        target.assign (n, 1.0f); mask.assign (n, 0.0f);
        frame.assign ((size_t) win, 0.0f); decimated.assign ((size_t) (win / dec + 1), 0.0f);
        smoothCoef = std::exp (-1.0 / (0.006 * sr));             // 6 ms edges
        hpCoef = std::exp (-2.0 * pi * 70.0 / sr);
        historyStep = std::max (1, (int) std::lround (0.010 * sr));
        bridgeFrames = std::max (1, (int) std::lround (0.03 * sr / hop));
        reset();
    }

    void BreathControl::recall (double v, double f)
    {
        voiceHist.assign (260, 0.0); floorHist.assign (260, 0.0);
        auto bin = [&] (double db) { return (size_t) std::clamp ((int) ((db + 130.0) * 2.0), 0, 259); };
        voiceHist[bin (v)] = 2.0 * sr / hop; floorHist[bin (f)] = 1.0;       // (more than the second of singing that is asked for)
        voiceLevel = v; floorLevel = f; voiceSeen = true; learned = true; voiceDb = (float) v; floorDb = (float) f;
    }

    void BreathControl::reset()
    {
        const bool hold = ! settings.learn && settings.keep && voiceSeen; const double heldVoice = voiceLevel, heldFloor = floorLevel;
        std::fill (mono.begin(), mono.end(), 0.0f);
        std::fill (delayL.begin(), delayL.end(), 0.0f); std::fill (delayR.begin(), delayR.end(), 0.0f);
        std::fill (target.begin(), target.end(), 1.0f); std::fill (mask.begin(), mask.end(), 0.0f);
        written = 0; sinceHop = 0;
        voiceLevel = -100.0; floorLevel = -90.0; voiceSeen = false;
        voiceHist.assign (260, 0.0); floorHist.assign (260, 0.0);
        runStart = lastCandEnd = lastWritten = -1; runFrames = gapFrames = 0; runLevelSum = 0; runConfirmed = false; lastSungEnd = 0;
        smoothGain = 1.0; smoothMask = 0.0; hpX = hpY = 0.0; historyCount = 0; historyMin = 0.0; historyPk = 0.0; historyMk = 0.0; historySq = 0.0;
        outBreath = false; outBreathMin = 0.0; cutSum = 0.0; cutCount = 0;
        breathsFound = 0; avgCutDb = 0.0f; learned = false;
        for (int i = 0; i < historySize; ++i) { history[i] = 0.0f; historyPeak[i] = -100.0f; historyLevel[i] = -120.0f; historyMask[i] = 0.0f; }
        if (hold) recall (heldVoice, heldFloor);
    }

    void BreathControl::writeTarget (long long from, long long to, double g, double m)
    {
        from = std::max (from, written - lookahead);              // the output has not read these yet
        for (long long i = from; i < to; ++i) { target[ix (i)] = (float) g; mask[ix (i)] = (float) m; }
    }

    // periodicity of the last window (normalised autocorrelation, 70..800 Hz on a ~11 kHz copy) and the sibilant
    // measure of the offline detector: energy per Hz above 2 kHz against below it, in dB ("s" / "sh": 8 dB or more)
    bool BreathControl::frameVoiced (double& highLowDb)
    {
        const double k = 1.0 - std::exp (-2.0 * pi * 2000.0 / sr);
        double l1 = 0, l2 = 0, el = 0, eh = 0;
        for (int i = 0; i < win; ++i)
        {
            const double x = frame[(size_t) i];
            l1 += k * (x - l1); l2 += k * (l1 - l2);              // 2-pole low-pass at 2 kHz
            el += l2 * l2; eh += (x - l2) * (x - l2);
        }
        highLowDb = 10.0 * std::log10 ((eh / (sr * 0.5 - 2000.0) + 1e-20) / (el / 1930.0 + 1e-20));
        const int nd = win / dec;
        for (int k = 0; k < nd; ++k)
        {
            double s = 0; for (int j = 0; j < dec; ++j) s += frame[(size_t) (k * dec + j)];
            decimated[(size_t) k] = (float) (s / dec);
        }
        const double dsr = sr / dec;
        const int lo = std::max (2, (int) (dsr / 800.0)), hi = std::min (nd / 2, (int) (dsr / 70.0));
        double best = 0;
        for (int lag = lo; lag <= hi; ++lag)
        {
            double xy = 0, xx = 0, yy = 0;
            for (int k = 0; k + lag < nd; ++k)
            {
                const double a = decimated[(size_t) k], b = decimated[(size_t) (k + lag)];
                xy += a * b; xx += a * a; yy += b * b;
            }
            if (xx > 0 && yy > 0) best = std::max (best, xy / std::sqrt (xx * yy));
        }
        const double need = 0.75 - 0.35 * std::clamp (settings.sensitivity, 0.0, 1.0);   // 0.5 -> 0.575
        lastPeriodicity = best;
        return best > need;
    }

    void BreathControl::analyseFrame()
    {
        // the window = the last `win` input samples; its label goes to the middle hop
        const size_t w = (size_t) win, start = (size_t) (written % (long long) w);
        for (size_t i = 0; i < w; ++i) frame[i] = mono[(start + i) % w];
        double p = 0; for (auto v : frame) p += (double) v * v;
        const double lvl = toDb (p / (double) w);
        levelDb = (float) lvl;
        double bright = 0;
        // a pitch found far under the singing (35 dB or more) is a breath's or the room's hum, not a sung note
        const bool periodic = frameVoiced (bright);
        const bool voiced = periodic && lvl > (voiceSeen ? voiceLevel - 35.0 : -60.0);
        const long long b = written - win / 2 + hop / 2, a = b - hop;

        // the song's levels, as the offline detector takes them, from what has been heard (slowly forgotten, ~60 s):
        // the floor = the quiet tenth of the unsung frames (digital silence left out), the voice = the median sung frame
        if (settings.learn || ! voiceSeen) addToHistogram (voiced ? voiceHist : floorHist, lvl);
        voiceSeen = voiceWeight() >= 1.0 / (hop / sr);                // a second of singing heard
        if (voiceSeen) voiceLevel = percentile (voiceHist, 0.5);
        floorLevel = percentile (floorHist, 0.1, -90.0);
        // a vocal with nothing but silence between its phrases has no room to measure (its quiet tenth would be the
        // breaths themselves): the floor is then taken as 40 dB under the singing
        if (voiceSeen) floorLevel = std::min (floorLevel, voiceLevel - 40.0);
        voiceDb = (float) voiceLevel; floorDb = (float) floorLevel; learned = voiceSeen;
        // before a second of singing has been heard (the breath before the first line): a usual vocal level is assumed
        const double voiceNow = voiceSeen ? voiceLevel : assumedVoiceDb;
        if (! voiceSeen) floorLevel = std::min (floorLevel, voiceNow - 40.0);

        // an "s" / "sh" is bright and loud; a quiet bright hiss between phrases is a breath's air
        const bool sibilant = bright >= 8.0 && lvl > voiceNow - sibilantWithinDb;
        // loud (near the singing): a consonant or a note's attack, which ends a breath
        const bool loud = lvl > voiceNow - minPeakBelowVoiceDb;
        const bool cand = ! voiced && ! sibilant && ! loud && lvl >= floorLevel + aboveFloorDb;
        // a faint pitch inside a breath (a hum, the throat) does not end it; a sung note does
        const bool sung = voiced && lvl > voiceNow - 20.0;
        // nothing before this is pre-rolled into: a loud frame, or any pitched one (a note's fading tail - the
        // independent test, 2026-11-08, found the pre-roll taking the last 10-20 ms of the note before down)
        if (sung || (lvl > voiceNow - minPeakBelowVoiceDb) || (periodic && lvl > voiceNow - 30.0)) lastSungEnd = b + hop;
        if (cand && runStart == -2) return;                          // a run that went on too long: wait for a break
        if (cand)
        {
            if (runStart < 0) { runStart = a; runFrames = 0; runLevelSum = 0; runPeak = -200.0; runBrightSum = 0; runPerSum = 0; runConfirmed = false; lastWritten = a; }
            ++runFrames; gapFrames = 0; runLevelSum += lvl; runBrightSum += bright; runPerSum += lastPeriodicity; if (runFrames > win / hop) runPeak = std::max (runPeak, lvl);   // (the first window still overlaps the note before)
            lastCandEnd = b;
            const double below = voiceNow - runLevelSum / runFrames;
            const double cut = std::clamp (std::max (settings.reduceDb, settings.underDb - below), 0.0, maxCutDb);
            const double gDb = -cut;
            const double g = std::pow (10.0, gDb / 20.0);
            if ((double) (b - runStart) > maxBreathSeconds * sr)
            {
                // not a breath (a breath is under 0.9 s): what is already set stays, nothing more is taken down
                runStart = -2; runConfirmed = false; inBreath = false;
                return;
            }
            if (! runConfirmed && (double) (b - runStart) >= minBreathSeconds * sr && below >= minBelowVoiceDb
                && voiceNow - runPeak >= minPeakBelowVoiceDb        // a consonant's burst comes near the singing
                && runBrightSum / runFrames >= minBreathBrightDb)   // a dull, humming tail after a note is not a breath
            {
                runConfirmed = true; breathsFound = breathsFound + 1;
                // back-filled from the breath's start - and a little before it: a breath swells in from below the
                // level that starts a run (the user's marks, 2026-11-08: the first 50-300 ms were heard uncut). How far
                // back is bounded by the look-ahead: a breath is confirmed 0.15 s after it starts and only what has not
                // gone out yet can be changed - about 35 ms (measured by the independent test)
                runStart = std::max (runStart - (long long) (preRollSeconds * sr), lastSungEnd);
                writeTarget (runStart, b, g, 1.0);
            }
            else if (runConfirmed) writeTarget (runStart, b, g, 1.0);   // the whole run follows its running mean
            inBreath = runConfirmed;
        }
        else if (runStart != -1)
        {
            ++gapFrames;
            if (runStart == -2) { runStart = -1; return; }
            if (sung || sibilant || loud || gapFrames > (voiced ? 3 * bridgeFrames : bridgeFrames))
            {
                // the run is over; before an onset (a note, an "s", a consonant) a window's length goes back to 1: the
                // rise into the word is already in those frames (independent test 2026-11-08: the first 20-50 ms of
                // a word after a breath were cut)
                const bool onset = sung || sibilant || loud;
                if (runConfirmed) writeTarget (std::max (runStart, lastCandEnd - (onset ? win + hop : 0)), b, 1.0, 0.0);
                runStart = -1; runConfirmed = false; inBreath = false;
            }
            else if (runConfirmed) writeTarget (lastCandEnd, b, target[ix (lastCandEnd - 1)], 1.0);
        }
    }

    void BreathControl::addToHistogram (std::vector<double>& h, double db)
    {
        const double forget = std::exp (-(double) hop / sr / 60.0);
        for (auto& v : h) v *= forget;
        if (db < -100.0) return;                                      // digital silence / an edited-out gap
        h[(size_t) std::clamp ((int) ((db + 130.0) * 2.0), 0, (int) h.size() - 1)] += 1.0;
    }

    double BreathControl::percentile (const std::vector<double>& h, double q, double empty) const
    {
        double t = 0; for (auto v : h) t += v;
        if (t <= 0) return empty;
        double c = 0;
        for (size_t i = 0; i < h.size(); ++i) { c += h[i]; if (c >= q * t) return -130.0 + ((double) i + 0.5) / 2.0; }
        return 0.0;
    }

    double BreathControl::voiceWeight() const { double t = 0; for (auto v : voiceHist) t += v; return t; }

    void BreathControl::process (float* const* ch, int numChannels, int numSamples)
    {
        if (numChannels <= 0 || ch == nullptr || target.empty()) return;
        const bool stereo = numChannels > 1;
        silenceBadSamples (ch, stereo ? 2 : 1, numSamples);
        const double c = smoothCoef;
        for (int i = 0; i < numSamples; ++i)
        {
            const float l = ch[0][i], r = stereo ? ch[1][i] : l;
            // mono, high-passed at 70 Hz (rumble is not a breath)
            const double x = 0.5 * ((double) l + r);
            hpY = hpCoef * (hpY + x - hpX); hpX = x;
            mono[(size_t) (written % (long long) win)] = (float) hpY;
            delayL[ix (written)] = l; delayR[ix (written)] = r;
            ++written;
            if (++sinceHop >= hop) { sinceHop = 0; if (written >= win) analyseFrame(); }

            const long long o = written - 1 - lookahead;           // the sample that goes out now
            double g = 1.0, m = 0.0, ol = 0.0, orr = 0.0;
            if (o >= 0)
            {
                const size_t k = ix (o);
                g = target[k]; m = mask[k]; ol = delayL[k]; orr = delayR[k];
                target[k] = 1.0f; mask[k] = 0.0f;                    // the slot is reused later
            }
            smoothGain = g + c * (smoothGain - g);
            smoothMask = m + c * (smoothMask - m);
            const double a = settings.listen ? smoothMask : smoothGain;
            ch[0][i] = (float) (ol * a);
            if (stereo) ch[1][i] = (float) (orr * a);
            const double gDbNow = 20.0 * std::log10 (std::max (smoothGain, 1e-6));
            historyMin = std::min (historyMin, gDbNow);
            historyPk = std::max (historyPk, std::max (std::abs (ol), std::abs (orr)));
            historySq += 0.5 * (ol * ol + orr * orr);
            historyMk = std::max (historyMk, smoothMask);
            // each breath heard: its deepest cut, for the mean
            if (smoothMask > 0.5) { if (! outBreath) { outBreath = true; outBreathMin = 0.0; } outBreathMin = std::min (outBreathMin, gDbNow); }
            else if (outBreath) { outBreath = false; cutSum += outBreathMin; ++cutCount; avgCutDb = (float) (cutSum / cutCount); }
            if (++historyCount >= historyStep)
            {
                const int p = historyPos.load();
                history[p].store ((float) historyMin);
                historyPeak[p].store ((float) (20.0 * std::log10 (std::max (historyPk, 1e-5))));
                historyLevel[p].store ((float) (10.0 * std::log10 (historySq / historyStep + 1e-12)));
                historyMask[p].store ((float) historyMk);
                historyPos.store ((p + 1) % historySize);
                historyCount = 0; historyMin = 0.0; historyPk = 0.0; historyMk = 0.0; historySq = 0.0;
            }
        }
        for (int c2 = 2; c2 < numChannels; ++c2) for (int i = 0; i < numSamples; ++i) ch[c2][i] = 0.0f;
        gainDb = (float) (20.0 * std::log10 (std::max (smoothGain, 1e-6)));
    }
}
