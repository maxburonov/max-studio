#pragma once
// included from Main.cpp (after Tools.h, TempoEdit.h, Warp.h, SettingsWindow.h)
#include "maxdsp/BeatTrack.h"

//==============================================================================
// Grid to Audio (user 2026-11-19 00:39 / 00:51, design/grid_to_audio.png, the window design/grid_to_audio_window.png):
// a recording played without a click keeps its audio as it is; the project's grid moves onto it - every line (a bar, a
// beat, an 8th or a 16th) onto its hit, a tempo point at each line, so a limping (uneven) rhythm stays limping and MIDI
// written or quantized on the grid follows the player.
// The beats (user 2026-11-19 01:16 - 01:30: the first version's line-by-line search gave 45 - 202 BPM on a 105 BPM loop;
// the second wobbled +-20 ms; the third - "zo'r"): maxdsp::beat::placeBeats - a DP beat tracker for the shape, one steady
// tempo from the sharpest fold when the playing is steady, every line onto its hit within +-35 ms. 8ths / 16ths: the
// beat split evenly, each inner line onto its hit (the limp stays). "Follow" below 100 % pulls the lines a part of the
// way only (a smoother tempo).
// By hand (user 2026-11-19 01:31 "surib qo'yish ... zoom ham ... algoritm adashsa"): in the window's picture a line can be
// dragged, Alt+click puts the nearest line onto the nearest hit, double-click puts a line back, right-click makes a line
// a bar's first beat; zoom with Cmd+wheel / pinch / the buttons. After Apply: "Grid Line to Playhead" (Ctrl+Shift+G).
namespace GridToAudio
{
    enum Lines { beatsL = 0, barsL, eighthsL, sixteenthsL };
    enum Downbeat { firstHit = 0, lowEnd, atPlayhead };

    struct Options
    {
        int lines = beatsL;
        double follow = 1.0;          // 0..1
        int downbeat = firstHit;
        int downbeatBeat = -1;        // a beat chosen by hand (right-click a line), or -1
    };

    // the clip once: its audio (as it plays: the offset, the speed, reversed), the beats, the hits, a picture
    struct Analysis
    {
        String error, clipName;
        double clipStart = 0, clipLen = 0;          // the timeline (seconds)
        int beatsPerBar = 4;                        // the beats the tracker finds in a bar (6/8: 2 dotted beats)
        int num = 4, den = 4;                       // the project's time signature
        int tsPerBeat = 1;                          // the signature's beats in one found beat (6/8, 9/8, 12/8: 3 eighths)
        maxdsp::beat::Beats beats;                  // seconds from the clip's start (the timeline's)
        maxdsp::beat::Envelope fine;                // its times in the audio's seconds (x speed = the timeline's)
        float strong = 0;                           // a hit: the fine envelope over this
        double speed = 1;
        std::vector<double> hits;                   // the timeline seconds from the clip's start
        int lowDown = 0;                            // the beat-of-bar with the most low end
        bool endLine = false;                       // the last beat is the clip's end (a loop)

        double toTimeline (double audioSec) const { return audioSec / speed; }
    };

