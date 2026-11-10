#pragma once
// Item > Auto FX... (2026-11-08, design/autofx_mock.png): the vocal throws of a finished song made for the selected
// vocal clip - delays, ping-pong, pitch echoes, a word repeated through a filter, stutters, reverb throws, auto-pan at
// the phrase ends, and (the user, 16:51) FX under the voice while it sings: a word echo, an octave or whisper double, a
// delay/reverb bed, a gate on the long note, a harmony. All on the project's tempo. The DSP is maxdsp/AutoFx (our
// own, no plug-in); the result is ordinary clips on FX tracks in one "AUTO FX" bus folder (Undo takes it all back).
#include "Common.h"
#include "AiLook.h"
#include <map>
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
    // one short line each (it sits left of the value pills, never squeezed)
    inline const char* kindHelp (int k)
    {
        static const char* n[af::numKinds] = {
            "The last syllable into the gap",
            "Echoes left and right in turn",
            "Echoes an octave up or down",
            "The last word again, a filter closing",
            "The last syllable on the grid, rising",
            "A 1.8 s stereo tail",
            "The last word sweeps left to right",
            "A middle word echoes left, then right",
            "The last two words an octave away",
            "The line breathy and thin, to one side",
            "The line in a quiet delay and room",
            "The longest note gated on the grid",
            "The longest note doubled, in the key",
            "Reverb swelling into the first word",
            "A word echoed in a long gap",
            "Blooms in the gap, ducks under the voice",
            "A wide room pumping on the beat" };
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
    // design/autofx_ai.png (2026-11-10): the dark AI look - the real waveforms (the vocal and each FX clip's own sound),
    // a round Play / Pause, Stop, back to the start, the time and the bar, Dry | With FX, Zoom; the locks on the clips.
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
            setLookAndFeel (&look);
            setWantsKeyboardFocus (true);
            settings = load (&liveBus);
            if (source != nullptr) { settings.keyTonic = source->key.tonic; settings.keyMinor = source->key.minor; }
            for (auto* b : { &random, &cancel, &create, &mine }) addAndMakeVisible (*b);
            create.getProperties().set ("gradient", true); create.getProperties().set ("big", true); create.getProperties().set ("spark", true);
            addAndMakeVisible (live);
            live.setToggleState (liveBus, dontSendNotification);
            live.onClick = [this] { liveBus = live.getToggleState(); regenerate(); };
            mine.onClick = [this] { presetMenu(); };
            addAndMakeVisible (playBtn); addAndMakeVisible (stopBtn); addAndMakeVisible (backBtn);
            playBtn.onClick = [this] { if (playing) stopListening(); else startListening(); };
            stopBtn.onClick = [this] { stopListening(); listenFrom = 0; repaint(); };
            backBtn.onClick = [this] { listenFrom = 0; if (playing) { stopListening(); startListening(); } repaint(); };
            for (int i = 0; i < 2; ++i)
            {
                auto& b = dryBtn[(size_t) i];
                b.setButtonText (i == 0 ? "Dry" : "With FX");
                b.getProperties().set ("pill", true);
                b.setClickingTogglesState (true); b.setRadioGroupId (8841);
                b.setToggleState (i == 1, dontSendNotification);
                b.onClick = [this] { if (playing) { const double at = playAt; stopListening(); listenFrom = at; startListening(); } repaint(); };
                addAndMakeVisible (b);
            }
            zoom.setSliderStyle (Slider::LinearHorizontal);
            zoom.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            zoom.setRange (1.0, 16.0, 0.01); zoom.setSkewFactor (0.5);
            zoom.setColour (Slider::trackColourId, AiLook::C::violet); zoom.setColour (Slider::backgroundColourId, Colour (0xff2d2d3a));
            zoom.setColour (Slider::thumbColourId, Colours::white);
            zoom.onValueChange = [this] { const double c = viewStart + viewLen() * 0.5; viewStart = c - viewLen() * 0.5; clampView(); repaint(); };
            addAndMakeVisible (zoom);
            ticker.f = [this]
            {
                if (playing && playPos)
                {
                    const double p = playPos();
                    if (p < 0) { stopListening(); return; }            // the transport was stopped elsewhere: the app's preview off too (278)
                    playAt = p;
                    if (playAt > viewStart + viewLen() * 0.92) { viewStart = playAt - viewLen() * 0.1; clampView(); }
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
                k.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
                k.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
                k.setRange (lo, hi, step);
                k.setTextValueSuffix (suffix);
                k.setValue (v, dontSendNotification);
                k.onValueChange = [this, &k, set] { set (k.getValue()); startTimer (120); repaint(); };
            };
            knob (density, 0, 100, 1, settings.density * 100, " %", [this] (double v) { settings.density = v / 100.0; });
            knob (level, -20, 0, 0.5, settings.levelDb, " dB", [this] (double v) { settings.levelDb = v; });
            knob (variety, 1, 7, 1, settings.variety, {}, [this] (double v) { settings.variety = (int) v; });
            knob (underDensity, 0, 100, 1, settings.underDensity * 100, " %", [this] (double v) { settings.underDensity = v / 100.0; });
            knob (underLevel, -26, -6, 0.5, settings.underLevelDb, " dB", [this] (double v) { settings.underLevelDb = v; });
            knob (underVariety, 1, 6, 1, settings.underVariety, {}, [this] (double v) { settings.underVariety = (int) v; });
            knob (startDensity, 0, 100, 1, settings.startDensity * 100, " %", [this] (double v) { settings.startDensity = v / 100.0; });
            knob (fillDensity, 0, 100, 1, settings.fillDensity * 100, " %", [this] (double v) { settings.fillDensity = v / 100.0; });
            knob (washDensity, 0, 100, 1, settings.washDensity * 100, " %", [this] (double v) { settings.washDensity = v / 100.0; });
            knob (pumpDensity, 0, 100, 1, settings.pumpDensity * 100, " %", [this] (double v) { settings.pumpDensity = v / 100.0; });
            setSize (1360, 880);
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
        ~Dialog() override { if (onStop) onStop(); *alive = false;      // the preview always off when it closes (278)
            pool.removeAllJobs (true, 10000); setLookAndFeel (nullptr); }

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
            syncKnobs();
            events = std::move (current); locked.clear(); ++eventsVersion;
            restored = true; computing = false; create.setEnabled (true);
            repaint();
        }
        bool isListening() const { return playing; }
        void startListening()
        {
            if (! onPlay) return;
            playing = true; playAt = listenFrom;
            playBtn.playing = true; playBtn.repaint();
            auto mix = dryBtn[0].getToggleState() ? std::make_shared<AudioBuffer<float>> (2, 1) : fxMix();
            if (dryBtn[0].getToggleState()) mix->clear();
            onPlay (mix, source ? source->sampleRate : 44100.0, listenFrom);
            ticker.startTimerHz (30);
        }
        void stopListening (bool tellApp = true)
        {
            if (! playing) return;
            playing = false;
            ticker.stopTimer();
            playBtn.playing = false; playBtn.repaint();
            if (tellApp && onStop) onStop();
            repaint();
        }
        // the preview made again in the background (a long vocal takes a second; the window stays live; the last
        // request wins); Create waits for it
        void regenerate()
        {
            if (source == nullptr || source->mono.empty()) { events.clear(); ++eventsVersion; repaint(); return; }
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
                    safe->events = std::move (ev); ++safe->eventsVersion; safe->computing = false; safe->create.setEnabled (true); safe->updateRandomText(); safe->repaint();
                    if (safe->playing && safe->onPlay && ! safe->dryBtn[0].getToggleState()) safe->onPlay (safe->fxMix(), safe->source->sampleRate, safe->playAt);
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
            ++eventsVersion;
            computing = false; create.setEnabled (true); updateRandomText();
            repaint();
        }

        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::spaceKey) { if (playing) stopListening(); else startListening(); return true; }
            return false;
        }

        void paint (Graphics& g) override
        {
            using namespace AiLook;
            g.fillAll (Colour (0xff14141a));
            // the header
            g.setColour (Colour (0xff101016)); g.fillRect (0, 0, getWidth(), headerH);
            g.setColour (C::line); g.fillRect (0, headerH - 1, getWidth(), 1);
            spark (g, 26, (float) headerH / 2, 9.0f, C::cyan);
            g.setColour (C::text); g.setFont (FontOptions (21.0f, Font::bold));
            g.drawText ("Auto FX", 42, 0, 110, headerH, Justification::centredLeft);
            {
                const String dot (CharPointer_UTF8 ("  \xc2\xb7  "));
                String info; info << "AI listened:  \"" << (source ? source->name : String()) << "\"" << dot << (source ? (int) source->phrases.size() : 0) << " phrases" << dot
                                  << (computing ? String (CharPointer_UTF8 ("making\xe2\x80\xa6")) : String ((int) events.size()) + " FX" + (restored ? "  (as made)" : ""))
                                  << dot << (source ? source->tempoText : String());
                const int w = GlyphArrangement::getStringWidthInt (FontOptions (12.5f), info) + 50;
                auto chip = Rectangle<float> (160, (float) headerH / 2 - 14, (float) std::min (w, mine.getX() - 180), 28);
                g.setGradientFill (ColourGradient (Colour (0xff46289f), chip.getX(), 0, Colour (0xff006ea8), chip.getRight(), 0, false));
                g.fillRoundedRectangle (chip, 14.0f);
                spark (g, chip.getX() + 16, chip.getCentreY(), 6.5f, Colours::white);
                g.setColour (Colours::white); g.setFont (FontOptions (12.5f));
                g.drawText (info, chip.withTrimmedLeft (30).withTrimmedRight (10).toNearestInt(), Justification::centredLeft, true);
            }
            // the left panel
            auto panel = [&] (Rectangle<int> r)
            {
                g.setColour (C::panel); g.fillRoundedRectangle (r.toFloat(), 12.0f);
                g.setColour (C::line); g.drawRoundedRectangle (r.toFloat(), 12.0f, 1.0f);
                g.setGradientFill (ColourGradient (C::violet, (float) r.getX() + 14, 0, C::cyan, (float) r.getRight() - 14, 0, false));
                g.fillRect ((float) r.getX() + 14, (float) r.getY(), (float) r.getWidth() - 28, 2.0f);
            };
            panel (leftArea); panel (previewArea);
            for (auto& r : rows) paintRow (g, r);
            // the knobs
            g.setColour (C::line); g.fillRect (leftArea.getX() + 14, knobArea.getY() - 6, leftArea.getWidth() - 28, 1);
            g.setColour (C::text2); g.setFont (FontOptions (10.0f, Font::bold));
            struct Grp { const char* t; Slider* first; int n; };
            const Grp grps[4] = { { "PHRASE ENDS", &density, 3 }, { "UNDER THE VOICE", &underDensity, 3 }, { "SWELL / FILL", &startDensity, 2 }, { "DUCKING", &washDensity, 2 } };
            for (auto& gr : grps) g.drawText (gr.t, gr.first->getX() - 4, knobArea.getY() + 2, 200, 13, Justification::left);
            const char* kn[10] = { "Density", "Level", "Variety", "Density", "Level", "Variety", "Swells", "Fills", "Wash", "Pump" };
            Slider* ks[10] = { &density, &level, &variety, &underDensity, &underLevel, &underVariety, &startDensity, &fillDensity, &washDensity, &pumpDensity };
            for (int i = 0; i < 10; ++i)
            {
                auto b = ks[i]->getBounds();
                g.setColour (C::text); g.setFont (FontOptions (10.5f, Font::bold));
                const double v = ks[i]->getValue();
                const String val = ks[i]->getTextValueSuffix() == " dB" ? String (v, std::abs (v - std::round (v)) < 0.01 ? 0 : 1).replace ("-", String (CharPointer_UTF8 ("\xe2\x88\x92")))
                                                                        : String (roundToInt (v)) + (ks[i]->getTextValueSuffix() == " %" ? "%" : "");
                g.setFont (FontOptions (9.5f, Font::bold));
                g.drawText (val, b.withSizeKeepingCentre (b.getWidth(), 14), Justification::centred);
                g.setColour (C::text2); g.setFont (FontOptions (10.0f));
                g.drawText (kn[i], b.getX() - 8, b.getBottom(), b.getWidth() + 16, 13, Justification::centred);
            }
            paintPreview (g, previewArea);
        }

        void resized() override
        {
            create.setBounds (getWidth() - 236, 12, 220, headerH - 24);
            cancel.setBounds (create.getX() - 106, 12, 96, headerH - 24);
            random.setBounds (cancel.getX() - 166, 12, 156, headerH - 24);
            mine.setBounds (random.getX() - 126, 12, 116, headerH - 24);
            leftArea = Rectangle<int> (14, headerH + 12, listW, getHeight() - headerH - 26);
            previewArea = Rectangle<int> (listW + 28, headerH + 12, getWidth() - listW - 42, getHeight() - headerH - 26);
            // the rows
            rows.clear();
            int y = leftArea.getY() + 10;
            auto section = [&] (const String& t) { rows.push_back ({ Row::header, -1, { leftArea.getX(), y, listW, 22 }, t }); y += 22; };
            rows.push_back ({ Row::style, -1, { leftArea.getX(), y, listW, 74 }, {} }); y += 74 + 2;
            section (String (CharPointer_UTF8 ("AT THE PHRASE ENDS \xc2\xb7 INTO THE GAP")));
            for (int k = 0; k < af::firstUnderVoice; ++k)
            {
                rows.push_back ({ Row::fx, k, { leftArea.getX(), y, listW, rowH }, {} }); y += rowH;
                if (k == af::wordRepeat) { rows.push_back ({ Row::filter, k, { leftArea.getX(), y, listW, 24 }, {} }); y += 24; }
            }
            section (String (CharPointer_UTF8 ("UNDER THE VOICE \xc2\xb7 WHILE IT SINGS")));
            for (int k = af::firstUnderVoice; k <= af::harmony; ++k) { rows.push_back ({ Row::fx, k, { leftArea.getX(), y, listW, rowH }, {} }); y += rowH; }
            section (String (CharPointer_UTF8 ("INTO A PHRASE \xc2\xb7 IN A LONG GAP")));
            for (int k = af::reverseSwell; k <= af::gapFill; ++k) { rows.push_back ({ Row::fx, k, { leftArea.getX(), y, listW, rowH }, {} }); y += rowH; }
            section (String (CharPointer_UTF8 ("DUCKING \xc2\xb7 BREATHES WITH THE VOICE / THE BEAT")));
            for (int k = af::duckedWash; k < af::numKinds; ++k) { rows.push_back ({ Row::fx, k, { leftArea.getX(), y, listW, rowH }, {} }); y += rowH; }
            knobArea = { leftArea.getX() + 8, y + 12, listW - 16, leftArea.getBottom() - y - 16 };
            // ten knobs in four groups, sized to the panel's width (they never reach past it - the user's Mac,
            // 2026-11-10 16:54: the last knob sat over the right panel)
            Slider* ks[10] = { &density, &level, &variety, &underDensity, &underLevel, &underVariety, &startDensity, &fillDensity, &washDensity, &pumpDensity };
            const int groupGap = 10, avail = knobArea.getWidth() - 12 - 3 * groupGap;
            const int kw = jlimit (32, 46, avail / 10), kh = kw;
            int x = knobArea.getX() + 6;
            const int groupEnd[4] = { 2, 5, 7, 9 };
            for (int i = 0, gi = 0; i < 10; ++i)
            {
                ks[i]->setBounds (x, knobArea.getY() + 18, kw, kh);
                x += kw;
                if (i == groupEnd[gi]) { x += groupGap; ++gi; }
            }
            jassert (x - groupGap <= leftArea.getRight());
            // the transport
            auto t = previewArea.reduced (14, 0).withHeight (60).withY (previewArea.getY() + 4);
            playBtn.setBounds (t.removeFromLeft (52).withSizeKeepingCentre (52, 52)); t.removeFromLeft (10);
            stopBtn.setBounds (t.removeFromLeft (36).withSizeKeepingCentre (36, 34)); t.removeFromLeft (6);
            backBtn.setBounds (t.removeFromLeft (36).withSizeKeepingCentre (36, 34)); t.removeFromLeft (210);
            dryBtn[0].setBounds (t.removeFromLeft (64).withSizeKeepingCentre (64, 30)); t.removeFromLeft (4);
            dryBtn[1].setBounds (t.removeFromLeft (84).withSizeKeepingCentre (84, 30));
            zoom.setBounds (previewArea.getRight() - 140, t.getCentreY() - 10, 120, 20);
            live.setBounds (previewArea.getX() + 14, previewArea.getBottom() - 58, 130, 24);
        }

        void mouseMove (const MouseEvent& e) override
        {
            int h = -1;
            for (size_t i = 0; i < hits.size(); ++i) if (hits[i].expanded (2.0f).contains (e.position)) { h = (int) i; break; }
            if (h != hover) { hover = h; repaint (previewArea); }
        }
        void mouseExit (const MouseEvent&) override { if (hover >= 0) { hover = -1; repaint (previewArea); } }
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            if (! lanesArea.contains (e.position)) return;
            if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { zoom.setValue (std::clamp (zoom.getValue() * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15), 1.0, 16.0)); return; }
            viewStart -= (w.deltaX != 0 ? w.deltaX : w.deltaY) * viewLen() * 0.25; clampView(); repaint (previewArea);
        }
        void mouseDown (const MouseEvent& e) override
        {
            grabKeyboardFocus();
            for (size_t i = 0; i < hits.size(); ++i)
                if (hits[i].expanded (2.0f).contains (e.position)) { toggleLock (i); return; }
            // elsewhere on the time line: Listen starts there (and jumps there while it plays)
            if (lanesArea.contains (e.position) && e.position.x >= px0 && pw > 0 && source != nullptr)
            {
                listenFrom = jlimit (0.0, source->length, secOf (e.position.x));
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
        struct BackButton : public Button
        {
            BackButton() : Button ("Back") {}
            void paintButton (Graphics& g, bool over, bool) override
            {
                auto r = getLocalBounds().toFloat().reduced (2.0f);
                g.setColour (Colour (over ? 0xff34344a : 0xff282836)); g.fillRoundedRectangle (r, 9.0f);
                const float cx = r.getCentreX(), cy = r.getCentreY();
                g.setColour (Colours::white); g.fillRect (cx - 7, cy - 7, 2.5f, 14.0f);
                Path p; p.addTriangle (cx + 7, cy - 7, cx + 7, cy + 7, cx - 4, cy); g.fillPath (p);
            }
        };

        AiLook::Look look;
        std::shared_ptr<Source> source;
        af::Settings settings;
        std::vector<af::Event> events;
        std::vector<af::Event> locked;
        int genId = 0, eventsVersion = 0;
        bool restored = false;                  // opened as it was made (until the first change)
        bool computing = false;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        ThreadPool pool { 1 };
        std::vector<Rectangle<float>> hits;            // where each FX of the preview was drawn (a click locks it)
        int hover = -1;
        bool liveBus = true;
        TextButton random { "Random" }, cancel { "Cancel" }, create { "Create FX tracks" }, mine { "My styles" };
        AiLook::PlayButton playBtn; AiLook::StopButton stopBtn; BackButton backBtn;
        std::array<TextButton, 2> dryBtn;
        Slider zoom;
        struct Ticker : Timer { std::function<void()> f; void timerCallback() override { if (f) f(); } } ticker;
        bool playing = false;
        double listenFrom = 0, playAt = 0, viewStart = 0;
        float px0 = 0, pw = 0;                         // the time line's left edge and width (seconds -> x)
        Rectangle<float> lanesArea;
        ToggleButton live { "Live FX bus" };
        Slider density, level, variety, underDensity, underLevel, underVariety, startDensity, fillDensity, washDensity, pumpDensity;
        static constexpr int headerH = 64, listW = 470, rowH = 29;
        struct Row { enum Type { header, style, fx, filter } type; int kind; Rectangle<int> area; String text; };
        std::vector<Row> rows;
        Rectangle<int> knobArea, previewArea, leftArea;
        // the waveforms, made once per change: the vocal's and each FX's peaks per 5 ms
        std::vector<float> vocPeaks; std::vector<std::vector<float>> fxPeaks; int peaksVersion = -1;

        double viewLen() const { return source ? std::max (0.5, source->length / zoom.getValue()) : 1.0; }
        void clampView() { if (source) viewStart = std::clamp (viewStart, 0.0, std::max (0.0, source->length - viewLen())); }
        double secOf (float x) const { return viewStart + (double) (x - px0) / std::max (1.0f, pw) * viewLen(); }
        void updateRandomText() { random.setButtonText (numLocked() > 0 ? String (CharPointer_UTF8 ("Random \xc2\xb7 ")) + String (numLocked()) + " locked" : String ("Random")); }
        void syncKnobs()
        {
            density.setValue (settings.density * 100, dontSendNotification); level.setValue (settings.levelDb, dontSendNotification);
            variety.setValue (settings.variety, dontSendNotification); underDensity.setValue (settings.underDensity * 100, dontSendNotification);
            underLevel.setValue (settings.underLevelDb, dontSendNotification); underVariety.setValue (settings.underVariety, dontSendNotification);
            startDensity.setValue (settings.startDensity * 100, dontSendNotification); fillDensity.setValue (settings.fillDensity * 100, dontSendNotification);
            washDensity.setValue (settings.washDensity * 100, dontSendNotification); pumpDensity.setValue (settings.pumpDensity * 100, dontSendNotification);
        }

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
            syncKnobs();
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
            syncKnobs();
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

        // the styles on three lines: Reference (the measured works) first
        static constexpr int numStyleChips = 9;
        static constexpr af::Style styleOrder[numStyleChips] = { af::Style::reference, af::Style::autoByTempo, af::Style::pop, af::Style::trap, af::Style::rnb,
                                                                 af::Style::dance, af::Style::classic, af::Style::energetic, af::Style::manual };
        Rectangle<int> styleChip (const Row& r, int i) const
        {
            // pills that flow: as wide as their names
            int x = r.area.getX() + 16, y = r.area.getY() + 26;
            for (int k = 0; k <= i; ++k)
            {
                const int w = GlyphArrangement::getStringWidthInt (FontOptions (12.5f), String (CharPointer_UTF8 (af::styleName (styleOrder[k])))) + 28;
                if (x + w > r.area.getRight() - 14) { x = r.area.getX() + 16; y += 25; }
                if (k == i) return { x, y, w, 22 };
                x += w + 6;
            }
            return {};
        }
        Rectangle<int> chipRect (const Row& r, int i, int n) const
        {
            const auto ch = af::choices ((af::Kind) std::max (0, r.kind), 4);
            auto label = [&] (int k) { return r.type == Row::filter ? String (k == 0 ? "HP" : k == 1 ? "BP" : "TEL") : String (ch[(size_t) k].first); };
            int x = r.area.getRight() - 14;
            for (int k = n - 1; k >= 0; --k)
            {
                const int w = std::max (30, GlyphArrangement::getStringWidthInt (FontOptions (11.5f), label (k)) + 16);
                x -= w;
                if (k == i) return { x, r.area.getCentreY() - 11, w, 22 };
                x -= 4;
            }
            return {};
        }

        void paintRow (Graphics& g, const Row& r)
        {
            using namespace AiLook;
            if (r.type == Row::style)
            {
                g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
                g.drawText ("S T Y L E", r.area.getX() + 16, r.area.getY() + 4, 80, 14, Justification::centredLeft);
                aiTag (g, Rectangle<float> ((float) r.area.getX() + 84, (float) r.area.getY() + 3, 22, 15));
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (styleNote(), r.area.getX() + 114, r.area.getY() + 3, 260, 15, Justification::centredLeft, true);
                for (int i = 0; i < numStyleChips; ++i)
                {
                    auto c = styleChip (r, i).toFloat();
                    const bool sel = settings.style == styleOrder[i];
                    if (sel) { g.setGradientFill (ColourGradient (C::violet, c.getX(), 0, C::cyan, c.getRight(), 0, false)); g.fillRoundedRectangle (c, 11.0f); }
                    else { g.setColour (Colour (0xff262634)); g.fillRoundedRectangle (c, 11.0f); }
                    g.setColour (Colours::white.withAlpha (sel ? 1.0f : 0.85f)); g.setFont (FontOptions (12.5f));
                    g.drawText (String (CharPointer_UTF8 (af::styleName (styleOrder[i]))), c.toNearestInt(), Justification::centred);
                }
                return;
            }
            if (r.type == Row::header)
            {
                g.setColour (C::text2); g.setFont (FontOptions (10.0f, Font::bold));
                g.drawText (r.text, r.area.withTrimmedLeft (16), Justification::centredLeft);
                return;
            }
            const bool on = r.type == Row::filter ? settings.on[af::wordRepeat] : settings.on[r.kind];
            const auto col = kindColour (r.kind);
            const bool manual = settings.style == af::Style::manual;
            if (r.type == Row::fx)
            {
                auto bg = r.area.reduced (8, 2).toFloat();
                g.setColour (Colour (on ? 0xff1a1a24 : 0xff15151c)); g.fillRoundedRectangle (bg, 9.0f);
                // the switch, in the FX's colour
                auto sw = Rectangle<float> (bg.getX() + 8, bg.getCentreY() - 9, 32, 18);
                g.setColour (on ? col : Colour (0xff32323f)); g.fillRoundedRectangle (sw, 9.0f);
                g.setColour (Colours::white); g.fillEllipse (on ? sw.getRight() - 16 : sw.getX() + 2, sw.getY() + 2, 14, 14);
                g.setColour (on ? C::text : C::text2); g.setFont (FontOptions (13.0f, Font::bold));
                g.drawText (kindTitle (r.kind), (int) bg.getX() + 50, r.area.getY() + 3, 200, 16, Justification::centredLeft);
                const auto ch = af::choices ((af::Kind) r.kind, 4);
                const int textW = chipRect (r, 0, (int) ch.size()).getX() - ((int) bg.getX() + 50) - 6;
                wrapText (g, kindHelp (r.kind), Rectangle<float> (bg.getX() + 50, (float) r.area.getY() + 17, (float) textW, 13), FontOptions (10.5f), C::text3, 1);
                for (int i = 0; i < (int) ch.size(); ++i)
                    chip (g, chipRect (r, i, (int) ch.size()), String (CharPointer_UTF8 (ch[(size_t) i].first.c_str())).replace ("-", String (CharPointer_UTF8 ("\xe2\x88\x92"))),
                          on && manual && settings.choice[r.kind] == i, col, on);
            }
            else
            {
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (String (CharPointer_UTF8 ("\xe2\x94\x94 its filter")), r.area.getX() + 58, r.area.getY(), 160, r.area.getHeight(), Justification::centredLeft);
                const char* f[3] = { "HP", "BP", "TEL" };
                for (int i = 0; i < 3; ++i) chip (g, chipRect (r, i, 3), f[i], manual && settings.wordFilter == i, col, on);
            }
        }
        void chip (Graphics& g, Rectangle<int> r, const String& t, bool sel, Colour col, bool on)
        {
            g.setColour (sel ? col : Colour (0xff262634).withAlpha (on ? 1.0f : 0.5f)); g.fillRoundedRectangle (r.toFloat(), 11.0f);
            g.setColour (sel ? Colours::white : (on ? AiLook::C::text : AiLook::C::text3)); g.setFont (FontOptions (11.5f, sel ? Font::bold : Font::plain));
            g.drawText (t, r, Justification::centred);
        }

        // peaks per 5 ms of a signal (the largest |sample|)
        static std::vector<float> peaksOf (const float* x, size_t n, double sr)
        {
            const size_t hop = std::max<size_t> (1, (size_t) (0.005 * sr));
            std::vector<float> p ((n + hop - 1) / hop, 0.0f);
            for (size_t i = 0; i < n; ++i) p[i / hop] = std::max (p[i / hop], std::abs (x[i]));
            return p;
        }
        void makePeaks()
        {
            if (peaksVersion == eventsVersion || source == nullptr) return;
            if (vocPeaks.empty()) vocPeaks = peaksOf (source->mono.data(), source->mono.size(), source->sampleRate);
            fxPeaks.clear();
            for (auto& e : events)
            {
                std::vector<float> m (e.left.size());
                for (size_t i = 0; i < m.size(); ++i) m[i] = std::max (std::abs (e.left[i]), std::abs (e.right[i]));
                fxPeaks.push_back (peaksOf (m.data(), m.size(), source->sampleRate));
            }
            peaksVersion = eventsVersion;
        }
        // a waveform (mirrored peaks) of `pk` (5 ms each) starting at `t0`, in `r`, in colour c (normalised to `norm`)
        void wave (Graphics& g, const std::vector<float>& pk, double t0, Rectangle<float> r, Colour c0, Colour c1, float norm, float x0, float x1)
        {
            if (pk.empty() || norm <= 0) return;
            const float mid = r.getCentreY(), half = r.getHeight() * 0.5f;
            const float a = std::max (x0, r.getX()), b = std::min (x1, r.getRight());
            for (float x = std::floor (a); x < b; x += 1.0f)
            {
                const double ta = secOf (x) - t0, tb = secOf (x + 1.0f) - t0;
                const long ka = std::max (0L, (long) (ta / 0.005)), kb = std::min ((long) pk.size(), (long) (tb / 0.005) + 1);
                float v = 0; for (long k = ka; k < kb; ++k) v = std::max (v, pk[(size_t) k]);
                if (v <= 0) continue;
                const float h = std::min (1.0f, v / norm) * half;
                g.setColour (c0.interpolatedWith (c1, (x - r.getX()) / std::max (1.0f, r.getWidth())));
                g.fillRect (x, mid - h, 1.0f, std::max (1.0f, 2 * h));
            }
            g.setColour (Colours::white.withAlpha (0.15f)); g.fillRect (a, mid, b - a, 1.0f);
        }

        void lock (Graphics& g, float x, float y, bool closed)
        {
            g.setColour (closed ? Colours::white : Colour (0xe0141420)); g.fillRoundedRectangle (x - 9, y - 9, 18, 18, 5.0f);
            g.setColour (Colours::white); g.drawRoundedRectangle (x - 9, y - 9, 18, 18, 5.0f, 1.2f);
            const auto c = closed ? Colour (0xff1e1e2c) : Colours::white;
            g.setColour (c); g.fillRoundedRectangle (x - 4.5f, y - 1, 9, 7, 1.5f);
            Path p; p.addCentredArc (x, y - 1, 3.5f, 4.0f, 0.0f, closed ? -MathConstants<float>::halfPi : -MathConstants<float>::halfPi * 0.7f, MathConstants<float>::halfPi, true);
            g.strokePath (p, PathStrokeType (1.6f));
        }

        void paintPreview (Graphics& g, Rectangle<int> area)
        {
            using namespace AiLook;
            // the transport: the time and the bar
            {
                const double t = playing ? playAt : listenFrom;
                const int m = (int) (t / 60.0);
                g.setColour (C::text); g.setFont (FontOptions (18.0f, Font::bold));
                const int tx = backBtn.getRight() + 16, cy = playBtn.getBounds().getCentreY();
                g.drawText (String (m) + ":" + String (t - m * 60, 2).paddedLeft ('0', 5), tx, cy - 12, 90, 24, Justification::left);
                if (source != nullptr)
                {
                    const double b = source->tempo.toBeats (t);
                    const int bpb = jmax (1, source->tempo.beatsPerBar), bar = (int) std::floor (b / bpb);
                    g.setColour (C::text2); g.setFont (FontOptions (12.5f));
                    g.drawText ("bar " + String (bar + 1) + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String ((int) std::floor (b - bar * bpb) + 1), tx + 92, cy - 10, 100, 20, Justification::left);
                }
                g.setColour (C::text2); g.setFont (FontOptions (12.0f));
                g.drawText ("Zoom", zoom.getX() - 46, cy - 9, 40, 18, Justification::right);
            }
            if (source == nullptr || source->length <= 0) return;
            makePeaks();
            // the lanes: the vocal, then one per kind that is used
            std::vector<int> kinds;
            for (auto& e : events) if (std::find (kinds.begin(), kinds.end(), (int) e.kind) == kinds.end()) kinds.push_back ((int) e.kind);
            std::sort (kinds.begin(), kinds.end());
            auto inner = area.reduced (14, 0).withTrimmedTop (72).withTrimmedBottom (72);
            g.setColour (C::line); g.fillRect (area.getX() + 14, inner.getY() - 6, area.getWidth() - 28, 1);
            auto ruler = inner.removeFromTop (20);
            const int labelW = 118, lanes = (int) kinds.size();
            const int vocH = jmin (130, jmax (70, inner.getHeight() / 4));
            const int laneH = lanes > 0 ? jmin (76, (inner.getHeight() - vocH - 4) / lanes) : 0;
            const float x0 = (float) inner.getX() + labelW, w = (float) inner.getWidth() - labelW;
            px0 = x0; pw = w;
            clampView();
            auto xOf = [&] (double t) { return x0 + (float) ((t - viewStart) / viewLen()) * w; };
            const float lanesBottom = (float) (inner.getY() + vocH + 4 + laneH * lanes);
            {
            Graphics::ScopedSaveState ss (g);
            // bar lines and numbers (every bar, or every 2 / 4 / 8 when they would crowd), the beats faint
            const double b0 = source->tempo.toBeats (viewStart), b1 = source->tempo.toBeats (viewStart + viewLen());
            const int bpb = jmax (1, source->tempo.beatsPerBar);
            const double pxPerBar = w / jmax (1.0, (b1 - b0) / bpb);
            const int every = pxPerBar < 12 ? 8 : pxPerBar < 24 ? 4 : pxPerBar < 40 ? 2 : 1;
            g.reduceClipRegion (Rectangle<int> ((int) x0, ruler.getY(), (int) w + 1, (int) lanesBottom - ruler.getY()));
            for (int bar = (int) std::floor (b0 / bpb); bar * bpb <= b1; ++bar)
            {
                if (pxPerBar > 60)
                    for (int q = 1; q < bpb; ++q) { const float xq = xOf (source->tempo.toSeconds (bar * (double) bpb + q)); g.setColour (Colour (0xff181824)); g.fillRect (xq, (float) ruler.getBottom(), 1.0f, lanesBottom - (float) ruler.getBottom()); }
                if (bar % every) continue;
                const float x = xOf (source->tempo.toSeconds (bar * (double) bpb));
                g.setColour (Colour (0xff23232f)); g.fillRect (x, (float) ruler.getBottom(), 1.0f, lanesBottom - (float) ruler.getBottom());
                g.setColour (C::text2); g.setFont (FontOptions (10.5f)); g.drawText (String (bar + 1), (int) x + 3, ruler.getY(), 40, ruler.getHeight(), Justification::centredLeft);
            }
            }
            // the vocal lane
            auto vr = Rectangle<int> (inner.getX(), inner.getY(), inner.getWidth(), vocH);
            g.setColour (Colour (0xffdcdce8)); g.fillRoundedRectangle ((float) vr.getX() + 2, (float) vr.getY() + 8, 4.0f, (float) vocH - 16, 2.0f);
            g.setColour (C::text); g.setFont (FontOptions (14.0f, Font::bold));
            g.drawText ("VOX", vr.getX() + 14, vr.getY(), labelW - 16, vocH, Justification::centredLeft);
            {
                Graphics::ScopedSaveState s2 (g);
                g.reduceClipRegion (Rectangle<int> ((int) x0, vr.getY(), (int) w + 1, vocH));
                for (auto& p : source->phrases) { g.setColour (Colour (0xff1f1f2c)); g.fillRoundedRectangle (xOf (p.start), (float) vr.getY() + 6, jmax (2.0f, xOf (p.end) - xOf (p.start)), (float) vocH - 12, 8.0f); }
                float vmax = 0; for (auto v : vocPeaks) vmax = std::max (vmax, v);
                wave (g, vocPeaks, 0.0, Rectangle<float> (x0, (float) vr.getY() + 8, w, (float) vocH - 16), Colour (0xffe6e6f5), Colour (0xffc8cdff), vmax * 0.95f, x0, x0 + w);
            }
            g.setColour (Colour (0xff1e1e2a)); g.fillRect (inner.getX(), vr.getBottom() + 2, inner.getWidth(), 1);
            auto laneRect = [&] (int i) { return Rectangle<int> (inner.getX(), vr.getBottom() + 4 + i * laneH, inner.getWidth(), laneH); };
            for (int i = 0; i < lanes; ++i)
            {
                auto lr = laneRect (i);
                const auto c = kindColour (kinds[(size_t) i]);
                g.setColour (Colour (0xff1a1a26)); g.fillRect (lr.getX(), lr.getBottom() - 1, lr.getWidth(), 1);
                g.setColour (c); g.fillRoundedRectangle ((float) lr.getX() + 2, (float) lr.getY() + 8, 4.0f, (float) laneH - 16, 2.0f);
                g.setColour (C::text); g.setFont (FontOptions (12.0f, Font::bold));
                g.drawText (String (af::kindName ((af::Kind) kinds[(size_t) i])), lr.getX() + 14, lr.getY(), labelW - 16, laneH, Justification::centredLeft, true);
            }
            // the FX: a clip with its own waveform; a locked one: a white frame and a closed lock; under the mouse: an open one
            hits.clear();
            float fmax = 0; for (auto& p : fxPeaks) for (auto v : p) fmax = std::max (fmax, v);
            {
                Graphics::ScopedSaveState s2 (g);
                g.reduceClipRegion (Rectangle<int> ((int) x0, vr.getBottom(), (int) w + 1, (int) lanesBottom - vr.getBottom()));
                for (size_t ei = 0; ei < events.size(); ++ei)
                {
                    const auto& e = events[ei];
                    const int lane = (int) (std::find (kinds.begin(), kinds.end(), (int) e.kind) - kinds.begin());
                    auto lr = laneRect (lane).reduced (0, 6);
                    const double len = (double) e.left.size() / source->sampleRate;
                    const float a = xOf (e.start), b = jmax (a + 3.0f, xOf (e.start + len));
                    Rectangle<float> r (a, (float) lr.getY(), b - a, (float) lr.getHeight());
                    hits.push_back (r);
                    const auto c = kindColour (e.kind);
                    g.setColour (c.withAlpha (0.22f)); g.fillRoundedRectangle (r, 8.0f);
                    if (ei < fxPeaks.size()) wave (g, fxPeaks[ei], e.start, r.reduced (3, 4), c.brighter (0.6f), c, fmax * 0.9f, r.getX() + 3, r.getRight() - 3);
                    const bool lk = isLocked (e);
                    g.setColour (lk ? Colours::white : c.withAlpha (0.9f)); g.drawRoundedRectangle (r, 8.0f, lk ? 2.2f : 1.4f);
                    if (lk) lock (g, r.getRight() - 13, r.getY() + 12, true);
                    else if ((int) ei == hover) { g.setColour (Colours::white.withAlpha (0.5f)); g.drawRoundedRectangle (r, 8.0f, 1.4f); lock (g, r.getRight() - 13, r.getY() + 12, false); }
                }
            }
            if (hover >= 0 && hover < (int) hits.size() && ! isLocked (events[(size_t) hover]))
            {
                auto r = hits[(size_t) hover];
                auto tip = Rectangle<float> (r.getRight() + 6, r.getY(), 80, 22);
                g.setColour (Colour (0xf0242430)); g.fillRoundedRectangle (tip, 6.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (11.0f)); g.drawText ("click: lock", tip.toNearestInt(), Justification::centred);
            }
            // where Listen starts (a small flag) and, while it plays, the playhead
            {
                const float top = (float) ruler.getY(), bot = lanesBottom;
                lanesArea = Rectangle<float> ((float) inner.getX(), top, (float) inner.getWidth(), bot - top);
                const float xs = xOf (listenFrom);
                if (xs >= x0 && xs <= x0 + w)
                {
                    g.setColour (C::cyan); g.fillRect (xs - 0.5f, top, 1.5f, bot - top);
                    Path flag; flag.addTriangle (xs, top, xs + 8.0f, top + 5.0f, xs, top + 10.0f); g.fillPath (flag);
                }
                if (playing && xOf (playAt) >= x0) { g.setColour (Colours::white); g.fillRect (xOf (playAt) - 0.5f, top, 2.0f, bot - top); Path p; p.addTriangle (xOf (playAt) - 7, top, xOf (playAt) + 7, top, xOf (playAt), top + 10); g.fillPath (p); }
            }
            // the bottom: the live bus, the AI summary, what to do
            g.setColour (C::line); g.fillRect (area.getX() + 14, area.getBottom() - 70, area.getWidth() - 28, 1);
            g.setColour (C::text2); g.setFont (FontOptions (12.0f));
            g.drawText ("EQ, reverb and ducking under the voice", live.getRight() + 4, live.getY(), 260, live.getHeight(), Justification::centredLeft);
            {
                std::map<int, int> count; for (auto& e : events) ++count[(int) e.kind];
                String sum; int nEnds = 0, nUnder = 0, nDuck = 0;
                for (auto& [k, n] : count) { if (af::slotOf (k) == 0) nEnds += n; else if (af::slotOf (k) == 1) nUnder += n; else if (af::slotOf (k) >= 4) nDuck += n; }
                sum << "AI placed " << (int) events.size() << " FX on the tempo: " << nEnds << " at the phrase ends, " << nUnder << " under the voice"
                    << (nDuck > 0 ? ", " + String (nDuck) + " ducking" : String());
                const int sx = live.getRight() + 270;
                spark (g, (float) sx, (float) live.getBounds().getCentreY(), 6.5f, C::cyan);
                g.setColour (Colour (0xffc8d2e6)); g.setFont (FontOptions (12.5f));
                g.drawText (sum, sx + 14, live.getY(), area.getRight() - sx - 28, live.getHeight(), Justification::centredLeft, true);
            }
            g.setColour (C::text3); g.setFont (FontOptions (10.5f));
            g.drawText (String (CharPointer_UTF8 ("Space: play / pause \xc2\xb7 click the time line: play from there \xc2\xb7 click an FX clip: lock it \xc2\xb7 Random rolls only the rest \xc2\xb7 right-click: another FX there \xc2\xb7 seed "))
                        + String ((int) settings.seed), area.getX() + 14, area.getBottom() - 28, area.getWidth() - 28, 16, Justification::centredLeft, true);
        }
    };
}
