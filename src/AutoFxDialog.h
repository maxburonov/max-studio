#pragma once
// Item > Auto FX... (2026-11-08, design/autofx_mock.png): the vocal throws of a finished song made for the selected
// vocal clip - delays, ping-pong, pitch echoes, a word repeated through a filter, stutters, reverb throws, auto-pan at
// the phrase ends, and (the user, 16:51) FX under the voice while it sings: a word echo, an octave or whisper double, a
// delay/reverb bed, a gate on the long note, a harmony. All on the project's tempo. The DSP is maxdsp/AutoFx (our
// own, no plug-in); the result is ordinary clips on FX tracks in one "AUTO FX" bus folder (Undo takes it all back).
#include "Common.h"
#include "maxdsp/AutoFx.h"

namespace AutoFxUI
{
    namespace af = maxdsp::autofx;

    // one saturated colour a kind (no yellow / amber)
    inline Colour kindColour (int k)
    {
        static const uint32 c[af::numKinds] = { 0xff2563ff, 0xff00a8ff, 0xff00c9b7, 0xff7c3aed, 0xffff1f5a, 0xffb026ff, 0xff00c853,
                                                0xffff2ec4, 0xffff3d2e, 0xff5b5bff, 0xff14b8a6, 0xffff4500, 0xffe11dff,
                                                0xffa21caf, 0xff0ea5e9,  0xff22d3ee, 0xffff2d95 };
        return Colour (k >= 0 && k < af::numKinds ? c[k] : 0xff888888);
    }
    inline const char* kindTitle (int k)
    {
        static const char* n[af::numKinds] = { "Delay Throw", "Ping-Pong", "Pitch Echo", "Word Repeat", "Stutter", "Reverb Throw", "Auto-Pan",
                                               "Word Echo", "Octave Double", "Whisper Double", "Delay Bed", "Gate Chop", "Harmony",
                                               "Reverse Swell", "Gap Fill", "Ducked Wash", "Beat Pump" };
        return k >= 0 && k < af::numKinds ? n[k] : "FX";
    }
    inline const char* kindHelp (int k)
    {
        static const char* n[af::numKinds] = {
            "The last syllable into a tempo delay that fills the gap",
            "Echoes left and right in turn",
            "Echoes an octave up or down",
            "The whole last word repeated, a filter closing in",
            "The last syllable repeated on the grid, rising",
            "A 1.8 s stereo tail, pre-delay 1/32",
            "The last word sweeps left to right",
            "A word in the middle echoes left, then right",
            "The last two words an octave down / up, quietly",
            "The line breathy and thin, to one side",
            "The whole line into a quiet delay and room",
            "The longest note gated on the grid",
            "The longest note doubled a 5th / 3rd / 6th up, in the key",
            "The first word's reverb backwards, swelling into it",
            "A word echoed in a gap of 2 bars and more",
            "The last word blooms into a big reverb in the gap, ducked by the next line",
            "The line in a wide room and delay, pumping on the beat like a side-chain" };
        return k >= 0 && k < af::numKinds ? n[k] : "";
    }

    // the vocal and what was found in it (made once, when the dialog opens)
    struct Source
    {
        std::vector<float> mono;
        double sampleRate = 44100.0, length = 0.0;
        std::vector<af::Phrase> phrases;
        af::TempoMap tempo;
        std::function<bool (double)> sectionEnd;
        std::function<double (double)> sectionDensity;
        af::Key key;                                         // the project's key, else found in the vocal (once)     // the chorus more, a verse fewer (the arranger's names)
        String name, tempoText;
    };

    // the settings as JSON (remembered, and the presets of "My Styles")
    inline var toVar (const af::Settings& s, bool liveBus)
    {
        auto* o = new DynamicObject();
        String on, ch;
        for (int k = 0; k < af::numKinds; ++k) { on << (s.on[k] ? "1" : "0"); ch << (k ? "," : "") << s.choice[k]; }
        o->setProperty ("on", on); o->setProperty ("choice", ch); o->setProperty ("style", (int) s.style);
        o->setProperty ("wordFilter", s.wordFilter); o->setProperty ("density", s.density); o->setProperty ("level", s.levelDb);
        o->setProperty ("variety", s.variety); o->setProperty ("underDensity", s.underDensity); o->setProperty ("underLevel", s.underLevelDb);
        o->setProperty ("underVariety", s.underVariety); o->setProperty ("startDensity", s.startDensity); o->setProperty ("fillDensity", s.fillDensity);
        o->setProperty ("washDensity", s.washDensity); o->setProperty ("pumpDensity", s.pumpDensity);
        o->setProperty ("liveBus", liveBus);
        return var (o);
    }
    inline af::Settings fromVar (const var& v, bool* liveBus = nullptr)
    {
        af::Settings s;
        if (! v.isObject()) return s;
        auto on = v["on"].toString(); auto chs = StringArray::fromTokens (v["choice"].toString(), ",", {});
        for (int k = 0; k < af::numKinds; ++k)
        {
            if (on.length() > k) s.on[k] = on[k] != '0';
            if (chs.size() > k) s.choice[k] = chs[k].getIntValue();
        }
        auto num = [&] (const char* key, double d) { return v.hasProperty (key) ? (double) v[key] : d; };
        s.style = (af::Style) jlimit (0, (int) af::Style::numStyles - 1, (int) num ("style", (int) s.style));
        s.wordFilter = (int) num ("wordFilter", s.wordFilter); s.density = num ("density", s.density); s.levelDb = num ("level", s.levelDb);
        s.variety = (int) num ("variety", s.variety); s.underDensity = num ("underDensity", s.underDensity); s.underLevelDb = num ("underLevel", s.underLevelDb);
        s.underVariety = (int) num ("underVariety", s.underVariety); s.startDensity = num ("startDensity", s.startDensity); s.fillDensity = num ("fillDensity", s.fillDensity);
        s.washDensity = num ("washDensity", s.washDensity); s.pumpDensity = num ("pumpDensity", s.pumpDensity);
        if (liveBus) *liveBus = v.hasProperty ("liveBus") ? (bool) v["liveBus"] : true;
        return s;
    }
    inline var presets() { auto v = JSON::parse (Settings::get().getValue ("autofx.presets", "{}")); return v.isObject() ? v : var (new DynamicObject()); }
    inline void setPresets (const var& v) { Settings::get().setValue ("autofx.presets", JSON::toString (v, true)); }