    // the clip's audio, mono (the channels averaged), as the clip plays it
    inline bool readClipMono (te::WaveAudioClip& c, std::vector<float>& out, double& rate)
    {
        auto f = c.getOriginalFile();
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) return false;
        rate = reader->sampleRate;
        auto pos = c.getPosition();
        auto speed = Tools::fileRate (c);           // (2026-12-26, c10-6: also of a clip that follows the tempo)
        auto start = (int64) (pos.getOffset().inSeconds() * speed * rate);
        auto len = (int64) (pos.getLength().inSeconds() * speed * rate);
        const bool reversed = c.getIsReversed();
        if (reversed) start = jmax ((int64) 0, reader->lengthInSamples - start - len);
        len = jmin (len, reader->lengthInSamples - start);
        if (len <= 0 || len > (int64) 1 << 31) return false;
        AudioBuffer<float> buf ((int) jmax (1u, reader->numChannels), (int) len);
        reader->read (&buf, 0, (int) len, start, true, true);
        out.assign ((size_t) len, 0.0f);
        const float g = 1.0f / (float) buf.getNumChannels();
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            auto* d = buf.getReadPointer (ch);
            for (int i = 0; i < (int) len; ++i) out[(size_t) i] += g * d[i];
        }
        if (reversed) std::reverse (out.begin(), out.end());
        return true;
    }

    inline int beatsPerBar (te::Edit& e) { auto* s = e.tempoSequence.getTimeSig (0); return s != nullptr ? jmax (1, s->numerator.get()) : 4; }

    inline std::shared_ptr<Analysis> analyse (te::Edit& e, te::WaveAudioClip& c)
    {
        auto a = std::make_shared<Analysis>();
        a->clipName = c.getName();
        a->clipStart = c.getPosition().getStart().inSeconds();
        a->clipLen = c.getPosition().getLength().inSeconds();
        a->speed = Tools::fileRate (c);
        {
            auto* sig = e.tempoSequence.getTimeSig (0);
            a->num = sig != nullptr ? jmax (1, sig->numerator.get()) : 4; a->den = sig != nullptr ? jmax (1, sig->denominator.get()) : 4;
            // a compound signature (6/8, 9/8, 12/8): the felt beat is a dotted quarter = 3 eighths (user 2026-11-19 02:47:
            // an Azerbaijani 6/8 limping loop); else the signature's own beat
            const bool compound = a->den == 8 && a->num % 3 == 0 && a->num >= 6;
            a->tsPerBeat = compound ? 3 : 1;
            a->beatsPerBar = jmax (1, a->num / a->tsPerBeat);
        }
        std::vector<float> x; double rate = 0;
        if (! readClipMono (c, x, rate) || rate <= 0) { a->error = "cannot read " + c.getName(); return a; }
        if ((double) x.size() / rate < 3.0) { a->error = c.getName() + " is too short (3 s at least)"; return a; }
        // the clip's own tempo, when known, is where the search starts (else ~120 BPM: a weak pull)
        auto info = Warp::analyse (e.engine, c.getOriginalFile());
        const double prefer = info.bpm > 0 ? 60.0 / info.bpm : 0.0;
        a->beats = maxdsp::beat::placeBeats (x.data(), x.size(), rate, prefer);
        if (a->beats.beats.size() < 4) { a->error = "not enough beats found in " + c.getName(); return a; }
        a->lowDown = maxdsp::beat::lowEndDownbeat (x.data(), x.size(), rate, a->beats.beats, a->beatsPerBar);
        a->fine = maxdsp::beat::fineEnvelope (x.data(), x.size(), rate);
        a->strong = maxdsp::beat::percentile (a->fine, maxdsp::beat::hitPercentile);
        // the beats are in the audio's seconds: on the timeline / speed
        for (auto* v : { &a->beats.beats, &a->beats.backbone }) for (auto& t : *v) t = a->toTimeline (t);
        // the clip's end where the next beat is due (a loop cut on its bar - user 2026-11-19 02:37: "at the loop's end a
        // small difference was left"): a last line there, so the repeat starts on a line
        {
            auto& B = a->beats.beats; auto& K = a->beats.backbone;
            const double P = a->beats.periodSec / a->speed, gap = a->clipLen - B.back();
            if (P > 0 && gap > 0.75 * P && gap < 1.25 * P) { B.push_back (a->clipLen); K.push_back (a->clipLen); a->endLine = true; }
        }
        // the hits for the picture: peaks of the fine envelope over the strong level; of two within 40 ms the stronger
        const auto& v = a->fine.v;
        std::vector<float> hv;
        for (size_t i = 1; i + 1 < v.size(); ++i)
            if (v[i] > a->strong && v[i] >= v[i - 1] && v[i] >= v[i + 1])
            {
                const double t = a->toTimeline (a->fine.timeOf ((double) i));
                if (a->hits.empty() || t - a->hits.back() > 0.04) { a->hits.push_back (t); hv.push_back (v[i]); }
                else if (v[i] > hv.back()) { a->hits.back() = t; hv.back() = v[i]; }
            }
        return a;
    }

    // the lines as they would be written (the timeline seconds from the clip's start), and which of them start bars
    struct Layout
    {
        std::vector<double> t, found;      // t: with the hand moves; found: as the algorithm put them
        std::vector<char> bar;             // 1 = a bar's first line
        double stepBeats = 1;              // one line, in the time signature's beats
        int firstBeat = 0;                 // the beat (in Analysis::beats) the first line sits on
    };

    // the beat the first downbeat sits on
    inline int downbeatIndex (const Analysis& a, const Options& o, double playheadFromClip)
    {
        const auto& b = a.beats.beats;
        if (o.downbeatBeat >= 0 && o.downbeatBeat < (int) b.size()) return o.downbeatBeat;
        if (o.downbeat == lowEnd) return jlimit (0, (int) b.size() - 1, a.lowDown);
        if (o.downbeat == atPlayhead)
        {
            int best = 0; for (int i = 1; i < (int) b.size(); ++i) if (std::abs (b[(size_t) i] - playheadFromClip) < std::abs (b[(size_t) best] - playheadFromClip)) best = i;
            return best;
        }
        return 0;
    }

    inline Layout lay (const Analysis& a, const Options& o, double playheadFromClip)
    {
        Layout L;
        const auto& B = a.beats.beats; const auto& K = a.beats.backbone;
        if (B.size() < 2) return L;
        const int d = downbeatIndex (a, o, playheadFromClip);
        L.firstBeat = d;
        const int bpb = a.beatsPerBar, per = a.tsPerBeat;
        // the beats from the downbeat on, Follow between the steady / DP backbone and the hits
        std::vector<double> beats;
        for (size_t i = (size_t) d; i < B.size(); ++i) beats.push_back (K[i] + o.follow * (B[i] - K[i]));
        // the lines in parts of a found beat: in 4/4 beats = 1, 8ths = 2, 16ths = 4; in 6/8 (a dotted beat) the
        // eighths = 3, the 16ths = 6; a bar = every bpb beats. One line = stepBeats of the signature's beats.
        const int parts = o.lines == barsL ? 1 : o.lines == sixteenthsL ? (per == 3 ? 6 : 4) : o.lines == eighthsL ? (per == 3 ? 3 : 2) : per;
        if (o.lines == barsL)
        {
            L.stepBeats = a.num;
            for (size_t i = 0; i < beats.size(); i += (size_t) bpb) { L.found.push_back (beats[i]); L.bar.push_back (1); }
        }
        else if (parts > 1)
        {
            L.stepBeats = (double) per / parts;
            // the hits are in the audio's time: split there, then back to the timeline. An inner line looks for its hit
            // up to 45 % of its piece away (a limping 6/8 eighth sits ~40 ms off the even split at 105)
            std::vector<double> au; for (auto t : beats) au.push_back (t * a.speed);
            auto sub = maxdsp::beat::subdivide (a.fine, au, parts, 0.10, a.strong);
            for (size_t i = 0; i < sub.size(); ++i)
            {
                double t = a.toTimeline (sub[i]);
                if (i % (size_t) parts != 0)       // Follow: an inner line between the even split and its hit
                {
                    const size_t k = i / (size_t) parts;
                    const double even = beats[k] + (beats[jmin (k + 1, beats.size() - 1)] - beats[k]) * (double) (i % (size_t) parts) / parts;
                    t = even + o.follow * (t - even);
                }
                L.found.push_back (t);
                L.bar.push_back ((char) (i % (size_t) (parts * bpb) == 0));
            }
        }
        else
        {
            L.stepBeats = 1;
            for (size_t i = 0; i < beats.size(); ++i) { L.found.push_back (beats[i]); L.bar.push_back ((char) (i % (size_t) bpb == 0)); }
        }
        L.t = L.found;
        return L;
    }

    // the tempo value for a beat this long (the engine's beat: the time signature's note, or always a quarter)
    inline double bpmFor (te::Edit& e, double secondsPerBeat)
    {
        auto* sig = e.tempoSequence.getTimeSig (0);
        const int den = sig != nullptr ? sig->denominator.get() : 4;
        return e.engine.getEngineBehaviour().lengthOfOneBeatDependsOnTimeSignature() ? 240.0 / (den * secondsPerBeat) : 60.0 / secondsPerBeat;
    }

    // a tempo point at this beat (the one there, or a new one) gets this bpm
    inline void tempoAt (te::TempoSequence& ts, double beat, double bpm)
    {
        bpm = jlimit (te::TempoSetting::minBPM, te::TempoSetting::maxBPM, bpm);     // the engine's own limits (20 - 300)
        for (int i = 0; i < ts.getNumTempos(); ++i)
            if (auto* t = ts.getTempo (i); t != nullptr && std::abs (t->getStartBeat().inBeats() - beat) < 1.0e-6) { t->set (t->getStartBeat(), bpm, 1.0f, false); return; }
        ts.insertTempo (te::BeatPosition::fromBeats (beat), bpm, 1.0f);      // (2026-12-24) 1 = holds to the next point; 0 was a ramp, so the lines missed the hits
    }

    // the line's length in the time signature's beats -> as a whole-note fraction (for Grid Line to Playhead)
    inline double lineWholeFor (te::Edit& e, double stepBeats)
    {
        auto* sig = e.tempoSequence.getTimeSig (0);
        return stepBeats / (sig != nullptr ? sig->denominator.get() : 4);
    }

    // the first downbeat's beat on the project's grid: the bar it is in now (bar 1 cannot start after 0)
    inline double firstBarBeat (te::Edit& e, double absTime)
    {
        auto& ts = e.tempoSequence;
        const double bpb = beatsPerBar (e);
        double b0 = std::round (ts.toBeats (te::TimePosition::fromSeconds (absTime)).inBeats() / bpb) * bpb;
        if (b0 < bpb && absTime > 0.05) b0 = bpb;
        return b0;
    }

    struct Result { String error, note; int lines = 0; double minBpm = 0, maxBpm = 0; };

    // writes the lines (the timeline seconds from the clip's start); the caller begins the undo step.
    // Before the first downbeat (user 2026-11-19 02:24: Apply set the tempo to 300 - the old rule squeezed a whole bar
    // into the 0.6 s before a loop's first line):
    //  - when the bar before keeps a sane tempo (2/3 .. 3/2 of the found one), it simply reaches the downbeat in time
    //    (the bars before it keep their tempo);
    //  - else, a downbeat a bar or more from the start: whole bars from the start at the tempo that lands on it;
    //  - else (less than half a bar): a short pickup bar (n/den) of the beats that fit, then the signature again;
    //  - a downbeat right at the start (under half a beat): the grid starts there (the first line at 0).
    inline Result apply (te::Edit& e, te::WaveAudioClip& c, const Analysis& a, const Layout& L)
    {
        Result r;
        if (L.t.size() < 2) { r.error = "too few lines"; return r; }
        auto& ts = e.tempoSequence;
        std::vector<double> lines; for (auto t : L.t) lines.push_back (a.clipStart + t);
        const double step = L.stepBeats;
        const int bpb = beatsPerBar (e);
        auto* sig0 = ts.getTimeSig (0);
        const int den = sig0 != nullptr ? sig0->denominator.get() : 4;
        // the found beat (seconds per time-signature beat), from the lines' median spacing
        std::vector<double> gaps; for (size_t i = 0; i + 1 < lines.size(); ++i) gaps.push_back ((lines[i + 1] - lines[i]) / step);
        std::nth_element (gaps.begin(), gaps.begin() + (long) (gaps.size() / 2), gaps.end());
        const double beatSec = gaps[gaps.size() / 2], foundBpm = bpmFor (e, beatSec);
        const double t0 = lines.front();
        auto sane = [foundBpm] (double bpm) { return bpm > foundBpm / 1.5 && bpm < foundBpm * 1.5; };

        // where the first downbeat goes, and what comes before it
        double b0 = firstBarBeat (e, t0), prevBeat = jmax (0.0, b0 - bpb);
        int pickup = 0;                 // beats in a short first bar (0 = none)
        bool fromZero = false;          // the tempo before the downbeat set from the start
        {
            const double prevTime = ts.toTime (te::BeatPosition::fromBeats (prevBeat)).inSeconds();
            const bool barBeforeOk = b0 > prevBeat && t0 > prevTime + 0.01 && sane (bpmFor (e, (t0 - prevTime) / (b0 - prevBeat)));
            if (! barBeforeOk)
            {
                fromZero = true;
                const double bars = std::floor (t0 / (beatSec * bpb) + 0.5);
                if (bars >= 1) { b0 = bars * bpb; prevBeat = 0; }
                else
                {
                    const int n = (int) std::floor (t0 / beatSec + 0.5);
                    if (n >= 1 && ts.getNumTimeSigs() == 1) { pickup = n; b0 = n; prevBeat = 0; }
                    else if (n >= 1) { b0 = bpb; prevBeat = 0; r.note = "the bar before the downbeat is short (the project has other time signatures)"; }
                    else
                    {
                        b0 = 0; prevBeat = 0;
                        lines.front() = 0.0;        // the first line at the project start
                        r.note = "the first line is at the project start (the hit is " + String (roundToInt (t0 * 1000.0)) + " ms after it)";
                    }
                }
            }
        }
        Tools::stopFollowing (c);                     // the audio stays as it was played: the grid moves, not the clip
        TempoEdit::change (e, [&]
        {
            const double endBeat = b0 + step * (double) (lines.size() - 1);
            const double prevTime = fromZero ? 0.0 : ts.toTime (te::BeatPosition::fromBeats (prevBeat)).inSeconds();
            // (2026-12-26, main-13) the song's own tempo changes after the recording stay on their bars
            struct Later { double beat, bpm; float curve; var steps; };
            std::vector<Later> later;
            int gone = 0;
            const double endBpm = ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (endBeat)));       // (the song's own tempo there)
            for (int i = 1; i < ts.getNumTempos(); ++i)
                if (auto* t = ts.getTempo (i); t != nullptr && t->getStartTime().inSeconds() > lines.back() + 1.0e-3)
                {
                    if (t->getStartBeat().inBeats() > endBeat + 1.0e-3 && pickup == 0) later.push_back ({ t->getStartBeat().inBeats(), t->getBpm(), t->getCurve(), t->state["maxRampSteps"] });
                    else ++gone;
                }
            if (gone > 0) r.note << (r.note.isNotEmpty() ? "; " : "") << String (gone) << (gone == 1 ? " later tempo change was" : " later tempo changes were") << " removed";
            ts.removeTemposBetween ({ te::TimePosition::fromSeconds (prevTime + 1.0e-4), te::TimePosition::fromSeconds (1.0e7) }, false);
            for (auto& t : later)
                if (auto p = ts.insertTempo (te::BeatPosition::fromBeats (t.beat), t.bpm, t.curve); p != nullptr && ! t.steps.isVoid())
                    p->state.setProperty ("maxRampSteps", t.steps, &e.getUndoManager());         // (app10-4)
            if (pickup > 0)
            {
                ts.getTimeSig (0)->setStringTimeSig (String (pickup) + "/" + String (den));
                if (auto ns = ts.insertTimeSig (te::BeatPosition::fromBeats ((double) pickup))) ns->setStringTimeSig (String (bpb) + "/" + String (den));
            }
            if (b0 > prevBeat && lines.front() > prevTime + 0.01) tempoAt (ts, prevBeat, bpmFor (e, (lines.front() - prevTime) / (b0 - prevBeat)));
            for (size_t i = 0; i + 1 < lines.size(); ++i)
                tempoAt (ts, b0 + step * (double) i, bpmFor (e, (lines[i + 1] - lines[i]) / step));
            // after the recording: the average of its last bar (main-13: a song with a tempo map goes on with its own)
            const size_t k = (size_t) jmin ((double) lines.size() - 1, jmax (1.0, bpb / step));
            tempoAt (ts, endBeat, ! later.empty() ? endBpm : bpmFor (e, (lines.back() - lines[lines.size() - 1 - k]) / (step * (double) k)));
        });
        r.lines = (int) lines.size();
        r.minBpm = 1.0e9;
        for (size_t i = 0; i + 1 < lines.size(); ++i)
        {
            const double bpm = bpmFor (e, (lines[i + 1] - lines[i]) / step);
            r.minBpm = jmin (r.minBpm, bpm); r.maxBpm = jmax (r.maxBpm, bpm);
        }
        return r;
    }

    // the line nearest the playhead (of this step) moves onto the playhead; the lines before and after stay
    inline String lineToPlayhead (te::Edit& e, double lineWhole)
    {
        if (e.getTransport().isRecording()) return "stop the recording first";       // (2026-12-26, app-1-16)
        auto& ts = e.tempoSequence;
        auto* sig = ts.getTimeSig (0);
        const double step = lineWhole * (sig != nullptr ? sig->denominator.get() : 4);
        const double t = e.getTransport().getPosition().inSeconds();
        const double b = std::round (ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats() / step) * step;
        if (b - step < 0) return "the first line cannot move";
        const double ta = ts.toTime (te::BeatPosition::fromBeats (b - step)).inSeconds(), tc = ts.toTime (te::BeatPosition::fromBeats (b + step)).inSeconds();
        if (t <= ta + 0.01 || t >= tc - 0.01) return "the playhead is too near the next line";
        const double after = ts.getTempoAt (te::BeatPosition::fromBeats (b + step)).getBpm();
        TempoEdit::change (e, [&]
        {
            // (points between the three lines would bend the two parts)
            ts.removeTemposBetween ({ te::TimePosition::fromSeconds (ta + 1.0e-4), te::TimePosition::fromSeconds (tc - 1.0e-4) }, false);
            tempoAt (ts, b - step, bpmFor (e, (t - ta) / step));
            tempoAt (ts, b, bpmFor (e, (tc - t) / step));
            tempoAt (ts, b + step, after);
        });
        return {};
    }

    // hand moves are kept by the found place of the line they moved (so a change of Follow keeps the ones still there)
    struct HandMoves
    {
        std::vector<std::pair<double, double>> m;     // found -> moved
        void applyTo (Layout& L) const
        {
            for (size_t i = 0; i < L.found.size(); ++i)
                for (auto& [f, to] : m) if (std::abs (f - L.found[i]) < 0.0015) L.t[i] = to;
        }
        void set (double found, double to)
        {
            for (auto& [f, t] : m) if (std::abs (f - found) < 0.0015) { t = to; return; }
            m.push_back ({ found, to });
        }
        void erase (double found) { m.erase (std::remove_if (m.begin(), m.end(), [found] (auto& p) { return std::abs (p.first - found) < 0.0015; }), m.end()); }
        int count (const Layout& L) const { int n = 0; for (size_t i = 0; i < L.t.size(); ++i) if (L.t[i] != L.found[i]) ++n; return n; }
    };

    //==========================================================================
    // the picture: the clip's waveform, the hits (red ticks), the lines (bars brighter, moved by hand orange)
    class Preview : public Component, private ScrollBar::Listener
    {
    public:
        std::function<void (double found, double to)> onMove;          // to < 0: back to the found place
        std::function<void (int lineIndex)> onMakeDownbeat;
        std::function<void()> onZoom;
        std::function<int (int lineIndex)> barNumber;                  // the bar number a bar line will get

        std::function<void (double fromClip)> onSetPlayhead;            // a click in the ruler

        const Analysis* a = nullptr;
        const Layout* L = nullptr;
        te::Clip::Ptr clip;                                            // the house waveform (as in the arrange)
        double playhead = -1;                                          // from the clip's start; < 0 = not shown
        bool playing = false;

        // while playing: the playhead stays in view (the view pages on, as the arrange does)
        void setPlayhead (double t, bool isPlaying)
        {
            const bool moved = std::abs (t - playhead) > 1.0e-4 || isPlaying != playing;
            playhead = t; playing = isPlaying;
            if (playing && (t < viewStart || t > viewStart + viewLen * 0.98)) { viewStart = t - viewLen * 0.05; update(); return; }
            if (moved) repaint();
        }

        Preview() { addAndMakeVisible (bar); bar.setAutoHide (false); bar.addListener (this); setRepaintsOnMouseActivity (true); }

        void fit() { if (a != nullptr) { viewStart = 0; viewLen = jmax (0.5, a->clipLen); } update(); }
        void zoomBy (double f, double aroundX = -1)
        {
            if (a == nullptr) return;
            const double c = aroundX >= 0 ? timeAt ((float) aroundX) : viewStart + viewLen * 0.5;
            const double rel = (c - viewStart) / viewLen;
            viewLen = jlimit (0.25, jmax (0.5, a->clipLen), viewLen / f);
            viewStart = c - rel * viewLen;
            update();
        }
        String zoomText() const
        {
            if (a == nullptr || a->beats.periodSec <= 0) return {};
            const double bars = viewLen / (a->beats.periodSec / a->speed * a->beatsPerBar);
            return "zoom: " + (bars >= 1.5 ? String (roundToInt (bars)) + " bars" : String (roundToInt (bars * a->beatsPerBar)) + " beats");
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colour (0xff171717)); g.fillRoundedRectangle (r, 9.0f);
            g.setColour (P().line2); g.drawRoundedRectangle (r.reduced (0.5f), 9.0f, 1.0f);
            g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (r.withHeight (26.0f), 9.0f); g.fillRect (r.withHeight (10.0f).withY (16.0f));
            if (a == nullptr || L == nullptr) return;
            const auto wave = waveArea();
            drawClip (g, wave);
            // the hits
            g.setColour (Colour (0xffff3b4f).withAlpha (0.9f));
            const float hy = wave.getBottom() + 5.0f;
            for (auto h : a->hits) { const float x = xAt (h); if (x >= wave.getX() && x <= wave.getRight()) g.fillRect (x - 0.6f, hy, 1.2f, 8.0f); }
            // the lines
            for (size_t i = 0; i < L->t.size(); ++i)
            {
                const float x = xAt (L->t[i]);
                if (x < wave.getX() - 1 || x > wave.getRight() + 1) continue;
                const bool moved = L->t[i] != L->found[i], isBar = L->bar[i] != 0, hot = (int) i == hover || (int) i == dragging;
                const Colour c = moved ? Colour (0xffff7a45) : (isBar ? Colour (0xff3d9bff) : Colour (0xff3d9bff).withAlpha (0.55f));
                g.setColour (hot ? c.withAlpha (1.0f).brighter (0.4f) : c);
                g.fillRect (x - (moved || hot ? 1.2f : (isBar ? 0.9f : 0.5f)), 22.0f, moved || hot ? 2.4f : (isBar ? 1.8f : 1.0f), wave.getBottom() - 22.0f);
                if (isBar && barNumber)
                {
                    g.setColour (Colour (0xff8fc2ff)); g.setFont (FontOptions (11.0f));
                    g.drawText (String (barNumber ((int) i)), (int) x + 4, 6, 40, 14, Justification::centredLeft);
                }
                if (moved)
                {
                    Path p; p.addTriangle (x - 6, 28, x + 6, 28, x, 35); g.setColour (Colour (0xffff7a45)); g.fillPath (p);
                }
            }
            // the playhead
            if (playhead >= 0)
            {
                const float x = xAt (playhead);
                if (x >= wave.getX() && x <= wave.getRight())
                {
                    g.setColour (Colours::white.withAlpha (0.95f)); g.fillRect (x - 0.75f, 4.0f, 1.5f, wave.getBottom() - 4.0f);
                    Path p; p.addTriangle (x - 5, 4, x + 5, 4, x, 11); g.fillPath (p);
                }
            }
            // the moved line's note
            const int n = dragging >= 0 ? dragging : hover;
            if (n >= 0 && n < (int) L->t.size() && L->t[(size_t) n] != L->found[(size_t) n])
            {
                const float x = xAt (L->t[(size_t) n]);
                auto box = Rectangle<float> (x + 8, 40, 160, 40);
                if (box.getRight() > wave.getRight()) box.setX (x - 168);
                g.setColour (Colour (0xff2a1840)); g.fillRoundedRectangle (box, 6.0f);
                g.setColour (Colour (0xffff7a45)); g.drawRoundedRectangle (box.reduced (0.5f), 6.0f, 1.0f);
                const double ms = (L->t[(size_t) n] - L->found[(size_t) n]) * 1000.0;
                g.setColour (Colour (0xffe9d5ff)); g.setFont (FontOptions (11.0f));
                g.drawText ("moved by hand " + String (ms >= 0 ? "+" : "") + String (roundToInt (ms)) + " ms", box.reduced (8, 4).removeFromTop (16).toNearestInt(), Justification::centredLeft);
                g.setColour (Colour (0xffbfa3e0));
                g.drawText ("double-click: back", box.reduced (8, 4).removeFromBottom (16).toNearestInt(), Justification::centredLeft);
            }
        }

        void resized() override { bar.setBounds (10, getHeight() - 9, getWidth() - 20, 6); update(); }

        void mouseMove (const MouseEvent& e) override
        {
            const int h = lineAt (e.position.x);
            if (h != hover) { hover = h; repaint(); }
            setMouseCursor (h >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
        }
        void mouseExit (const MouseEvent&) override { if (hover >= 0) { hover = -1; repaint(); } }
        void mouseDown (const MouseEvent& e) override
        {
            if (L == nullptr) return;
            if (e.position.y < 22.0f && ! e.mods.isPopupMenu())       // the ruler: the playhead there
            {
                if (onSetPlayhead) onSetPlayhead (jlimit (0.0, a->clipLen, timeAt (e.position.x)));
                return;
            }
            const int i = lineAt (e.position.x);
            if (e.mods.isPopupMenu())
            {
                if (i < 0) return;
                PopupMenu m;
                m.addItem (1, "Make this line a bar's first beat");
                if (L->t[(size_t) i] != L->found[(size_t) i]) m.addItem (2, "Put this line back where it was found");
                Component::SafePointer<Preview> self (this);
                const double found = L->found[(size_t) i];
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(), [self, i, found] (int r)
                {
                    if (self == nullptr) return;
                    if (r == 1 && self->onMakeDownbeat) self->onMakeDownbeat (i);
                    if (r == 2 && self->onMove) self->onMove (found, -1.0);
                });
                return;
            }
            if (e.mods.isAltDown())
            {
                // the hit nearest the click; the line nearest that hit goes onto it
                if (a->hits.empty() || L->t.empty()) return;
                const double tc = timeAt (e.position.x);
                double h = a->hits.front(); for (auto v : a->hits) if (std::abs (v - tc) < std::abs (h - tc)) h = v;
                size_t k = 0; for (size_t j = 1; j < L->t.size(); ++j) if (std::abs (L->t[j] - h) < std::abs (L->t[k] - h)) k = j;
                if (onMove && fits (k, h)) onMove (L->found[k], h);
                return;
            }
            dragging = i;
            if (i >= 0) dragFrom = L->t[(size_t) i];
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (dragging < 0 || L == nullptr || dragging >= (int) L->t.size()) return;
            double t = dragFrom + (double) e.getDistanceFromDragStartX() * viewLen / jmax (1.0f, waveArea().getWidth());
            const size_t k = (size_t) dragging;
            const double lo = k > 0 ? L->t[k - 1] + 0.005 : 0.0, hi = k + 1 < L->t.size() ? L->t[k + 1] - 0.005 : a->clipLen;
            t = jlimit (lo, hi, t);
            if (onMove) onMove (L->found[k], t);
        }
        void mouseUp (const MouseEvent&) override { dragging = -1; repaint(); }
        void mouseDoubleClick (const MouseEvent& e) override
        {
            const int i = lineAt (e.position.x);
            if (i >= 0 && onMove) onMove (L->found[(size_t) i], -1.0);
        }
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            if (a == nullptr) return;
            if (e.mods.isCommandDown()) { zoomBy (std::pow (1.6, (double) w.deltaY * 4.0), e.position.x); return; }
            const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
            viewStart -= (double) d * viewLen * 0.5;              // (2026-12-26, control-3: the same way round as the arrange)
            update();
        }
        void mouseMagnify (const MouseEvent& e, float scale) override { zoomBy ((double) scale, e.position.x); }

    private:
        Rectangle<float> waveArea() const { return getLocalBounds().toFloat().withTrimmedTop (30).withTrimmedBottom (30).reduced (10, 0); }

        // the clip as the arrange draws it: its body in the track colour, the waveform in the same ink (both
        // channels of a stereo file), the clip gain on the picture
        void drawClip (Graphics& g, Rectangle<float> wave)
        {
            auto* w = dynamic_cast<te::WaveAudioClip*> (clip.get());
            const double t0 = jmax (0.0, viewStart), t1 = jmin (a->clipLen, viewStart + viewLen);
            if (w == nullptr || t1 <= t0) return;
            const float x0 = xAt (t0), x1 = xAt (t1);
            auto body = Rectangle<float> (x0, wave.getY(), x1 - x0, wave.getHeight());
            const auto col = TrackHelpers::clipColour (*w);       // (2026-12-26, design-8: as the arrange; the engine's default is a pure red)
            g.setColour (ClipLook::body (col, w->isMuted(), false)); g.fillRoundedRectangle (body, 5.0f);
            auto file = w->getOriginalFile();
            if (file != waveFile)
            {
                waveFile = file;
                auto& fm = w->edit.engine.getAudioFileFormatManager().readFormatManager;
                waveReader.reset (fm.createReaderFor (file));
                wavePeaks = Peaks::Cache::get().find (file, fm);
            }
            Graphics::ScopedSaveState sss (g);
            g.reduceClipRegion (body.toNearestInt());
            g.setColour (ClipLook::ink (col, w->isMuted()));
            const double off = w->getPosition().getOffset().inSeconds(), speed = Tools::fileRate (*w);
            te::TimeRange src (te::TimePosition::fromSeconds ((off + t0) * speed), te::TimePosition::fromSeconds ((off + t1) * speed));
            const float zoom = jlimit (0.0f, 32.0f, Decibels::decibelsToGain (w->getGainDB(), -100.0f));
            NoThumbG nt;
            auto area = body.reduced (0.0f, 3.0f);
            if (waveReader != nullptr && waveReader->numChannels > 1 && area.getHeight() > 30)
            {
                auto top = area.removeFromTop (area.getHeight() / 2);
                drawWaveSmooth (g, nt, waveReader.get(), top, src, 0, zoom, wavePeaks.get());
                drawWaveSmooth (g, nt, waveReader.get(), area, src, 1, zoom, wavePeaks.get());
            }
            else drawWaveSmooth (g, nt, waveReader.get(), area, src, 0, zoom, wavePeaks.get());
        }
        struct NoThumbG { void getApproximateMinMax (double, double, int, float& a, float& b) const { a = b = 0.0f; } };
        File waveFile;
        std::unique_ptr<AudioFormatReader> waveReader;
        std::shared_ptr<const Peaks::Data> wavePeaks;
        float xAt (double t) const { const auto w = waveArea(); return w.getX() + (float) ((t - viewStart) / viewLen) * w.getWidth(); }
        double timeAt (float x) const { const auto w = waveArea(); return viewStart + (double) ((x - w.getX()) / jmax (1.0f, w.getWidth())) * viewLen; }
        int lineAt (float x) const
        {
            if (L == nullptr) return -1;
            int best = -1; float bd = 5.0f;
            for (size_t i = 0; i < L->t.size(); ++i) { const float d = std::abs (xAt (L->t[i]) - x); if (d < bd) { bd = d; best = (int) i; } }
            return best;
        }
        bool fits (size_t k, double t) const
        {
            return (k == 0 || t > L->t[k - 1] + 0.005) && (k + 1 >= L->t.size() || t < L->t[k + 1] - 0.005);
        }
        void update()
        {
            if (a != nullptr)
            {
                const double total = jmax (0.5, a->clipLen);
                viewLen = jlimit (0.25, total, viewLen);
                viewStart = jlimit (0.0, jmax (0.0, total - viewLen), viewStart);
                bar.setRangeLimits (0.0, total, dontSendNotification);
                bar.setCurrentRange (viewStart, viewLen, dontSendNotification);
            }
            if (onZoom) onZoom();
            repaint();
        }
        void scrollBarMoved (ScrollBar*, double s) override { viewStart = s; repaint(); }

        ScrollBar bar { false };
        double viewStart = 0, viewLen = 10;
        int hover = -1, dragging = -1;
        double dragFrom = 0;
    };

    //==========================================================================
    // the window (design/grid_to_audio_window.png)
    class Panel : public Component, private Timer
    {
    public:
        std::function<void (const Layout&)> onApply;
        std::function<void()> onClose;
        std::function<double (double)> firstBarBeatAt;      // the project beat the first downbeat gets (for the bar numbers)
        double playheadFromClip = 0;
        // the project's transport (user 2026-11-19 02:16: what is playing must show in this window)
        std::function<double()> transportPos;               // the playhead, seconds on the timeline
        std::function<bool()> transportPlaying;
        std::function<void (bool play, double fromTimeline)> transportPlay;   // fromTimeline < 0: from where it is

        Panel (std::shared_ptr<Analysis> an, te::Clip::Ptr clip) : a (std::move (an))
        {
            addAndMakeVisible (preview);
            preview.a = a.get(); preview.L = &layout; preview.clip = clip;
            preview.onSetPlayhead = [this] (double t)
            {
                if (transportPlay) transportPlay (transportPlaying && transportPlaying(), a->clipStart + t);
            };
            addAndMakeVisible (playB);
            playB.onClick = [this] { togglePlay(); };
            playB.setTooltip ("Play / Stop (Space) - click the ruler to play from there");
            setWantsKeyboardFocus (true);
            preview.onMove = [this] (double found, double to) { if (to < 0) hand.erase (found); else hand.set (found, to); relay (false); };
            preview.onMakeDownbeat = [this] (int line)
            {
                // the beat under that line becomes a downbeat (the lines before it are dropped: the bar before reaches it)
                const double t = layout.found[(size_t) line];
                const auto& b = a->beats.beats;
                int best = 0; for (int i = 1; i < (int) b.size(); ++i) if (std::abs (b[(size_t) i] - t) < std::abs (b[(size_t) best] - t)) best = i;
                o.downbeatBeat = best; downbeatBox.setText ("line " + String (line + 1) + " (chosen by hand)", dontSendNotification);
                relay (false);
            };
            preview.onZoom = [this] { repaint (zoomTextArea); };
            preview.barNumber = [this] (int line)
            {
                int bars = 0; for (int i = 0; i < line && i < (int) layout.bar.size(); ++i) bars += layout.bar[(size_t) i];
                const double b0 = firstBarBeatAt && ! layout.t.empty() ? firstBarBeatAt (a->clipStart + layout.t.front()) : 0.0;
                return (int) std::round (b0 / a->num) + 1 + bars;
            };
            for (auto* b : { &minusB, &plusB, &fitB }) addAndMakeVisible (b);
            minusB.onClick = [this] { preview.zoomBy (1.0 / 1.6); };
            plusB.onClick = [this] { preview.zoomBy (1.6); };
            fitB.onClick = [this] { preview.fit(); };
            addAndMakeVisible (linesSeg);
            linesSeg.onChange = [this] (int i) { o.lines = i; hand.m.clear(); relay (false); };
            addAndMakeVisible (downbeatBox);
            downbeatBox.addItem ("the first hit (or right-click a line)", 1);
            downbeatBox.addItem ("the beat with the most kick (low end)", 2);
            downbeatBox.addItem ("the hit at the playhead", 3);
            downbeatBox.setSelectedId (1, dontSendNotification);
            downbeatBox.onChange = [this]
            {
                const int id = downbeatBox.getSelectedId();
                if (id < 1) return;                    // the hand-chosen text
                o.downbeat = id - 1; o.downbeatBeat = -1; hand.m.clear(); relay (false);
            };
            follow.setRange (0, 100, 1); follow.setValue (100, dontSendNotification);
            follow.setSliderStyle (Slider::LinearHorizontal); follow.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
            follow.setColour (Slider::backgroundColourId, P().bg4);
            follow.setColour (Slider::thumbColourId, Colour (0xfff2f2f2));
            follow.onValueChange = [this] { o.follow = follow.getValue() / 100.0; repaint(); relayDue = 4; };
            addAndMakeVisible (follow);
            for (auto* b : { &applyB, &cancelB }) addAndMakeVisible (b);
            applyB.setColour (TextButton::buttonColourId, P().accent); applyB.setColour (TextButton::textColourOffId, Colours::white);
            cancelB.setColour (TextButton::buttonColourId, P().bg2);
            applyB.onClick = [this] { if (a->error.isEmpty() && onApply) onApply (layout); if (onClose) onClose(); };
            cancelB.onClick = [this] { if (onClose) onClose(); };
            applyB.setEnabled (a->error.isEmpty());
            setSize (1100, 600);
            relay (true);
            startTimerHz (30);
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::spaceKey) { togglePlay(); return true; }
            if (k == KeyPress::returnKey) { applyB.triggerClick(); return true; }
            if (k == KeyPress::escapeKey) { cancelB.triggerClick(); return true; }
            return false;
        }
        void visibilityChanged() override { if (isShowing()) grabKeyboardFocus(); }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg1.brighter (0.03f));
            g.setColour (P().text); g.setFont (FontOptions (16.0f, Font::bold)); g.drawText ("Grid to Audio", 24, 16, 400, 22, Justification::centredLeft);
            g.setColour (P().text3); g.setFont (FontOptions (12.0f));
            g.drawText (a->clipName + " - the clip stays as it was played; the bar and beat lines move onto its hits", 24, 38, 760, 18, Justification::centredLeft, true);
            g.drawText (preview.zoomText(), zoomTextArea, Justification::centredLeft);
            const int y = rowY;
            g.setColour (P().text2); g.setFont (FontOptions (13.0f));
            g.drawText ("Lines on", 24, y, 70, 26, Justification::centredLeft);
            g.drawText ("First downbeat", 364, y, 100, 26, Justification::centredLeft);
            g.drawText ("Follow", 682, y, 50, 26, Justification::centredLeft);
            g.setColour (P().text.withAlpha (0.85f)); g.setFont (FontOptions (12.0f));
            g.drawText (String (roundToInt (follow.getValue())) + " % (lower = a smoother tempo)", 866, y, 220, 26, Justification::centredLeft);
            // Found
            g.setColour (P().text2); g.setFont (FontOptions (13.0f));
            g.drawText ("Found", 24, y + 42, 100, 20, Justification::centredLeft);
            g.drawText ("Fix by hand", 24, y + 92, 100, 20, Justification::centredLeft);
            g.setColour (a->error.isNotEmpty() ? P().redText : P().text);
            g.drawText (foundText(), 130, y + 42, 940, 20, Justification::centredLeft, true);
            const int moved = hand.count (layout);
            if (moved > 0)
            {
                g.setColour (Colour (0xffff7a45)); g.setFont (FontOptions (12.0f));      // (design-20: not violet; as the lines themselves)
                const String m = String (moved) + (moved == 1 ? " line" : " lines") + " moved by hand";
                g.drawText (m, 130, y + 62, 140, 18, Justification::centredLeft);
                g.setColour (P().accent2);
                putBack = { 280, y + 62, 200, 18 };
                g.drawText ("put back all moved by hand", putBack, Justification::centredLeft);
                g.fillRect (putBack.getX(), putBack.getBottom() - 2, 158, 1);
            }
            else putBack = {};
            g.setColour (P().text.withAlpha (0.8f)); g.setFont (FontOptions (12.0f));
            g.drawText (String (CharPointer_UTF8 ("Drag a line onto its hit (the others stay) \xc2\xb7 Alt+click a hit: the nearest line jumps onto it \xc2\xb7 double-click a line: back")),
                        130, y + 92, 950, 20, Justification::centredLeft, true);
            g.drawText (String (CharPointer_UTF8 ("Right-click a line: make it a bar's first beat \xc2\xb7 Zoom: Cmd+wheel or pinch, \xe2\x88\x92 / + / Fit \xc2\xb7 wheel: scroll")),
                        130, y + 112, 950, 20, Justification::centredLeft, true);
        }

        void resized() override
        {
            preview.setBounds (24, 94, getWidth() - 48, 250);
            const int zx = getWidth() - 24 - 196;
            playB.setBounds (zx - 96, 58, 84, 22);
            minusB.setBounds (zx, 58, 26, 22); plusB.setBounds (zx + 30, 58, 26, 22); fitB.setBounds (zx + 60, 58, 40, 22);
            zoomTextArea = { zx + 108, 58, 100, 22 };
            linesSeg.setBounds (96, rowY, 240, 26);
            downbeatBox.setBounds (466, rowY, 196, 26);
            follow.setBounds (732, rowY, 128, 26);
            // (2026-12-26, design-26) as every dialog: Cancel, then the main button at the right edge
            cancelB.setBounds (getWidth() - 228, getHeight() - 50, 96, 30); applyB.setBounds (getWidth() - 120, getHeight() - 50, 96, 30);
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (putBack.contains (e.getPosition())) { hand.m.clear(); relay (false); }
        }

    private:
        String foundText() const
        {
            if (a->error.isNotEmpty()) return a->error;
            if (layout.t.size() < 2) return "no lines";
            const auto& b = a->beats;
            const int beats = (int) b.beats.size() - layout.firstBeat, bars = (beats + a->beatsPerBar - 1) / a->beatsPerBar;
            // the tempo the lines will write: per beat, in this project's tempo unit (quarters unless the signature says)
            double lo = 1.0e9, hi = 0;
            const double step = layout.stepBeats;
            for (size_t i = 0; i + 1 < layout.t.size(); ++i)
            {
                const double sec = (layout.t[i + 1] - layout.t[i]) / step;
                if (sec > 0) { lo = jmin (lo, 60.0 / sec); hi = jmax (hi, 60.0 / sec); }
            }
            const double mean = 60.0 / (b.periodSec / a->speed);
            String s = String (beats) + (a->tsPerBeat == 3 ? " dotted beats, " : " beats, ") + String (bars) + " bars, " + String (mean, 1) + " BPM"
                       + (a->tsPerBeat == 3 ? " (dotted quarter)" : "");
            s << (b.steady ? " - steady (one tempo)" : " - the tempo moves " + String (lo, 1) + " - " + String (hi, 1) + " BPM");
            const int nb = (int) b.beats.size();
            s << "; " << (b.snapped >= nb ? String ("every beat on its hit") : String (b.snapped) + " of " + String (nb) + " beats on a hit")
              << " (moved " << String (roundToInt (b.medianShiftMs)) << " ms median)";
            return s;
        }
        void relay (bool first)
        {
            if (a->error.isEmpty()) { layout = lay (*a, o, playheadFromClip); hand.applyTo (layout); }
            if (first) preview.fit();
            preview.repaint(); repaint();
        }
        void timerCallback() override
        {
            if (relayDue > 0 && --relayDue == 0) relay (false);
            if (transportPos)
            {
                const bool on = transportPlaying && transportPlaying();
                preview.setPlayhead (transportPos() - a->clipStart, on);
                if (on != shownPlaying) { shownPlaying = on; playB.setButtonText (on ? String (CharPointer_UTF8 ("\xe2\x96\xa0  Stop")) : String (CharPointer_UTF8 ("\xe2\x96\xb6  Play"))); }
            }
        }
        void togglePlay()
        {
            if (! transportPlay) return;
            const bool on = transportPlaying && transportPlaying();
            transportPlay (! on, -1.0);
        }
        int relayDue = 0;
        bool shownPlaying = false;
        TextButton playB { String (CharPointer_UTF8 ("\xe2\x96\xb6  Play")) };

        std::shared_ptr<Analysis> a;
        Options o;
        Layout layout;
        HandMoves hand;
        Preview preview;
        TextButton minusB { String (CharPointer_UTF8 ("\xe2\x88\x92")) }, plusB { "+" }, fitB { "Fit" };
        PrefsUI::Segmented linesSeg { StringArray { "beats", "bars", "8ths", "16ths" } };
        ComboBox downbeatBox;
        Slider follow;
        TextButton applyB { "Apply" }, cancelB { "Cancel" };
        Rectangle<int> zoomTextArea, putBack;
        static constexpr int rowY = 372;
    };
}
