#pragma once
// included from Stream.h

//==============================================================================
// Master measuring dashboard (in the spirit of TC Electronic Clarity M Stereo):
//   loudness  : Momentary, Short-term, Integrated, LRA, True peak (max), PLR, against a target (−14 streaming, −23 EBU...)
//   radar     : the short-term loudness of the last minutes around a circle, momentary on the outer ring
//   levels    : L / R sample peak and RMS with peak hold, correlation, balance, stereo width
//   sound field (goniometer), spectrum (detailed curve or 1/3-octave RTA), spectrogram
// One snapshot is made on the message thread (30 / s) while somebody looks (the big window or a phone).
class MasterDash : private Timer
{
public:
    static MasterDash& get() { static MasterDash d; return d; }

    struct Snap
    {
        float M = -100, S = -100, I = -100, LRA = 0, TP = -100, mMax = -100;
        double secs = 0;
        float pk[2] { -100, -100 }, rms[2] { -100, -100 }, hold[2] { -100, -100 };
        float corr = 0, width = 0, bal = 0;
        std::vector<float> sx, sy;          // sound field points, -1 .. 1
        std::vector<float> hist;            // short-term LUFS, 10 per second, last 5 minutes
        int histTotal = 0;                  // (2026-12-26, ui-27) all values since the reset: the radar's angle (it stood still after 5 minutes)
        std::vector<float> db, dbHold;      // detailed spectrum
        std::array<HQSpectrum::Peak, 3> peaks {};
        int frame = 0;
        // Clarity M extras
        float tp[2] { -100, -100 }, tpHold[2] { -100, -100 };     // true peak per channel (bars), dBTP
        float downmix = 0, sMax = -100;                             // mono fold-down minus stereo loudness (LU), max short-term
        bool paused = false, follow = true, overTP = false, overLoud = false;
        int preset = 5;
    };

    // loudness standards: target, true-peak limit, max short-term (or none)
    struct Preset { const char* name; float target, tpLimit, maxShort; };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "EBU R128", -23, -1, -99 }, { "EBU R128 S1 short form", -23, -1, -18 }, { "ATSC A/85 (USA)", -24, -2, -99 },
            { "OP-59 (Australia)", -24, -2, -99 }, { "TR-B32 (Japan)", -24, -1, -99 }, { "Spotify / YouTube", -14, -1, -99 },
            { "Apple Music", -16, -1, -99 }, { "Podcast", -16, -1, -99 }, { "Music -12", -12, -1, -99 }, { "Club -9", -9, -1, -99 }, { "Club -8", -8, -1, -99 } };      // (-8: 2026-12-26, the master strip has it)
        return p;
    }
    static int presetIndex()           { return jlimit (0, (int) presets().size() - 1, Settings::get().getIntValue ("dash.preset", 5)); }
    // (2026-12-26, mixer-41) one loudness target: this preset. The master strip's box and Settings > Mixing > Loudness target
    // choose the preset with their level; a preset with one of their five levels moves them along
    static void setPreset (int i)
    {
        Settings::get().setValue ("dash.preset", jlimit (0, (int) presets().size() - 1, i));
        for (int k = 0; k < 5; ++k)
            if (ChannelStrip::targetOf (k) == target() && Prefs::choice ("loud.target") != k) { Prefs::S().set ("loud.target", k); break; }
    }
    static void setTargetLufs (float t)
    {
        if (target() == t) return;
        for (size_t i = 0; i < presets().size(); ++i) if (presets()[i].target == t) { setPreset ((int) i); return; }
    }
    // at the start: the two old settings made one, once (the strip's goes first: it is the one always in sight)
    static void linkTargets()
    {
        auto& pf = Settings::get();
        if (! pf.getBoolValue ("dash.linked", false))
        {
            pf.setValue ("dash.linked", true);
            if (pf.containsKey ("dash.preset") && ! pf.containsKey ("loud.target")) setPreset (presetIndex());
            else setTargetLufs (ChannelStrip::targetOf (Prefs::choice ("loud.target")));
        }
        ChannelStrip::loudTarget = [] { return target(); };
        ChannelStrip::setLoudTarget = [] (float t) { setTargetLufs (t); };
        ChannelStrip::resetLoudness = [] { get().resetLoudness(); };
        ChannelStrip::followPlay = [] { if (! get().isTimerRunning()) get().follow(); };       // (mixer-21; with watchers the timer here does it)
    }
    static bool followsPlay()          { return Settings::get().getBoolValue ("dash.follow", true); }

    std::function<bool()> isPlaying;    // set by the main window: a new play = a new measurement

    // commands from the app window or a phone: reset, toggle (start / pause), preset:N, follow:0/1
    void command (const String& c)
    {
        auto& lm = LoudnessMeter::get();
        if (c == "reset") resetLoudness();
        else if (c == "toggle") lm.paused = ! lm.paused;
        else if (c == "pause") lm.paused = true;
        else if (c == "start") lm.paused = false;
        else if (c.startsWith ("preset:")) setPreset (c.fromFirstOccurrenceOf (":", false, false).getIntValue());
        else if (c.startsWith ("follow:"))
        {
            // (2026-12-26, c4-6) switched off, nothing would end the pause that Stop had set; switched on, it takes the state there is now
            const bool on = c.endsWith ("1");
            Settings::get().setValue ("dash.follow", on);
            const bool pl = isPlaying && isPlaying();
            lm.paused = on && ! pl;
            wasPlaying = pl;
        }
    }

    // phones (from the stream server, any thread) + the app window
    void setPhoneWatchers (int n) { phones = n; MessageManager::callAsync ([] { get().apply(); }); }
    void addAppWatcher (int d)    { app += d; apply(); }

    Snap snapshot() { const std::scoped_lock sl (lock); return snap; }

    void resetLoudness()
    {
        LoudnessMeter::get().reset();
        const std::scoped_lock sl (lock);
        snap.hist.clear(); snap.histTotal = 0; snap.mMax = -100; snap.TP = -100; snap.sMax = -100;
        holdTime[0] = holdTime[1] = 0; snap.hold[0] = snap.hold[1] = -100;
        tpTime[0] = tpTime[1] = 0; snap.tpHold[0] = snap.tpHold[1] = -100;
    }

    static float target()          { return presets()[(size_t) presetIndex()].target; }