    // the settings are remembered (not the seed: every opening is a new roll unless Random is not pressed)
    inline af::Settings loadOld()
    {
        af::Settings s;
        auto& p = Settings::get();
        auto on = p.getValue ("autofx.on", {}), ch = p.getValue ("autofx.choice", {});
        auto chs = StringArray::fromTokens (ch, ",", {});
        for (int k = 0; k < af::numKinds; ++k)
        {
            if (on.length() > k) s.on[k] = on[k] != '0';
            if (chs.size() > k) s.choice[k] = chs[k].getIntValue();
        }
        s.wordFilter = p.getIntValue ("autofx.wordFilter", s.wordFilter);
        s.density = p.getDoubleValue ("autofx.density", s.density);
        s.levelDb = p.getDoubleValue ("autofx.level", s.levelDb);
        s.variety = p.getIntValue ("autofx.variety", s.variety);
        s.underDensity = p.getDoubleValue ("autofx.underDensity", s.underDensity);
        s.underLevelDb = p.getDoubleValue ("autofx.underLevel", s.underLevelDb);
        s.underVariety = p.getIntValue ("autofx.underVariety", s.underVariety);
        s.seed = (uint32_t) p.getIntValue ("autofx.seed", (int) s.seed);
        s.style = (af::Style) jlimit (0, (int) af::Style::numStyles - 1, p.getIntValue ("autofx.style", (int) af::Style::reference));   // (new: the measured works)
        return s;
    }
    inline af::Settings load (bool* liveBus = nullptr)
    {
        auto j = Settings::get().getValue ("autofx.settings", {});
        if (j.isEmpty()) { if (liveBus) *liveBus = true; return loadOld(); }
        auto s = fromVar (JSON::parse (j), liveBus);
        s.seed = (uint32_t) Settings::get().getIntValue ("autofx.seed", (int) s.seed);
        return s;
    }
    inline void save (const af::Settings& s, bool liveBus)
    {
        Settings::get().setValue ("autofx.settings", JSON::toString (toVar (s, liveBus), true));
        Settings::get().setValue ("autofx.seed", (int) s.seed);
    }
    inline void saveOld (const af::Settings& s)
    {
        auto& p = Settings::get();
        String on, ch;
        for (int k = 0; k < af::numKinds; ++k) { on << (s.on[k] ? "1" : "0"); ch << (k ? "," : "") << s.choice[k]; }
        p.setValue ("autofx.on", on); p.setValue ("autofx.choice", ch);
        p.setValue ("autofx.wordFilter", s.wordFilter); p.setValue ("autofx.density", s.density); p.setValue ("autofx.level", s.levelDb);
        p.setValue ("autofx.variety", s.variety); p.setValue ("autofx.underDensity", s.underDensity); p.setValue ("autofx.underLevel", s.underLevelDb);
        p.setValue ("autofx.underVariety", s.underVariety); p.setValue ("autofx.seed", (int) s.seed);
        p.setValue ("autofx.style", (int) s.style);
    }

    //==========================================================================
    class Dialog : public Component, private Timer
    {
    public:
        // the settings, the FX as shown (locked ones included) and whether the AUTO FX bus gets its live plug-ins
        std::function<void (const af::Settings&, const std::vector<af::Event>&, bool)> onCreate;
        // Listen: the app plays the project from `from` seconds (on the vocal's time line) and adds this FX mix to it;
        // `onStop` ends it; `playPos` says where it is (seconds on the vocal's time line, < 0: not playing)
        std::function<void (std::shared_ptr<AudioBuffer<float>>, double sampleRate, double from)> onPlay;
        std::function<void()> onStop;
        std::function<double()> playPos;

