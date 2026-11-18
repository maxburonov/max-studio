#pragma once
// included from Main.cpp (after Tools.h, TempoEdit.h, Warp.h)

//==============================================================================
// Grid to Audio (user 2026-11-19 00:39 / 00:51, design/grid_to_audio.png): a recording played without a click keeps its
// audio as it is; the project's grid moves onto it - every line (a bar, a 1/4, a 1/8 or a 1/16) onto its hit, a tempo
// point at each line, so a limping (uneven) rhythm stays limping and MIDI written or quantized on the grid follows the
// player. Lines with no hit near (a rest) sit between their neighbours. "Follow" below 100 % pulls the lines a part of the
// way only (a smoother tempo). The fix by hand: "Grid Line to Playhead" moves the nearest line onto the playhead; the
// lines before and after keep their places.
namespace GridToAudio
{
    struct Options
    {
        double lineWhole = 0.25;      // the line: a whole-note fraction (0.25 = 1/4, 0.125 = 1/8 ...), or <= 0 = a bar
        double follow = 1.0;          // 0..1
        bool fromPlayhead = false;    // the first downbeat at the playhead (else the clip's first hit)
        float sensitivity = 0.5f;
    };

    struct Result { String error; int hits = 0, lines = 0, onHits = 0; double minBpm = 0, maxBpm = 0; };

    // the line's length in the tempo track's beats (the time signature's note: in 6/8 a beat is an 1/8)
    inline double stepBeats (te::Edit& e, double lineWhole)
    {
        auto* sig = e.tempoSequence.getTimeSig (0);
        const int num = sig != nullptr ? sig->numerator.get() : 4, den = sig != nullptr ? sig->denominator.get() : 4;
        return lineWhole <= 0 ? (double) num : lineWhole * den;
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
        bpm = jlimit (20.0, 400.0, bpm);
        for (int i = 0; i < ts.getNumTempos(); ++i)
            if (auto* t = ts.getTempo (i); t != nullptr && std::abs (t->getStartBeat().inBeats() - beat) < 1.0e-6) { TempoEdit::rawBpm (*t, bpm); return; }
        ts.insertTempo (te::BeatPosition::fromBeats (beat), bpm, 0.0f);
    }

    // the lines' times: from the first downbeat on, each predicted from the step so far and pulled onto the nearest hit
    inline Result plan (te::Edit& e, te::WaveAudioClip& c, const Options& o, std::vector<double>* linesOut = nullptr, double* firstBeatOut = nullptr)
    {
        Result r;
        auto& ts = e.tempoSequence;
        const auto rel = Tools::clipTransients (c, o.sensitivity);
        r.hits = (int) rel.size();
        if (rel.size() < 4) { r.error = "not enough hits in " + c.getName() + " (" + String (r.hits) + ")"; return r; }
        const double clipStart = c.getPosition().getStart().inSeconds(), clipEnd = c.getPosition().getEnd().inSeconds();
        std::vector<double> hits;
        for (auto h : rel) hits.push_back (clipStart + h);
        const double step = stepBeats (e, o.lineWhole);
        // the step's length to start from: the clip's own tempo when it is known, else the hits' commonest spacing
        auto info = Warp::analyse (e.engine, c.getOriginalFile());
        auto* sig0 = ts.getTimeSig (0);
        const double num0 = sig0 != nullptr ? sig0->numerator.get() : 4, den0 = sig0 != nullptr ? sig0->denominator.get() : 4;
        const double quarters = o.lineWhole <= 0 ? num0 * 4.0 / den0 : o.lineWhole * 4.0;   // the line in quarter notes
        double p = info.bpm > 0 ? 60.0 / info.bpm * quarters : 0.0;
        if (p <= 0)
        {
            std::vector<double> d; for (size_t i = 1; i < hits.size(); ++i) d.push_back (hits[i] - hits[i - 1]);
            std::sort (d.begin(), d.end()); p = d[d.size() / 2];
        }
        // the first downbeat: the playhead (on a hit near it) or the first hit; it keeps the bar it is in now
        double t0 = hits.front();
        if (o.fromPlayhead)
        {
            const double ph = e.getTransport().getPosition().inSeconds();
            double best = 1.0e9; for (auto h : hits) if (std::abs (h - ph) < best) { best = std::abs (h - ph); t0 = h; }
            if (best > 0.15) t0 = ph;
        }
        const double bpb = ts.getTimeSig (0) != nullptr ? (double) ts.getTimeSig (0)->numerator.get() : 4.0;
        double b0 = std::round (ts.toBeats (te::TimePosition::fromSeconds (t0)).inBeats() / bpb) * bpb;
        if (b0 < bpb && t0 > 0.05) b0 = bpb;      // bar 1 cannot start after 0: the downbeat becomes bar 2's
        // each line is predicted from the line two before (a limping, long-short rhythm repeats every two lines) and
        // pulled onto the nearest hit within half a step. Checked in a Python model of this loop (synthetic hits):
        // long-short 8ths 0.30 / 0.20 s - 64 of 64 lines on their hits from a start tempo 12 % off; 0.33 / 0.17 - 62 to 64;
        // 0.36 / 0.14 - all only from a close start tempo (32 to 33 otherwise); 7/8 as 2+2+3 on the beats 36 of 36;
        // a drifting tempo with rests - 69 of 69 hits, the rests between their neighbours
        std::vector<double> lines { t0 }, iv;
        double t = t0;
        while (t + p * 0.5 < clipEnd && lines.size() < 20000)
        {
            const double pred = t + (iv.size() >= 2 ? iv[iv.size() - 2] : p);
            const double win = iv.size() < 2 ? 0.6 : 0.5;
            double best = -1, bestD = p * win;
            for (auto h : hits) { if (h <= t + p * 0.3) continue; const double d = std::abs (h - pred); if (d < bestD) { bestD = d; best = h; } }
            double nt = pred;
            if (best > 0) { nt = pred + o.follow * (best - pred); ++r.onHits; }
            if (nt - t < p * 0.3) nt = t + p * 0.3;       // never two lines on one hit
            iv.push_back (nt - t);
            const double recent = iv.size() >= 2 ? 0.5 * (iv[iv.size() - 1] + iv[iv.size() - 2]) : iv.back();
            p = jlimit (p * 0.8, p * 1.25, 0.8 * p + 0.2 * recent);      // the player's pace, slowly
            t = nt;
            lines.push_back (t);
        }
        r.lines = (int) lines.size();
        r.minBpm = 1.0e9; r.maxBpm = 0;
        for (size_t i = 1; i < lines.size(); ++i)
        {
            const double bpm = bpmFor (e, (lines[i] - lines[i - 1]) / step);
            r.minBpm = jmin (r.minBpm, bpm); r.maxBpm = jmax (r.maxBpm, bpm);
        }
        if (linesOut != nullptr) *linesOut = lines;
        if (firstBeatOut != nullptr) *firstBeatOut = b0;
        return r;
    }