private:
    MasterDash() = default;
    std::mutex lock;
    Snap snap;
    std::atomic<int> phones { 0 }, app { 0 };
    double lastSecs = 0, lastTick = 0, holdTime[2] {}, tpTime[2] {};
    std::optional<bool> wasPlaying;

    void apply()
    {
        int w = phones.load() + app.load();
        HQSpectrum::get().users = w;
        LevelTap::get().users = w;
        if (w > 0 && ! isTimerRunning()) { lastTick = Time::getMillisecondCounterHiRes(); startTimerHz (30); }
        if (w <= 0 && isTimerRunning()) stopTimer();       // (2026-12-26, mixer-21: from here the master strip's timer follows Play)
    }

    // the measurement follows play: play starts a new one, stop pauses it
    void follow()
    {
        if (! followsPlay() || ! isPlaying) return;
        const bool pl = isPlaying();
        if (wasPlaying == pl) return;            // (2026-12-26, c4-6: only when Play / Stop changes - Pause and Start were undone 33 ms later)
        wasPlaying = pl;
        if (pl) resetLoudness();
        LoudnessMeter::get().paused = ! pl;
    }

    void timerCallback() override
    {
        auto& lm = LoudnessMeter::get();
        auto& ps = PhaseScope::get();
        follow();
        lm.update();
        auto [tpl, tpr] = lm.takeChannelPeaks();
        ps.update();
        std::vector<float> db, hold;
        auto frame = HQSpectrum::get().update (db, hold);
        float pk[2]; double ms[2];
        LevelTap::get().take (pk, ms);
        auto now = Time::getMillisecondCounterHiRes();
        auto dt = jlimit (0.0, 0.2, (now - lastTick) / 1000.0);
        lastTick = now;

        const std::scoped_lock sl (lock);
        snap.M = lm.momentary; snap.S = lm.shortTerm; snap.I = lm.integrated; snap.LRA = jmax (0.0f, lm.lra);
        snap.TP = jmax (snap.TP, lm.truePeakDb); snap.secs = lm.seconds;
        snap.mMax = lm.maxMomentary;
        // L / R: peak falls 20 dB/s, RMS integrates ~300 ms, hold 2 s
        for (int c = 0; c < 2; ++c)
        {
            auto p = Decibels::gainToDecibels (pk[c], -100.0f);
            snap.pk[c] = p >= snap.pk[c] ? p : jmax (p, snap.pk[c] - (float) (20.0 * dt));
            auto r = (float) (10.0 * std::log10 (ms[c] + 1.0e-12));
            auto a = (float) (1.0 - std::exp (-dt / 0.3));
            snap.rms[c] = jmax (-100.0f, snap.rms[c] + (jmax (-100.0f, r) - snap.rms[c]) * a);
            if (p >= snap.hold[c]) { snap.hold[c] = p; holdTime[c] = now; }
            else if (now - holdTime[c] > 2000.0) snap.hold[c] = jmax (-100.0f, snap.hold[c] - (float) (10.0 * dt));
        }
        snap.corr = ps.correlation; snap.width = ps.width; snap.bal = ps.balance;
        // true peak per channel: falls 20 dB/s, holds 2 s
        float tpv[2] = { tpl, tpr };
        for (int c = 0; c < 2; ++c)
        {
            auto p = Decibels::gainToDecibels (tpv[c], -100.0f);
            snap.tp[c] = p >= snap.tp[c] ? p : jmax (p, snap.tp[c] - (float) (20.0 * dt));
            if (p >= snap.tpHold[c]) { snap.tpHold[c] = p; tpTime[c] = now; }
            else if (now - tpTime[c] > 2000.0) snap.tpHold[c] = jmax (-100.0f, snap.tpHold[c] - (float) (10.0 * dt));
        }
        snap.downmix = lm.downmixDeviation; snap.sMax = lm.maxShortTerm;
        snap.paused = lm.paused; snap.follow = followsPlay(); snap.preset = presetIndex();
        {
            auto& pr = presets()[(size_t) snap.preset];
            snap.overTP = snap.TP > pr.tpLimit;
            snap.overLoud = pr.maxShort > -90 ? lm.shortTerm > pr.maxShort : lm.shortTerm > pr.target + 3.0f;
        }
        // the sound field, oldest to newest, scaled like the master strip's scope
        snap.sx.resize (256); snap.sy.resize (256);
        auto g = jmax (0.05f, ps.gain);
        for (int i = 0; i < 256; ++i)
        {
            auto k = (ps.head + i * PhaseScope::numPoints / 256) % PhaseScope::numPoints;
            snap.sx[(size_t) i] = jlimit (-1.0f, 1.0f, ps.px[(size_t) k] / g);
            snap.sy[(size_t) i] = jlimit (-1.0f, 1.0f, ps.py[(size_t) k] / g);
        }
        // loudness history for the radar (10 values a second)
        if (lm.seconds < lastSecs) { snap.hist.clear(); snap.histTotal = 0; lastSecs = lm.seconds; }      // (2026-12-26: a new measurement may have started while this window was closed)
        const bool gap = lm.seconds - lastSecs > 1.0;        // (2026-12-26, c4-5) nobody watched: that time is empty, not this moment's value all over
        while (lastSecs + 0.1 <= lm.seconds)
        {
            lastSecs += 0.1;
            snap.hist.push_back (gap ? -100.0f : lm.shortTerm > -99 ? lm.shortTerm : lm.momentary);
            ++snap.histTotal;
            if (snap.hist.size() > 3000) snap.hist.erase (snap.hist.begin());
        }
        if (lm.seconds < 0.05) lastSecs = 0;
        snap.db = std::move (db); snap.dbHold = std::move (hold);
        snap.peaks = HQSpectrum::get().getPeaks();
        snap.frame = frame;
    }
};