        explicit Dialog (std::shared_ptr<Source> src) : source (std::move (src))
        {
            settings = load (&liveBus);
            if (source != nullptr) { settings.keyTonic = source->key.tonic; settings.keyMinor = source->key.minor; }
            for (auto* b : { &random, &cancel, &create, &mine }) addAndMakeVisible (*b);
            addAndMakeVisible (live);
            live.setToggleState (liveBus, dontSendNotification);
            live.onClick = [this] { liveBus = live.getToggleState(); regenerate(); };
            mine.onClick = [this] { presetMenu(); };
            addAndMakeVisible (listen);
            listen.setClickingTogglesState (false);
            listen.onClick = [this] { if (playing) stopListening(); else startListening(); };
            ticker.f = [this]
            {
                if (playing && playPos)
                {
                    const double p = playPos();
                    if (p < 0) { stopListening (false); return; }      // the transport was stopped elsewhere
                    playAt = p;
                }
                repaint (previewArea);
            };
            create.setToggleState (true, dontSendNotification);
            create.setClickingTogglesState (false);
            random.onClick = [this]
            {
                settings.seed = (uint32_t) Random::getSystemRandom().nextInt (999999) + 1;
                regenerate();
            };
            cancel.onClick = [this] { close(); };
            create.onClick = [this]
            {
                save (settings, liveBus);
                auto cb = onCreate; auto s = settings; auto ev = events; auto lb = liveBus;
                close();
                if (cb) cb (s, ev, lb);
            };
            auto knob = [this] (Slider& k, double lo, double hi, double step, double v, const String& suffix, std::function<void (double)> set)
            {
                addAndMakeVisible (k);
                k.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
                k.setTextBoxStyle (Slider::TextBoxBelow, false, 64, 18);
                k.setRange (lo, hi, step);
                k.setTextValueSuffix (suffix);
                k.setValue (v, dontSendNotification);
                k.onValueChange = [this, &k, set] { set (k.getValue()); startTimer (120); };
            };
            knob (density, 0, 100, 1, settings.density * 100, " %", [this] (double v) { settings.density = v / 100.0; });
            knob (level, -20, 0, 0.5, settings.levelDb, " dB", [this] (double v) { settings.levelDb = v; });
            knob (variety, 1, 7, 1, settings.variety, {}, [this] (double v) { settings.variety = (int) v; });
            knob (underDensity, 0, 100, 1, settings.underDensity * 100, " %", [this] (double v) { settings.underDensity = v / 100.0; });
            knob (underLevel, -26, -6, 0.5, settings.underLevelDb, " dB", [this] (double v) { settings.underLevelDb = v; });
            knob (underVariety, 1, 6, 1, settings.underVariety, {}, [this] (double v) { settings.underVariety = (int) v; });
            knob (startDensity, 0, 100, 1, settings.startDensity * 100, " %", [this] (double v) { settings.startDensity = v / 100.0; });
            knob (fillDensity, 0, 100, 1, settings.fillDensity * 100, " %", [this] (double v) { settings.fillDensity = v / 100.0; });
            setSize (1080, 840);         // (+ the DUCKING rows, 2026-11-10)
            regenerate();
        }

        // what would be made now (the preview; Create makes the same, the seed decides)
        const std::vector<af::Event>& preview() const { return events; }
        af::Settings& current() { return settings; }
        bool liveBusOn() const { return liveBus; }
        // lock (or unlock) the n-th FX of the preview: Random and every change keep it
        void toggleLock (size_t i)
        {
            if (i >= events.size()) return;
            auto same = [&] (const af::Event& l) { return l.phrase == events[i].phrase && l.slot() == events[i].slot(); };
            if (auto it = std::find_if (locked.begin(), locked.end(), same); it != locked.end()) locked.erase (it);
            else locked.push_back (events[i]);
            regenerate();
        }
        bool isLocked (const af::Event& e) const
        {
            return std::any_of (locked.begin(), locked.end(), [&] (const af::Event& l) { return l.phrase == e.phrase && l.slot() == e.slot() && l.start == e.start && l.label == e.label; });
        }
        int numLocked() const { return (int) locked.size(); }
        ~Dialog() override { if (playing && onStop) onStop(); *alive = false; pool.removeAllJobs (true, 10000); }