    // writes it (the caller begins the undo step)
    inline Result apply (te::Edit& e, te::WaveAudioClip& c, const Options& o)
    {
        std::vector<double> lines; double b0 = 0;
        auto r = plan (e, c, o, &lines, &b0);
        if (r.error.isNotEmpty() || lines.size() < 2) { if (r.error.isEmpty()) r.error = "too short"; return r; }
        auto& ts = e.tempoSequence;
        const double step = stepBeats (e, o.lineWhole);
        const double bpb = ts.getTimeSig (0) != nullptr ? (double) ts.getTimeSig (0)->numerator.get() : 4.0;
        c.setAutoTempo (false);                       // the audio stays as it was played: the grid moves, not the clip
        TempoEdit::change (e, [&]
        {
            const double endBeat = b0 + step * (double) (lines.size() - 1);
            // the bar before the first downbeat reaches it on time (the bars before that keep their tempo)
            const double prevBeat = jmax (0.0, b0 - bpb);
            const double prevTime = ts.toTime (te::BeatPosition::fromBeats (prevBeat)).inSeconds();
            ts.removeTemposBetween ({ te::TimePosition::fromSeconds (prevTime + 1.0e-4), te::TimePosition::fromSeconds (1.0e7) }, false);
            if (lines.front() > prevTime + 0.01) tempoAt (ts, prevBeat, bpmFor (e, (lines.front() - prevTime) / (b0 - prevBeat)));
            for (size_t i = 0; i + 1 < lines.size(); ++i)
                tempoAt (ts, b0 + step * (double) i, bpmFor (e, (lines[i + 1] - lines[i]) / step));
            // after the recording: the average of its last bar
            const size_t k = (size_t) jmin ((double) lines.size() - 1, bpb / step * 1.0 + 1.0);
            const double tail = lines.size() > k ? bpmFor (e, (lines.back() - lines[lines.size() - 1 - k]) / (step * (double) k)) : 120.0;
            tempoAt (ts, endBeat, tail);
        });
        return r;
    }

    // the line nearest the playhead (of this step) moves onto the playhead; the lines before and after stay
    inline String lineToPlayhead (te::Edit& e, double lineWhole)
    {
        auto& ts = e.tempoSequence;
        const double step = stepBeats (e, lineWhole);
        const double t = e.getTransport().getPosition().inSeconds();
        const double b = std::round (ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats() / step) * step;
        if (b - step < 0) return "the first line cannot move";
        const double ta = ts.toTime (te::BeatPosition::fromBeats (b - step)).inSeconds(), tc = ts.toTime (te::BeatPosition::fromBeats (b + step)).inSeconds();
        if (t <= ta + 0.01 || t >= tc - 0.01) return "the playhead is too near the next line";
        // the tempo after b + step goes on as it was
        const double after = ts.getTempoAt (te::BeatPosition::fromBeats (b + step)).getBpm();
        TempoEdit::change (e, [&]
        {
            tempoAt (ts, b - step, bpmFor (e, (t - ta) / step));
            tempoAt (ts, b, bpmFor (e, (tc - t) / step));
            tempoAt (ts, b + step, after);
        });
        return {};
    }