//==============================================================================
// Drawing (the app window). The phone draws the same panels in its page.
namespace DashDraw
{
    inline Colour panel()  { return Colour (0xff1a1a1a); }
    inline Colour edge()   { return Colour (0xff2c2c2c); }
    inline Colour label()  { return Colour (0xff828282); }

    inline Rectangle<float> card (Graphics& g, Rectangle<float> r, const String& title)
    {
        g.setColour (panel()); g.fillRoundedRectangle (r, 10.0f);
        g.setColour (edge()); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
        auto t = r.reduced (12.0f, 8.0f).removeFromTop (16.0f);
        g.setColour (label()); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
        g.drawText (title, t, Justification::centredLeft);
        return r.reduced (12.0f, 8.0f).withTrimmedTop (20.0f);
    }

    // loudness relative to the target: blue under, green near, yellow over, red far over
    inline Colour lufsColour (float v, float target)
    {
        auto d = v - target;
        if (d < -6) return Colour (0xff5b8cff);
        if (d < 1)  return Colour (0xff48c25a);
        if (d < 3)  return Colour (0xffff7a1a);      // (review DS3: vivid orange, no yellow)
        return Colour (0xffff5a5f);
    }

    inline String num (float v, int dec = 1) { return v > -99.0f ? String (v, dec) : String (CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e")); }      // (2026-12-26, design-25: as the master panel)

    inline void loudness (Graphics& g, Rectangle<float> r, const MasterDash::Snap& s, float target)
    {
        auto in = card (g, r, "Loudness  (target " + UI::whole (target) + " LUFS)");
        auto big = in.removeFromTop (in.getHeight() * 0.42f);
        auto cell = [&] (Rectangle<float> a, const String& name, const String& value, const String& unit, Colour c, float size)
        {
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (name, a.removeFromTop (14.0f), Justification::centredLeft);
            g.setColour (c); g.setFont (FontOptions (UI::fs (size), Font::bold));
            auto vr = a.removeFromTop (size + 4.0f);
            g.drawText (value, vr, Justification::centredLeft);
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f)));
            g.drawText (unit, a.removeFromTop (12.0f), Justification::centredLeft);
        };
        auto w = big.getWidth() / 3.0f;
        cell (big.removeFromLeft (w), "MOMENTARY", num (s.M), "LUFS", lufsColour (s.M, target), 30.0f);
        cell (big.removeFromLeft (w), "SHORT-TERM", num (s.S), "LUFS", lufsColour (s.S, target), 30.0f);
        cell (big, "INTEGRATED", num (s.I), "LUFS", lufsColour (s.I, target), 30.0f);
        in.removeFromTop (6);
        auto row = in.removeFromTop (jmin (in.getHeight(), 54.0f));
        auto w2 = row.getWidth() / 4.0f;
        auto plr = s.TP > -99 && s.I > -99 ? s.TP - s.I : -100.0f;
        cell (row.removeFromLeft (w2), "LRA", num (s.LRA), "LU", Colours::white, 18.0f);
        cell (row.removeFromLeft (w2), "TRUE PEAK MAX", num (s.TP), "dBTP", s.TP > -1.0f ? Colour (0xffff5a5f) : Colours::white, 18.0f);
        cell (row.removeFromLeft (w2), "PLR", plr > -99 ? String (plr, 1) : String ("-"), "dB", Colours::white, 18.0f);
        cell (row, "M MAX", num (s.mMax), "LUFS", Colours::white, 18.0f);
        // distance to the target as a bar
        if (in.getHeight() > 18)
        {
            auto bar = in.removeFromBottom (14.0f);
            in.removeFromBottom (8.0f);
            // short-term loudness of the last minute, with the target line
            if (in.getHeight() > 40 && s.hist.size() > 1)
            {
                auto gr = in.reduced (0, 4);
                const float lo = target - 24.0f, hi = target + 6.0f;
                auto gy = [&] (float v) { return gr.getBottom() - gr.getHeight() * jlimit (0.0f, 1.0f, (v - lo) / (hi - lo)); };
                g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (gr, 4.0f);
                g.setColour (Colours::white.withAlpha (0.35f)); g.fillRect (gr.getX(), gy (target), gr.getWidth(), 1.0f);
                g.setColour (label()); g.setFont (FontOptions (UI::fs (9.0f)));
                g.drawText ("last 60 s", gr.reduced (6, 2), Justification::topLeft);
                auto n = (int) s.hist.size(), from = jmax (0, n - 600);
                Path p;
                bool pen = false;            // (c4-5: a new line after a part that was not measured)
                for (int i = from; i < n; ++i)
                {
                    if (s.hist[(size_t) i] < -99) { pen = false; continue; }
                    auto x = gr.getRight() - gr.getWidth() * (float) (n - 1 - i) / 600.0f;
                    auto y = gy (s.hist[(size_t) i]);
                    if (! std::exchange (pen, true)) p.startNewSubPath (x, y); else p.lineTo (x, y);
                }
                g.setColour (lufsColour (s.S, target)); g.strokePath (p, PathStrokeType (1.6f));
            }
            g.setColour (Colour (0xff282828)); g.fillRoundedRectangle (bar, 4.0f);
            auto x = [&] (float d) { return bar.getX() + bar.getWidth() * jlimit (0.0f, 1.0f, (d + 12.0f) / 18.0f); };
            g.setColour (Colour (0xff48c25a).withAlpha (0.35f)); g.fillRect (Rectangle<float> (x (-1), bar.getY(), x (1) - x (-1), bar.getHeight()));
            if (s.S > -99) { g.setColour (lufsColour (s.S, target)); g.fillRoundedRectangle (Rectangle<float> (x (s.S - target) - 2, bar.getY() - 2, 4, bar.getHeight() + 4), 2.0f); }
            g.setColour (Colours::white.withAlpha (0.6f)); g.fillRect (x (0), bar.getY(), 1.0f, bar.getHeight());
        }
    }

    // Clarity-style radar: one turn = 4 minutes of short-term loudness, outer ring = momentary
    inline void radar (Graphics& g, Rectangle<float> r, const MasterDash::Snap& s, float target)
    {
        auto in = card (g, r, "Loudness radar  (4 min)");
        auto sz = jmin (in.getWidth(), in.getHeight());
        auto c = in.withSizeKeepingCentre (sz, sz).getCentre();
        auto R = sz * 0.5f - 4.0f, inner = R * 0.18f, outerRing = R * 0.88f;
        const float lo = target - 24.0f, hi = target + 6.0f;
        auto rad = [&] (float lufs) { return inner + (outerRing - inner) * jlimit (0.0f, 1.0f, (lufs - lo) / (hi - lo)); };
        for (float d = -24; d <= 6; d += 6)
        {
            g.setColour (Colours::white.withAlpha (d == 0 ? 0.25f : 0.07f));
            g.drawEllipse (Rectangle<float> (rad (target + d) * 2, rad (target + d) * 2).withCentre (c), d == 0 ? 1.4f : 1.0f);
        }
        const int perTurn = 2400;                       // 4 minutes at 10 values a second
        auto n = (int) s.hist.size();
        auto start = jmax (0, n - perTurn);
        const int gone = jmax (0, s.histTotal - n);      // (ui-27: values that are no longer kept)
        for (int i = start; i < n; ++i)
        {
            auto v = s.hist[(size_t) i];
            if (v < -99) continue;
            auto a0 = MathConstants<float>::twoPi * (float) ((gone + i) % perTurn) / perTurn, a1 = a0 + MathConstants<float>::twoPi / perTurn * 1.6f;
            Path p; p.addPieSegment (Rectangle<float> (rad (v) * 2, rad (v) * 2).withCentre (c), a0, a1, inner / rad (v));
            g.setColour (lufsColour (v, target).withAlpha (0.85f)); g.fillPath (p);
        }
        // the sweep line
        auto now = MathConstants<float>::twoPi * (float) ((gone + n) % perTurn) / perTurn;
        g.setColour (Colours::white.withAlpha (0.5f));
        g.drawLine (c.x, c.y, c.x + R * 0.9f * std::sin (now), c.y - R * 0.9f * std::cos (now), 1.2f);
        // momentary on the outer ring
        if (s.M > -99)
        {
            Path ring; ring.addCentredArc (c.x, c.y, R - 2, R - 2, 0, 0, MathConstants<float>::twoPi * jlimit (0.0f, 1.0f, (s.M - lo) / (hi - lo)), true);
            g.setColour (lufsColour (s.M, target)); g.strokePath (ring, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (Colours::white); g.setFont (FontOptions (sz * 0.11f, Font::bold));
        g.drawText (num (s.I), Rectangle<float> (sz * 0.5f, sz * 0.14f).withCentre (c.translated (0, -sz * 0.03f)), Justification::centred);
        g.setColour (label()); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
        g.drawText ("I  LUFS", Rectangle<float> (inner * 2.4f, 12.0f).withCentre (c.translated (0, sz * 0.06f)), Justification::centred);
    }

    inline void meters (Graphics& g, Rectangle<float> r, const MasterDash::Snap& s)
    {
        auto in = card (g, r, "Levels  L / R");
        auto bottom = in.removeFromBottom (96.0f);
        auto scale = in.removeFromLeft (26.0f);
        auto toY = [&] (float d) { return in.getBottom() - in.getHeight() * jlimit (0.0f, 1.0f, (d + 60.0f) / 60.0f); };
        g.setFont (FontOptions (UI::fs (9.5f)));
        for (int d = 0; d >= -60; d -= 6)
        {
            g.setColour (label()); g.drawText (String (d), Rectangle<float> (scale.getX(), toY ((float) d) - 6, 22, 12), Justification::centredRight);
            g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (in.getX(), toY ((float) d), in.getWidth(), 1.0f);
        }
        auto bw = in.getWidth() / 2.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto bar = Rectangle<float> (in.getX() + ch * bw + 4, in.getY(), bw - 8, in.getHeight());
            g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (bar, 3.0f);
            ColourGradient gr (Colour (0xffff5a5f), 0, toY (0), Colour (0xff3ddc84), 0, toY (-60), false);
            gr.addColour (0.10, Colour (0xffff7a2e)); gr.addColour (0.25, Colour (0xff3ddc84));
            g.setGradientFill (gr);
            g.fillRect (bar.withTop (toY (s.pk[ch])).reduced (bar.getWidth() * 0.3f, 0));            // peak (thin)
            g.setOpacity (0.85f);
            g.fillRect (bar.withTop (toY (s.rms[ch])));                                              // RMS (wide)
            g.setOpacity (1.0f);
            g.setColour (Colours::white); g.fillRect (bar.getX(), toY (s.hold[ch]) - 1.0f, bar.getWidth(), 2.0f);
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (ch == 0 ? "L" : "R", bar.withTop (bar.getBottom() + 2).withHeight (12), Justification::centred);
        }
        bottom.removeFromTop (14);
        auto line = [&] (const String& name, const String& value)
        {
            auto row = bottom.removeFromTop (16.0f);
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold)); g.drawText (name, row, Justification::centredLeft);
            g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (12.0f), Font::bold)); g.drawText (value, row, Justification::centredRight);
        };
        line ("PEAK HOLD", num (s.hold[0]) + "  /  " + num (s.hold[1]) + " dB");
        line ("RMS", num (s.rms[0]) + "  /  " + num (s.rms[1]) + " dB");
        line ("BALANCE", (std::abs (s.bal) < 0.05f ? String ("C") : (s.bal > 0 ? "R " : "L ") + String (std::abs (s.bal), 1)) + " dB     width " + String (roundToInt (s.width * 100)) + " %");
        line ("CORRELATION", String (s.corr, 2));
        // correlation bar (-1 .. +1)
        auto cb = bottom.removeFromTop (12.0f).reduced (0, 2);
        g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (cb, 3.0f);
        auto cx = cb.getCentreX() + cb.getWidth() * 0.5f * jlimit (-1.0f, 1.0f, s.corr);
        g.setColour (s.corr < 0 ? Colour (0xffff5a5f) : Colour (0xff3ddc84));
        g.fillRect (Rectangle<float> (jmin (cx, cb.getCentreX()), cb.getY(), std::abs (cx - cb.getCentreX()), cb.getHeight()));
        g.setColour (Colours::white.withAlpha (0.5f)); g.fillRect (cb.getCentreX(), cb.getY() - 2, 1.0f, cb.getHeight() + 4);
    }

    inline void soundField (Graphics& g, Rectangle<float> r, const MasterDash::Snap& s)
    {
        auto in = card (g, r, "Sound field");
        auto sz = jmin (in.getWidth(), in.getHeight());
        auto a = in.withSizeKeepingCentre (sz, sz);
        auto c = a.getCentre();
        g.setColour (Colours::white.withAlpha (0.07f));
        g.drawEllipse (a.reduced (2), 1.0f);
        g.drawLine (c.x, a.getY(), c.x, a.getBottom()); g.drawLine (a.getX(), c.y, a.getRight(), c.y);
        g.drawLine (a.getX() + sz * 0.15f, a.getY() + sz * 0.15f, a.getRight() - sz * 0.15f, a.getBottom() - sz * 0.15f);
        g.drawLine (a.getRight() - sz * 0.15f, a.getY() + sz * 0.15f, a.getX() + sz * 0.15f, a.getBottom() - sz * 0.15f);
        g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText ("M", Rectangle<float> (20, 12).withCentre ({ c.x, a.getY() + 8 }), Justification::centred);
        g.drawText ("L", Rectangle<float> (20, 12).withCentre ({ a.getX() + sz * 0.17f, a.getY() + sz * 0.13f }), Justification::centred);
        g.drawText ("R", Rectangle<float> (20, 12).withCentre ({ a.getRight() - sz * 0.17f, a.getY() + sz * 0.13f }), Justification::centred);
        g.drawText ("S", Rectangle<float> (20, 12).withCentre ({ a.getX() + 8, c.y }), Justification::centred);
        for (size_t i = 0; i < s.sx.size(); ++i)
        {
            auto alpha = 0.15f + 0.85f * (float) i / (float) s.sx.size();
            g.setColour (Colour (0xff86dcc6).withAlpha (alpha));
            g.fillEllipse (c.x + s.sx[i] * sz * 0.45f - 1.2f, c.y - s.sy[i] * sz * 0.45f - 1.2f, 2.4f, 2.4f);
        }
    }

    // Clarity M style: integrated big, the full list of numbers, L / R true-peak bars, correlation,
    // mono downmix deviation and the two warning lights (true peak over, loudness over)
    inline void clarity (Graphics& g, Rectangle<float> r, const MasterDash::Snap& s)
    {
        auto& pr = MasterDash::presets()[(size_t) s.preset];
        auto in = card (g, r, String ("Loudness  ") + pr.name + "  ·  target " + String ((int) pr.target) + "  ·  TP " + String ((int) pr.tpLimit)
                        + (s.paused ? "  ·  PAUSED" : ""));
        auto red = Colour (0xffff5a5f);
        auto lights = in.removeFromTop (24.0f);
        auto light = [&] (Rectangle<float> a, bool on, const String& t)
        {
            g.setColour (on ? red : Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (a, 4.0f);
            g.setColour (on ? Colours::white : label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (t, a, Justification::centred);
        };
        light (lights.removeFromLeft (120.0f), s.overTP, "TRUE PEAK OVER");
        lights.removeFromLeft (8.0f);
        light (lights.removeFromLeft (120.0f), s.overLoud, "LOUDNESS OVER");
        g.setColour (label()); g.setFont (FontOptions (UI::fs (11.0f)));
        g.drawText (String::formatted ("%d:%02d", (int) s.secs / 60, (int) s.secs % 60), lights, Justification::centredRight);
        in.removeFromTop (8.0f);
        auto bars = in.removeFromRight (jmin (120.0f, in.getWidth() * 0.28f));
        in.removeFromRight (12.0f);
        auto meters = in.removeFromBottom (64.0f);
        // numbers
        auto big = in.removeFromTop (in.getHeight() * 0.28f);
        g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
        g.drawText ("INTEGRATED", big.removeFromTop (14.0f), Justification::centredLeft);
        g.setColour (lufsColour (s.I, pr.target)); g.setFont (FontOptions (jmin (44.0f, big.getHeight() * 0.8f), Font::bold));
        g.drawText (num (s.I) + " LUFS", big, Justification::centredLeft);
        const std::pair<const char*, String> rows[] = {
            { "Momentary", num (s.M) + " LUFS" }, { "Short-term", num (s.S) + " LUFS" }, { "Loudness range (LRA)", num (s.LRA) + " LU" },
            { "Max true peak", num (s.TP) + " dBTP" }, { "Max momentary", num (s.mMax) + " LUFS" }, { "Max short-term", num (s.sMax) + " LUFS" },
            { "Peak to loudness (PLR)", (s.TP > -99 && s.I > -99 ? String (s.TP - s.I, 1) : String ("-")) + " LU" } };
        auto rh = in.getHeight() / 7.0f;
        for (auto& [name, v] : rows)
        {
            auto row = in.removeFromTop (rh);
            g.setColour (Colours::white.withAlpha (0.04f)); g.fillRect (row.removeFromBottom (1.0f));
            g.setColour (Colour (0xffbbbbbb)); g.setFont (FontOptions (jmin (14.0f, rh * 0.45f)));
            g.drawText (name, row, Justification::centredLeft);
            bool bad = (String (name) == "Max true peak" && s.overTP) || (String (name) == "Max short-term" && pr.maxShort > -90 && s.sMax > pr.maxShort);
            g.setColour (bad ? red : Colours::white); g.setFont (FontOptions (jmin (16.0f, rh * 0.5f), Font::bold));
            g.drawText (v, row, Justification::centredRight);
        }
        // correlation and mono downmix
        auto hm = [&] (Rectangle<float> a, const String& name, float v, float lo, float hi, const String& text, Colour col)
        {
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            auto t = a.removeFromTop (14.0f);
            g.drawText (name, t, Justification::centredLeft); g.drawText (text, t, Justification::centredRight);
            a = a.withSizeKeepingCentre (a.getWidth(), 8.0f);
            g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (a, 3.0f);
            auto X = [&] (float x) { return a.getX() + a.getWidth() * (jlimit (lo, hi, x) - lo) / (hi - lo); };
            g.setColour (col); g.fillRoundedRectangle (Rectangle<float> (jmin (X (0), X (v)), a.getY(), std::abs (X (v) - X (0)) + 2.0f, a.getHeight()), 3.0f);
            g.setColour (Colours::white.withAlpha (0.5f)); g.fillRect (X (0), a.getY() - 2.0f, 1.0f, a.getHeight() + 4.0f);
        };
        meters.removeFromTop (6.0f);
        hm (meters.removeFromTop (28.0f), "PHASE CORRELATION", s.corr, -1, 1, String (s.corr, 2), s.corr < 0 ? red : Colour (0xff3ddc84));
        hm (meters, "MONO DOWNMIX", s.downmix, -12, 3, String (s.downmix, 1) + " LU",
            s.downmix < -6 ? red : (s.downmix < -3 ? Colour (0xffff7a2e) : Colour (0xff3ddc84)));
        // L / R true peak bars, -60 .. +3 dBTP
        auto scale = bars.removeFromLeft (24.0f);
        auto Y = [&] (float d) { return bars.getY() + bars.getHeight() * (3.0f - jlimit (-60.0f, 3.0f, d)) / 63.0f; };
        g.setFont (FontOptions (UI::fs (9.0f)));
        for (float d : { 3.0f, 0.0f, -6.0f, -12.0f, -20.0f, -30.0f, -40.0f, -60.0f })
        {
            g.setColour (label()); g.drawText (String ((int) d), scale.withY (Y (d) - 6).withHeight (12).withTrimmedRight (3), Justification::centredRight);
            g.setColour (Colours::white.withAlpha (0.05f)); g.fillRect (bars.getX(), Y (d), bars.getWidth(), 1.0f);
        }
        auto w = (bars.getWidth() - 6.0f) / 2.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto bar = Rectangle<float> (bars.getX() + (float) ch * (w + 6.0f), bars.getY(), w, bars.getHeight() - 14.0f);
            g.setColour (Colour (0xff121212)); g.fillRoundedRectangle (bar, 3.0f);
            ColourGradient gr (Colour (0xff3ddc84), 0, bar.getBottom(), Colour (0xffff7a2e), 0, Y (-6), false);
            g.setGradientFill (gr);
            auto y = jmin (bar.getBottom(), Y (s.tp[ch]));
            g.fillRoundedRectangle (Rectangle<float> (bar.getX(), y, w, bar.getBottom() - y), 3.0f);
            if (s.tp[ch] > pr.tpLimit) { g.setColour (red); g.fillRect (bar.getX(), Y (s.tp[ch]), w, Y (pr.tpLimit) - Y (s.tp[ch])); }
            g.setColour (s.tpHold[ch] > pr.tpLimit ? red : Colours::white); g.fillRect (bar.getX(), Y (s.tpHold[ch]) - 1.0f, w, 2.0f);
            g.setColour (label()); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText (ch == 0 ? "L" : "R", Rectangle<float> (bar.getX(), bar.getBottom() + 1, w, 13), Justification::centred);
        }
        g.setColour (red.withAlpha (0.7f)); g.fillRect (bars.getX(), Y (pr.tpLimit), bars.getWidth(), 1.0f);
    }

    // 1/3-octave bars (RTA) from the detailed curve
    inline void rta (Graphics& g, Rectangle<float> r, const std::vector<float>& db)
    {
        if (db.size() != (size_t) HQSpectrum::points) return;
        auto plot = r.withTrimmedLeft (40.0f).withTrimmedBottom (22.0f).withTrimmedRight (8.0f);
        const float top = -6.0f, bot = -96.0f;
        auto Y = [&] (float d) { return plot.getY() + plot.getHeight() * (top - jlimit (bot, top, d)) / (top - bot); };
        const int bands = 31;
        auto bw = plot.getWidth() / bands;
        for (int b = 0; b < bands; ++b)
        {
            auto fc = 20.0f * std::pow (2.0f, (float) b / 3.0f);
            auto i0 = (int) HQSpectrum::indexOf (fc / std::pow (2.0f, 1.0f / 6.0f)), i1 = (int) HQSpectrum::indexOf (fc * std::pow (2.0f, 1.0f / 6.0f));
            double e = 0; int n = 0;
            for (int i = jmax (0, i0); i <= jmin (HQSpectrum::points - 1, i1); ++i) { e += std::pow (10.0, db[(size_t) i] / 10.0); ++n; }
            auto v = n > 0 ? (float) (10.0 * std::log10 (e / n)) : -120.0f;
            auto bar = Rectangle<float> (plot.getX() + b * bw + 1.5f, Y (v), bw - 3.0f, plot.getBottom() - Y (v));
            ColourGradient gr (Colour (0xff86dcc6), 0, plot.getBottom(), Colour (0xffeea3c4), 0, plot.getY(), false);
            gr.addColour (0.5, Colour (0xff86b4f2));
            g.setGradientFill (gr); g.fillRoundedRectangle (bar, 2.0f);
        }
    }
}