        // the FX alone, mixed, as they will sound (with the live bus: ducked by the vocal as its compressor will -
        // -30 dB threshold, 4:1, 5 ms / 250 ms - so what is heard here is what Create makes)
        std::shared_ptr<AudioBuffer<float>> fxMix() const
        {
            if (source == nullptr) return {};
            size_t len = source->mono.size();
            for (auto& e : events) len = std::max (len, (size_t) std::max (0.0, e.start * source->sampleRate) + e.left.size());
            auto b = std::make_shared<AudioBuffer<float>> (2, (int) len);
            b->clear();
            for (auto& e : events)
            {
                const long at = (long) std::lround (e.start * source->sampleRate);
                for (size_t i = 0; i < e.left.size(); ++i)
                {
                    const long j = at + (long) i;
                    if (j < 0 || j >= (long) len) continue;
                    b->addSample (0, (int) j, e.left[i]); b->addSample (1, (int) j, e.right[i]);
                }
            }
            if (liveBus)
            {
                const double sr = source->sampleRate, aC = std::exp (-1.0 / (0.005 * sr)), rC = std::exp (-1.0 / (0.25 * sr));
                double env = 0;
                for (int i = 0; i < b->getNumSamples(); ++i)
                {
                    const double x = (size_t) i < source->mono.size() ? std::abs (source->mono[(size_t) i]) : 0.0;
                    env = x > env ? aC * env + (1 - aC) * x : rC * env + (1 - rC) * x;
                    const double over = 20.0 * std::log10 (env + 1e-9) + 30.0;
                    const float g = over > 0 ? (float) std::pow (10.0, -over * 0.75 / 20.0) : 1.0f;
                    b->setSample (0, i, b->getSample (0, i) * g); b->setSample (1, i, b->getSample (1, i) * g);
                }
            }
            return b;
        }
        // opened again on an AUTO FX made before: its settings, seed, and the FX as they are on its tracks (nothing is
        // rolled again until something is changed)
        void restore (const af::Settings& st, bool live_, std::vector<af::Event> current)
        {
            ++genId;                                           // (the first roll of the constructor is not wanted)
            const auto key = settings;
            settings = st; settings.keyTonic = key.keyTonic; settings.keyMinor = key.keyMinor;
            liveBus = live_; live.setToggleState (liveBus, dontSendNotification);
            density.setValue (settings.density * 100, dontSendNotification); level.setValue (settings.levelDb, dontSendNotification);
            variety.setValue (settings.variety, dontSendNotification); underDensity.setValue (settings.underDensity * 100, dontSendNotification);
            underLevel.setValue (settings.underLevelDb, dontSendNotification); underVariety.setValue (settings.underVariety, dontSendNotification);
            startDensity.setValue (settings.startDensity * 100, dontSendNotification); fillDensity.setValue (settings.fillDensity * 100, dontSendNotification);
            events = std::move (current); locked.clear();
            restored = true; computing = false; create.setEnabled (true);
            repaint();
        }
        bool isListening() const { return playing; }
        void startListening()
        {
            if (! onPlay) return;
            playing = true; playAt = listenFrom;
            listen.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xa0  Stop")));
            onPlay (fxMix(), source ? source->sampleRate : 44100.0, listenFrom);
            ticker.startTimerHz (30);
        }
        void stopListening (bool tellApp = true)
        {
            if (! playing) return;
            playing = false;
            ticker.stopTimer();
            listen.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xb6  Listen")));
            if (tellApp && onStop) onStop();
            repaint();
        }
        // the preview made again in the background (a long vocal takes a second; the window stays live; the last
        // request wins); Create waits for it
        void regenerate()
        {
            if (source == nullptr || source->mono.empty()) { events.clear(); repaint(); return; }
            auto st = settings; st.duck = ! liveBus;          // a live ducking compressor on the bus does it instead
            const int id = ++genId;
            restored = false;
            computing = true; create.setEnabled (false); repaint();
            auto src = source; auto lk = locked; auto alive_ = alive;
            Component::SafePointer<Dialog> safe (this);
            pool.removeAllJobs (false, 0);                      // a request still waiting is not needed any more
            pool.addJob ([src, lk, st, id, alive_, safe]
            {
                auto ev = af::mergeLocked (lk, af::generate (src->mono.data(), src->mono.size(), src->sampleRate, src->phrases, src->tempo, st, src->sectionEnd, src->sectionDensity));
                MessageManager::callAsync ([safe, id, alive_, ev = std::move (ev)]() mutable
                {
                    if (! *alive_ || safe == nullptr || id != safe->genId) return;
                    safe->events = std::move (ev); safe->computing = false; safe->create.setEnabled (true); safe->repaint();
                    if (safe->playing && safe->onPlay) safe->onPlay (safe->fxMix(), safe->source->sampleRate, safe->playAt);
                });
            });
        }
        // the same, now (tests)
        void regenerateNow()
        {
            ++genId;
            auto st = settings; st.duck = ! liveBus;
            if (source != nullptr && ! source->mono.empty())
                events = af::mergeLocked (locked, af::generate (source->mono.data(), source->mono.size(), source->sampleRate, source->phrases, source->tempo, st,
                                                                source->sectionEnd, source->sectionDensity));
            else events.clear();
            computing = false; create.setEnabled (true);
            repaint();
        }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg1);
            // header
            g.setColour (P().bg2); g.fillRect (0, 0, getWidth(), headerH);
            g.setColour (P().line); g.fillRect (0, headerH - 1, getWidth(), 1);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (17.0f), Font::bold));
            g.drawText ("Auto FX", 18, 0, 90, headerH, Justification::centredLeft);
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.5f)));
            const String dot (CharPointer_UTF8 ("  \xc2\xb7  "));
            String info; info << "\"" << (source ? source->name : String()) << "\"" << dot << (source ? (int) source->phrases.size() : 0) << " phrases" << dot
                              << (computing ? String (CharPointer_UTF8 ("making\xe2\x80\xa6")) : String ((int) events.size()) + " FX" + (restored ? "  (as made)" : ""));
            g.drawText (info, 108, 0, 220, headerH, Justification::centredLeft, true);
            auto pillR = Rectangle<int> (332, 14, 214, headerH - 28);
            g.setColour (P().bg3); g.fillRoundedRectangle (pillR.toFloat(), 6.0f);
            g.setColour (P().text); g.drawText (source ? source->tempoText : String(), pillR, Justification::centred);

            // the list
            for (auto& r : rows) paintRow (g, r);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText ("PHRASE ENDS", density.getX(), knobArea.getY() - 2, density.getWidth() * 3, 14, Justification::centred);
            g.drawText ("UNDER THE VOICE", underDensity.getX(), knobArea.getY() - 2, underDensity.getWidth() * 3, 14, Justification::centred);
            g.drawText ("SWELL / FILL", startDensity.getX(), knobArea.getY() - 2, startDensity.getWidth() * 2, 14, Justification::centred);
            g.setFont (FontOptions (UI::fs (10.0f)));
            const char* kn[8] = { "DENSITY", "LEVEL", "VARIETY", "DENSITY", "LEVEL", "VARIETY", "SWELLS", "FILLS" };
            Slider* ks[8] = { &density, &level, &variety, &underDensity, &underLevel, &underVariety, &startDensity, &fillDensity };
            for (int i = 0; i < 8; ++i) g.drawText (kn[i], ks[i]->getX(), ks[i]->getBottom(), ks[i]->getWidth(), 14, Justification::centred);
            g.setColour (P().line); g.fillRect (listW, headerH, 1, getHeight() - headerH);

            paintPreview (g, previewArea);
        }

        void resized() override
        {
            create.setBounds (getWidth() - 186, 12, 170, headerH - 24);
            cancel.setBounds (create.getX() - 96, 12, 86, headerH - 24);
            random.setBounds (cancel.getX() - 106, 12, 96, headerH - 24);
            mine.setBounds (random.getX() - 126, 12, 116, headerH - 24);
            // the rows
            rows.clear();
            int y = headerH + 8;
            auto section = [&] (const String& t) { rows.push_back ({ Row::header, -1, { 0, y, listW, 22 }, t }); y += 22; };
            rows.push_back ({ Row::style, -1, { 0, y, listW, 52 }, {} }); y += 52 + 4;
            section ("AT THE PHRASE ENDS - INTO THE GAP");
            for (int k = 0; k < af::firstUnderVoice; ++k)
            {
                rows.push_back ({ Row::fx, k, { 0, y, listW, rowH }, {} }); y += rowH;
                if (k == af::wordRepeat) { rows.push_back ({ Row::filter, k, { 0, y, listW, 26 }, {} }); y += 26; }
            }
            section ("UNDER THE VOICE - WHILE IT SINGS");
            for (int k = af::firstUnderVoice; k <= af::harmony; ++k) { rows.push_back ({ Row::fx, k, { 0, y, listW, rowH }, {} }); y += rowH; }
            section ("INTO A PHRASE  /  IN A LONG GAP");
            for (int k = af::reverseSwell; k <= af::gapFill; ++k) { rows.push_back ({ Row::fx, k, { 0, y, listW, rowH }, {} }); y += rowH; }
            section ("DUCKING - BREATHES WITH THE VOICE / THE BEAT");
            for (int k = af::duckedWash; k < af::numKinds; ++k) { rows.push_back ({ Row::fx, k, { 0, y, listW, rowH }, {} }); y += rowH; }
            knobArea = { 8, y + 10, listW - 16, getHeight() - y - 16 };
            const int kw = 56, kh = 56;
            Slider* ks[8] = { &density, &level, &variety, &underDensity, &underLevel, &underVariety, &startDensity, &fillDensity };
            for (int i = 0; i < 8; ++i)
            {
                const int group = i < 3 ? 0 : i < 6 ? 1 : 2, x = knobArea.getX() + group * 172 + (i - (group == 0 ? 0 : group == 1 ? 3 : 6)) * kw;
                ks[i]->setBounds (x, knobArea.getY() + 14, kw, kh);
            }
            previewArea = Rectangle<int> (listW + 12, headerH + 12, getWidth() - listW - 24, getHeight() - headerH - 24);
            live.setBounds (previewArea.getX() + 10, previewArea.getBottom() - 84, 420, 22);
            listen.setBounds (previewArea.getRight() - 128, previewArea.getBottom() - 88, 116, 28);
        }

        void mouseDown (const MouseEvent& e) override
        {
            for (size_t i = 0; i < hits.size(); ++i)
                if (hits[i].expanded (2.0f).contains (e.position)) { toggleLock (i); return; }
            // elsewhere on the time line: Listen starts there (and jumps there while it plays)
            if (lanesArea.contains (e.position) && e.position.x >= px0 && pw > 0 && source != nullptr)
            {
                listenFrom = jlimit (0.0, source->length, (double) (e.position.x - px0) / pw * source->length);
                if (playing) { stopListening(); startListening(); }
                repaint (previewArea);
                return;
            }
            for (auto& r : rows)
            {
                if (! r.area.contains (e.getPosition())) continue;
                if (r.type == Row::style)
                {
                    for (int i = 0; i < numStyleChips; ++i)
                        if (styleChip (r, i).contains (e.getPosition())) setStyle (styleOrder[i]);
                    return;
                }
                if (r.type == Row::fx)
                {
                    const auto ch = af::choices ((af::Kind) r.kind, 4);
                    for (int i = 0; i < (int) ch.size(); ++i)
                        if (chipRect (r, i, (int) ch.size()).contains (e.getPosition()))
                        { settings.choice[r.kind] = i; settings.on[r.kind] = true; settings.style = af::Style::manual; regenerate(); return; }
                    settings.on[r.kind] = ! settings.on[r.kind];
                    regenerate();
                }
                else if (r.type == Row::filter)
                    for (int i = 0; i < 3; ++i)
                        if (chipRect (r, i, 3).contains (e.getPosition())) { settings.wordFilter = i; settings.style = af::Style::manual; regenerate(); }
                return;
            }
        }

    private:
        std::shared_ptr<Source> source;
        af::Settings settings;
        std::vector<af::Event> events;
        std::vector<af::Event> locked;
        int genId = 0;
        bool restored = false;                  // opened as it was made (until the first change)
        bool computing = false;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        ThreadPool pool { 1 };
        std::vector<Rectangle<float>> hits;            // where each FX of the preview was drawn (a click locks it)
        bool liveBus = true;
        UI::FlatButton random { "Random" }, cancel { "Cancel" }, create { "Create FX Tracks" }, mine { "My Styles..." },
                       listen { String (CharPointer_UTF8 ("\xe2\x96\xb6  Listen")) };
        struct Ticker : Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } } ticker;
        bool playing = false;
        double listenFrom = 0, playAt = 0;
        float px0 = 0, pw = 0;                         // the time line's left edge and width (seconds -> x)
        Rectangle<float> lanesArea;
        ToggleButton live { "Live FX bus: EQ, reverb and ducking under the voice (adjustable)" };
        Slider density, level, variety, underDensity, underLevel, underVariety, startDensity, fillDensity;
        static constexpr int headerH = 56, listW = 470, rowH = 30;
        struct Row { enum Type { header, style, fx, filter } type; int kind; Rectangle<int> area; String text; };
        std::vector<Row> rows;
        Rectangle<int> knobArea, previewArea;

        void timerCallback() override { stopTimer(); regenerate(); }
        void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }

        // a style: the knobs to its starting values (Auto: those of the style it comes to); Manual keeps them
        void setStyle (af::Style st)
        {
            settings.style = st;
            const auto eff = source ? af::resolveStyle (st, source->tempo, source->length) : st;
            auto set = [&] (double d, double u, int v, int uv) { settings.density = d; settings.underDensity = u; settings.variety = v; settings.underVariety = uv; };
            switch (eff)
            {
                case af::Style::energetic: set (0.8, 0.6, 4, 3); break;
                case af::Style::classic:   set (0.6, 0.4, 3, 2); break;
                case af::Style::pop:       set (0.7, 0.45, 3, 2); break;
                case af::Style::trap:      set (0.8, 0.5, 4, 3); break;
                case af::Style::rnb:       set (0.6, 0.5, 3, 3); break;
                case af::Style::dance:     set (0.8, 0.5, 4, 3); break;
                case af::Style::reference: set (0.7, 0.35, 3, 2); break;    // (70 % = the works' 8.8 throws a minute)
                default: break;
            }
            density.setValue (settings.density * 100, dontSendNotification); underDensity.setValue (settings.underDensity * 100, dontSendNotification);
            variety.setValue (settings.variety, dontSendNotification); underVariety.setValue (settings.underVariety, dontSendNotification);
            regenerate();
        }
        // My Styles: the settings saved under a name (and loaded, deleted)
        void presetMenu()
        {
            PopupMenu m;
            auto all = presets();
            m.addItem ("Save these settings as...", [this]
            {
                auto* w = new AlertWindow ("My Styles", "A name for these settings", MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", "My style");
                w->addButton ("Save", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
                Component::SafePointer<Dialog> safe (this);
                w->enterModalState (true, ModalCallbackFunction::create ([safe, w] (int r)
                {
                    if (r == 1 && safe != nullptr)
                        if (auto n = w->getTextEditorContents ("name").trim(); n.isNotEmpty()) safe->savePreset (n);
                }), true);
            });
            if (auto* o = all.getDynamicObject(); o != nullptr && o->getProperties().size() > 0)
            {
                m.addSeparator();
                PopupMenu del;
                for (auto& p : o->getProperties())
                {
                    const auto name = p.name.toString();
                    m.addItem (name, [this, name] { loadPreset (name); });
                    del.addItem (name, [name] { auto v = presets(); if (auto* d = v.getDynamicObject()) d->removeProperty (name); setPresets (v); });
                }
                m.addSeparator();
                m.addSubMenu ("Delete", del);
            }
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (mine));
        }
    public:
        void savePreset (const String& name)
        {
            auto v = presets();
            if (auto* o = v.getDynamicObject()) o->setProperty (name, toVar (settings, liveBus));
            setPresets (v);
        }
        bool loadPreset (const String& name)
        {
            auto v = presets();
            if (! v.hasProperty (name)) return false;
            const auto seed = settings.seed;
            settings = fromVar (v[Identifier (name)], &liveBus); settings.seed = seed;
            live.setToggleState (liveBus, dontSendNotification);
            density.setValue (settings.density * 100, dontSendNotification); level.setValue (settings.levelDb, dontSendNotification);
            variety.setValue (settings.variety, dontSendNotification); underDensity.setValue (settings.underDensity * 100, dontSendNotification);
            underLevel.setValue (settings.underLevelDb, dontSendNotification); underVariety.setValue (settings.underVariety, dontSendNotification);
            startDensity.setValue (settings.startDensity * 100, dontSendNotification); fillDensity.setValue (settings.fillDensity * 100, dontSendNotification);
            regenerate();
            return true;
        }
    private:
        String styleNote() const
        {
            if (source == nullptr) return {};
            const auto eff = af::resolveStyle (settings.style, source->tempo, source->length);
            if (settings.style == af::Style::autoByTempo) return String (CharPointer_UTF8 ("\xe2\x86\x92 ")) + af::styleName (eff) + " (tempo)";
            if (settings.style == af::Style::manual) return "the note values as set";
            if (settings.style == af::Style::reference) return "your 24 works, measured";
            return "the style picks the note values";
        }

        // the styles on two lines: Reference (the measured works) first
        static constexpr int numStyleChips = 9;
        static constexpr af::Style styleOrder[numStyleChips] = { af::Style::reference, af::Style::autoByTempo, af::Style::pop, af::Style::trap, af::Style::rnb,
                                                                 af::Style::dance, af::Style::classic, af::Style::energetic, af::Style::manual };
        inline static const Colour styleColour[numStyleChips] = { Colour (0xff00a3c4), Colour (0xff2f7de1), Colour (0xffe0249f), Colour (0xffe8402e), Colour (0xff7c3aed),
                                                                  Colour (0xff00a84a), Colour (0xff5b5bff), Colour (0xffff1f5a), Colour (0xff5b6b7f) };
        Rectangle<int> styleChip (const Row& r, int i) const
        {
            const int line = i < 5 ? 0 : 1, n = line == 0 ? 5 : 4, k = line == 0 ? i : i - 5, w = 60, gap = 4;
            const int x0 = r.area.getRight() - 12 - 5 * w - 4 * gap + (5 - n) * (w + gap);
            return { x0 + k * (w + gap), r.area.getY() + 3 + line * 25, w, 21 };
        }
        Rectangle<int> chipRect (const Row& r, int i, int n, int w = 44) const
        {
            if (n > 4 && w == 44) w = 33;                 // (the delay's seven note values)
            const int gap = 4, x0 = r.area.getRight() - 12 - n * w - (n - 1) * gap;
            return { x0 + i * (w + gap), r.area.getCentreY() - 10, w, 20 };
        }

        void paintRow (Graphics& g, const Row& r)
        {
            if (r.type == Row::style)
            {
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
                g.drawText ("STYLE", r.area.getX() + 16, r.area.getY() + 3, 80, 15, Justification::centredLeft);
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (styleNote(), r.area.getX() + 16, r.area.getY() + 17, 140, 13, Justification::centredLeft, true);
                for (int i = 0; i < numStyleChips; ++i)
                    chip (g, styleChip (r, i), String (CharPointer_UTF8 (af::styleName (styleOrder[i]))), settings.style == styleOrder[i], styleColour[i], true);
                return;
            }
            if (r.type == Row::header)
            {
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                g.drawText (r.text, r.area.withTrimmedLeft (16), Justification::centredLeft);
                return;
            }
            const bool on = r.type == Row::filter ? settings.on[af::wordRepeat] : settings.on[r.kind];
            const auto col = kindColour (r.kind);
            if (r.type == Row::fx)
            {
                g.setColour (P().bg2.withAlpha (on ? 1.0f : 0.5f)); g.fillRoundedRectangle (r.area.reduced (8, 2).toFloat(), 5.0f);
                auto box = Rectangle<float> ((float) r.area.getX() + 18, (float) r.area.getCentreY() - 8, 16, 16);
                if (on) { g.setColour (col); g.fillRoundedRectangle (box, 4.0f); g.setColour (Colours::white); Path p; p.startNewSubPath (box.getX() + 4, box.getCentreY()); p.lineTo (box.getX() + 7, box.getBottom() - 4.5f); p.lineTo (box.getRight() - 3.5f, box.getY() + 4.5f); g.strokePath (p, PathStrokeType (1.8f)); }
                else { g.setColour (P().bg4); g.drawRoundedRectangle (box, 4.0f, 1.2f); }
                g.setColour (on ? P().text : P().text3); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
                g.drawText (String (kindTitle (r.kind)).toUpperCase(), r.area.getX() + 44, r.area.getY() + 3, 180, 15, Justification::centredLeft);
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
                const auto ch = af::choices ((af::Kind) r.kind, 4);
                const int textW = chipRect (r, 0, (int) ch.size()).getX() - (r.area.getX() + 44) - 6;
                g.drawFittedText (kindHelp (r.kind), r.area.getX() + 44, r.area.getY() + 17, textW, 13, Justification::centredLeft, 1, 0.85f);
                for (int i = 0; i < (int) ch.size(); ++i)
                    chip (g, chipRect (r, i, (int) ch.size()), String (CharPointer_UTF8 (ch[(size_t) i].first.c_str())).replace ("-", String (CharPointer_UTF8 ("\xe2\x88\x92"))),
                          on && settings.style == af::Style::manual && settings.choice[r.kind] == i, col, on && settings.style == af::Style::manual);
            }
            else
            {
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.5f)));
                g.drawText (String (CharPointer_UTF8 ("\xe2\x94\x94 its filter")), r.area.getX() + 44, r.area.getY(), 160, r.area.getHeight(), Justification::centredLeft);
                const char* f[3] = { "HP \xe2\x86\x91", "BP", "TEL" };
                for (int i = 0; i < 3; ++i) chip (g, chipRect (r, i, 3), String (CharPointer_UTF8 (f[i])), settings.style == af::Style::manual && settings.wordFilter == i, col, on && settings.style == af::Style::manual);
            }
        }
        void chip (Graphics& g, Rectangle<int> r, const String& t, bool sel, Colour col, bool on)
        {
            g.setColour (sel ? col : P().bg3.withAlpha (on ? 1.0f : 0.5f)); g.fillRoundedRectangle (r.toFloat(), 4.0f);
            g.setColour (sel ? Colours::white : (on ? P().text2 : P().text3)); g.setFont (FontOptions (UI::fs (11.0f), sel ? Font::bold : Font::plain));
            g.drawText (t, r, Justification::centred);
        }

        void paintPreview (Graphics& g, Rectangle<int> area)
        {
            g.setColour (P().bg0); g.fillRoundedRectangle (area.toFloat(), 6.0f);
            if (source == nullptr || source->length <= 0) return;
            // the lanes: the vocal, then one per kind that is used
            std::vector<int> kinds;
            for (auto& e : events) if (std::find (kinds.begin(), kinds.end(), (int) e.kind) == kinds.end()) kinds.push_back ((int) e.kind);
            std::sort (kinds.begin(), kinds.end());
            auto inner = area.reduced (8);
            auto legend = inner.removeFromBottom (60);
            auto ruler = inner.removeFromTop (18);
            const int labelW = 118, lanes = 1 + (int) kinds.size();
            const int laneH = jmin (40, inner.getHeight() / jmax (1, lanes));
            const float x0 = (float) inner.getX() + labelW, w = (float) inner.getWidth() - labelW;
            auto xOf = [&] (double t) { return x0 + (float) (t / source->length) * w; };
            px0 = x0; pw = w;
            // bar lines (every bar, or every 4 when they would crowd)
            const double b0 = source->tempo.toBeats (0.0), b1 = source->tempo.toBeats (source->length);
            const int bpb = jmax (1, source->tempo.beatsPerBar);
            const double pxPerBar = w / jmax (1.0, (b1 - b0) / bpb);
            const int every = pxPerBar < 14 ? 8 : pxPerBar < 28 ? 4 : 1;
            g.setFont (FontOptions (UI::fs (10.0f)));
            for (int bar = (int) std::ceil (b0 / bpb); bar * bpb <= b1; ++bar)
            {
                if (bar % every) continue;
                const float x = xOf (source->tempo.toSeconds (bar * (double) bpb));
                g.setColour (P().line2); g.fillRect (x, (float) ruler.getBottom(), 1.0f, (float) (laneH * lanes));
                g.setColour (P().text3); g.drawText (String (bar + 1), (int) x + 3, ruler.getY(), 40, ruler.getHeight(), Justification::centredLeft);
            }
            auto laneRect = [&] (int i) { return Rectangle<int> (inner.getX(), inner.getY() + i * laneH, inner.getWidth(), laneH); };
            for (int i = 0; i < lanes; ++i)
            {
                auto lr = laneRect (i);
                const auto c = i == 0 ? P().text3 : kindColour (kinds[(size_t) i - 1]);
                g.setColour (P().line); g.fillRect (lr.getX(), lr.getBottom() - 1, lr.getWidth(), 1);
                g.setColour (c); g.fillRoundedRectangle ((float) lr.getX() + 4, (float) lr.getY() + 8, 4.0f, (float) laneH - 16, 2.0f);
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (11.5f), Font::bold));
                g.drawText (i == 0 ? String ("VOX") : String (af::kindName ((af::Kind) kinds[(size_t) i - 1])), lr.getX() + 14, lr.getY(), labelW - 16, laneH, Justification::centredLeft, true);
            }
            // the phrases
            {
                auto lr = laneRect (0).reduced (0, 7);
                g.setColour (P().bg4);
                for (auto& p : source->phrases) g.fillRoundedRectangle (xOf (p.start), (float) lr.getY(), jmax (2.0f, xOf (p.end) - xOf (p.start)), (float) lr.getHeight(), 3.0f);
            }
            // the FX (a locked one: a white frame and a dot)
            hits.clear();
            for (auto& e : events)
            {
                const int lane = 1 + (int) (std::find (kinds.begin(), kinds.end(), (int) e.kind) - kinds.begin());
                auto lr = laneRect (lane).reduced (0, 7);
                const double len = (double) e.left.size() / source->sampleRate;
                const float a = xOf (e.start), b = jmax (a + 3.0f, xOf (e.start + len));
                Rectangle<float> r (a, (float) lr.getY(), b - a, (float) lr.getHeight());
                hits.push_back (r);
                g.setColour (kindColour (e.kind)); g.fillRoundedRectangle (r, 3.0f);
                if (isLocked (e))
                {
                    g.setColour (Colours::white); g.drawRoundedRectangle (r.expanded (1.5f), 3.5f, 2.0f);
                    g.fillEllipse (r.getX() + 3.0f, r.getY() - 6.0f, 6.0f, 6.0f);
                }
            }
            // Listen: where it starts (a small flag) and, while it plays, the playhead
            {
                const float top = (float) ruler.getY(), bot = (float) (inner.getY() + laneH * lanes);
                lanesArea = Rectangle<float> ((float) inner.getX(), top, (float) inner.getWidth(), bot - top);
                const float xs = xOf (listenFrom);
                g.setColour (Colour (0xff00c853)); g.fillRect (xs - 0.5f, top, 1.5f, bot - top);
                Path flag; flag.addTriangle (xs, top, xs + 8.0f, top + 5.0f, xs, top + 10.0f); g.fillPath (flag);
                if (playing) { g.setColour (Colours::white); g.fillRect (xOf (playAt) - 0.5f, top, 2.0f, bot - top); }
            }
            // what it means
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            String t;
            t << "Click an FX to lock it (" << numLocked() << " locked) - Random rolls only the rest; click the time line elsewhere for where Listen starts (with the song).  Seed " << (int) settings.seed << ".  "
              << "Every FX is its own clip on an FX track in one AUTO FX bus: move, delete or copy it; right-click it for another FX there. "
              << "All times come from the project's tempo; the chorus gets more FX than a verse. Create again and the old AUTO FX tracks are replaced (Undo brings them back).";
            g.drawMultiLineText (t, legend.getX(), legend.getY() + 14, legend.getWidth());
        }
    };
}