    //==========================================================================
    // the small window: lines on, the first downbeat, follow; what it found; Apply / Cancel
    class Panel : public Component, private Timer
    {
    public:
        std::function<void (const Options&)> onApply;
        std::function<Result (const Options&)> onPreview;
        std::function<void()> onClose;

        Panel()
        {
            for (auto* b : { &barsB, &qB, &eB, &sB, &firstB, &phB }) { addAndMakeVisible (b); b->setClickingTogglesState (false); }
            barsB.onClick = [this] { o.lineWhole = 0; sync(); };
            qB.onClick = [this] { o.lineWhole = 0.25; sync(); };
            eB.onClick = [this] { o.lineWhole = 0.125; sync(); };
            sB.onClick = [this] { o.lineWhole = 0.0625; sync(); };
            firstB.onClick = [this] { o.fromPlayhead = false; sync(); };
            phB.onClick = [this] { o.fromPlayhead = true; sync(); };
            follow.setRange (0, 100, 1); follow.setValue (100, dontSendNotification);
            follow.setSliderStyle (Slider::LinearHorizontal); follow.setTextBoxStyle (Slider::TextBoxRight, false, 52, 22);
            follow.setTextValueSuffix (" %");
            follow.onValueChange = [this] { o.follow = follow.getValue() / 100.0; startTimer (250); };
            addAndMakeVisible (follow);
            for (auto* b : { &applyB, &cancelB }) addAndMakeVisible (b);
            applyB.onClick = [this] { if (onApply) onApply (o); if (onClose) onClose(); };
            cancelB.onClick = [this] { if (onClose) onClose(); };
            applyB.setColour (TextButton::buttonColourId, P().accent);
            setSize (640, 270);
            sync();
        }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg1);
            g.setColour (P().text); g.setFont (FontOptions (15.0f, Font::bold)); g.drawText ("Grid to Audio", 20, 14, 400, 22, Justification::centredLeft);
            g.setColour (P().text3); g.setFont (FontOptions (12.0f));
            g.drawText ("The selected clip stays as it was played; the bar and beat lines move onto its hits", 20, 36, 600, 18, Justification::centredLeft);
            g.setColour (P().text2); g.setFont (FontOptions (13.0f));
            g.drawText ("Lines on", 20, 70, 110, 26, Justification::centredLeft);
            g.drawText ("First downbeat", 20, 110, 110, 26, Justification::centredLeft);
            g.drawText ("Follow", 20, 150, 110, 26, Justification::centredLeft);
            g.drawText ("Found", 20, 190, 110, 22, Justification::centredLeft);
            g.setColour (found.error.isNotEmpty() ? P().red : P().text);
            g.drawText (found.error.isNotEmpty() ? found.error
                        : String (found.hits) + " hits, " + String (found.lines) + " lines (" + String (found.onHits) + " on a hit), "
                          + String (found.minBpm, 1) + " - " + String (found.maxBpm, 1) + " BPM", 130, 190, 490, 22, Justification::centredLeft, true);
        }

        void resized() override
        {
            int x = 130;
            for (auto* b : { &barsB, &qB, &eB, &sB }) { b->setBounds (x, 70, 70, 26); x += 74; }
            firstB.setBounds (130, 110, 150, 26); phB.setBounds (284, 110, 170, 26);
            follow.setBounds (130, 150, 340, 26);
            applyB.setBounds (getWidth() - 220, getHeight() - 46, 96, 32); cancelB.setBounds (getWidth() - 116, getHeight() - 46, 96, 32);
        }

    private:
        void sync()
        {
            barsB.setToggleState (o.lineWhole <= 0, dontSendNotification); qB.setToggleState (std::abs (o.lineWhole - 0.25) < 1e-9, dontSendNotification);
            eB.setToggleState (std::abs (o.lineWhole - 0.125) < 1e-9, dontSendNotification); sB.setToggleState (std::abs (o.lineWhole - 0.0625) < 1e-9, dontSendNotification);
            firstB.setToggleState (! o.fromPlayhead, dontSendNotification); phB.setToggleState (o.fromPlayhead, dontSendNotification);
            startTimer (100);
        }
        void timerCallback() override { stopTimer(); if (onPreview) found = onPreview (o); repaint(); }

        Options o;
        Result found;
        UI::FlatButton barsB { "bars" }, qB { "1/4" }, eB { "1/8" }, sB { "1/16" }, firstB { "the first hit" }, phB { "the hit at the playhead" };
        Slider follow;
        TextButton applyB { "Apply" }, cancelB { "Cancel" };
    };
}
