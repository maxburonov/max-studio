#pragma once
// Item > Auto FX... (2026-11-08, design/autofx_mock.png): the vocal throws of a finished song made for the selected
// vocal clip - delays, ping-pong, pitch echoes, a word repeated through a filter, stutters, reverb throws, auto-pan at
// the phrase ends, and (the user, 16:51) FX under the voice while it sings: a word echo, an octave or whisper double, a
// delay/reverb bed, a gate on the long note, a harmony. All on the project's tempo. The DSP is maxdsp/AutoFx (our
// own, no plug-in); the result is ordinary clips on FX tracks in one "Auto FX" bus folder (Undo takes it all back).
#include "Common.h"
#include "AiLook.h"
#include <map>
#include <mutex>
#include "maxdsp/AutoFx.h"

namespace AutoFxUI
{
    namespace af = maxdsp::autofx;

    // one saturated colour a kind (no yellow / amber)
    inline Colour kindColour (int k)
    {
        // (2026-12-22, the user: no purple - design/autofx_marks_mock.png)
        static const uint32 c[af::numKinds] = { 0xff2f6bff, 0xff00a8ff, 0xff00c9b7, 0xffec4899, 0xffff1f5a, 0xff0ea5e9, 0xff00c853,
                                                0xffff2ec4, 0xffff3d2e, 0xff38bdf8, 0xff10b981, 0xffff4500, 0xffe5203f,
                                                0xff14b8a6, 0xff4f7dff,  0xff22d3ee, 0xffff2d95 };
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

    // the window's colours (design/autofx_marks_mock.png, 2026-12-22): graphite surfaces, the house blue accent
    namespace K
    {
        const Colour bg (0xff121212), header (0xff1c1c1c), panel (0xff1b1b1b), card (0xff242424), cardOff (0xff1e1e1e), line (0xff2a2a2a),
                     line2 (0xff3a3a3a), chipOff (0xff2c2c2c), accent (0xff0b63b5), accent2 (0xff3d93e6), selCard (0xff1f2b3c),
                     warn (0xffff6b57), lane (0xff1c1c1c), grid (0xff222222), gridBar (0xff2c2c2c);
    }
    inline const char* placeName (af::Place p) { return p == af::Place::before ? "Before" : p == af::Place::over ? "Over" : "After"; }

    // the recipes (a stack of FX for one place, user 2026-12-22) as JSON, remembered
    inline var recipesToVar (const std::vector<af::Recipe>& rs)
    {
        Array<var> a;
        for (auto& r : rs)
        {
            auto* o = new DynamicObject(); o->setProperty ("name", String (r.name));
            Array<var> items;
            for (auto& it : r.items) { auto* i = new DynamicObject(); i->setProperty ("k", (int) it.kind); i->setProperty ("c", it.choice); i->setProperty ("l", it.levelDb); items.add (var (i)); }
            o->setProperty ("items", items); a.add (var (o));
        }
        return a;
    }
    inline std::vector<af::Recipe> recipesFromVar (const var& v)
    {
        std::vector<af::Recipe> out;
        if (auto* a = v.getArray())
            for (auto& r : *a)
            {
                af::Recipe rc; rc.name = r["name"].toString().toStdString();
                if (auto* items = r["items"].getArray())
                    for (auto& it : *items)
                    {
                        const int k = (int) it["k"];
                        if (k < 0 || k >= af::numKinds) continue;
                        rc.items.push_back ({ (af::Kind) k, (int) it["c"], (double) it["l"] });
                    }
                if (! rc.name.empty()) out.push_back (std::move (rc));
            }
        return out;
    }
    inline std::vector<af::Recipe> loadRecipes()
    {
        auto j = Settings::get().getValue ("autofx.recipes", {});
        auto r = j.isEmpty() ? std::vector<af::Recipe>() : recipesFromVar (JSON::parse (j));
        return r.empty() ? af::defaultRecipes() : r;
    }
    inline void saveRecipes (const std::vector<af::Recipe>& r) { Settings::get().setValue ("autofx.recipes", JSON::toString (recipesToVar (r), true)); }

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

    // (2026-12-26, main-27) another FX for one phrase and place than the one named `was` (any thread; none: nothing else fits)
    inline std::optional<af::Event> another (const Source& s, af::Settings st, int phrase, int slot, const String& was, std::function<bool()> stop = {})
    {
        st.onlyPhrase = phrase;
        st.density = slot == 0 ? 1.0 : 0.0; st.underDensity = slot == 1 ? 1.0 : 0.0; st.startDensity = slot == 2 ? 1.0 : 0.0; st.fillDensity = slot == 3 ? 1.0 : 0.0;
        if (slot == 0) st.variety = 7;
        if (slot == 1) st.underVariety = 6;
        if (slot >= 4) { st.washDensity = slot == 4 ? 1.0 : 0.0; st.pumpDensity = slot == 5 ? 1.0 : 0.0; }
        Random rnd (Time::getHighResolutionTicks());
        for (int tryN = 0; tryN < 40 && ! (stop && stop()); ++tryN)
        {
            st.seed = (uint32_t) rnd.nextInt (999999) + 1;
            for (auto& x : af::generate (s.mono.data(), s.mono.size(), s.sampleRate, s.phrases, s.tempo, st, s.sectionEnd, s.sectionDensity))
                if (x.phrase == phrase && x.slot() == slot && String (x.label) != was) return x;
        }
        return {};
    }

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

    // a mark (user 2026-12-22): a phrase picked by hand and the recipe put there (a copy - editing the recipe updates
    // the marks that use it; recipeIndex -1: one effect of its own)
    struct Mark { int phrase = 0; bool atEnd = true; int recipeIndex = -1; af::Recipe recipe; };
    enum Mode { automatic = 0, byHand = 1, mixed = 2 };

    // (2026-12-26, tools-6) the mode and the marks as JSON: kept in the AUTO FX folder, so it opens again as it was made
    // (2026-12-26, c10-3) and what was locked or removed
    inline var handToVar (int mode, const std::vector<Mark>& marks, const std::vector<af::Event>& locked = {}, const std::vector<std::pair<int, int>>& removed = {})
    {
        auto* o = new DynamicObject(); o->setProperty ("mode", mode);
        Array<var> a;
        for (auto& m : marks)
        {
            auto* i = new DynamicObject(); i->setProperty ("p", m.phrase); i->setProperty ("end", m.atEnd); i->setProperty ("own", m.recipeIndex < 0);
            i->setProperty ("recipe", recipesToVar ({ m.recipe })); a.add (var (i));
        }
        o->setProperty ("marks", a);
        Array<var> lk, rm;
        for (auto& l : locked)
        {
            auto* i = new DynamicObject(); i->setProperty ("p", l.phrase); i->setProperty ("s", l.slot()); i->setProperty ("t", l.start); i->setProperty ("l", String (l.label));
            lk.add (var (i));
        }
        for (auto& r : removed) { auto* i = new DynamicObject(); i->setProperty ("p", r.first); i->setProperty ("s", r.second); rm.add (var (i)); }
        o->setProperty ("locked", lk); o->setProperty ("removed", rm);
        return var (o);
    }
    // (c10-3) the FX of the folder that were locked: by phrase and place; of several there the one with the same name, then the nearest (it may have been moved)
    inline std::vector<af::Event> lockedFromVar (const var& v, const std::vector<af::Event>& events)
    {
        std::vector<af::Event> out;
        std::vector<char> used (events.size(), 0);
        if (auto* a = v["locked"].getArray())
            for (auto& i : *a)
            {
                int best = -1; double far = 0;
                for (size_t k = 0; k < events.size(); ++k)
                {
                    auto& e = events[k];
                    if (used[k] || e.phrase != (int) i["p"] || e.slot() != (int) i["s"]) continue;
                    const double d = std::abs (e.start - (double) i["t"]) + (String (e.label) == i["l"].toString() ? 0.0 : 1.0e6);
                    if (best < 0 || d < far) { best = (int) k; far = d; }
                }
                if (best >= 0) { used[(size_t) best] = 1; out.push_back (events[(size_t) best]); }
            }
        return out;
    }
    inline std::vector<Mark> marksFromVar (const var& v, const std::vector<af::Recipe>& recipes)
    {
        std::vector<Mark> out;
        if (auto* a = v["marks"].getArray())
            for (auto& i : *a)
            {
                auto r = recipesFromVar (i["recipe"]);
                if (r.empty()) continue;
                Mark m; m.phrase = (int) i["p"]; m.atEnd = (bool) i["end"]; m.recipe = std::move (r.front());
                if (! (bool) i["own"]) for (size_t k = 0; k < recipes.size() && m.recipeIndex < 0; ++k) if (recipes[k].name == m.recipe.name) m.recipeIndex = (int) k;
                out.push_back (std::move (m));
            }
        return out;
    }

    // what the preview holds: the hand marks' FX (each item for sure) and, Automatic / Mixed, the rolled rest
    inline void computeFx (const Source& src, const std::vector<af::Event>& locked, const af::Settings& st, const std::vector<Mark>& marks,
                           int mode, std::vector<af::Event>& out, std::vector<af::Event>& hand, std::vector<String>& notes)
    {
        hand.clear(); notes.clear(); out.clear();
        if (mode != automatic)
            for (size_t m = 0; m < marks.size(); ++m)
            {
                auto r = af::applyRecipe (src.mono.data(), src.mono.size(), src.sampleRate, src.phrases, src.tempo, marks[m].phrase, marks[m].recipe, st, marks[m].atEnd);
                for (auto& e : r.events) hand.push_back (std::move (e));
                for (auto& n : r.notes) notes.push_back ("Mark " + String ((int) m + 1) + ": " + String (n));
            }
        // (2026-12-26, tools-6) what is locked stays, By hand too (a mark on the same place comes before it; it was dropped, or there twice)
        std::vector<af::Event> keep;
        for (auto& l : locked)
            if (std::none_of (hand.begin(), hand.end(), [&l] (const af::Event& h) { return h.phrase == l.phrase && h.slot() == l.slot(); })) keep.push_back (l);
        keep.insert (keep.end(), hand.begin(), hand.end());
        if (mode == byHand) { out = std::move (keep); std::sort (out.begin(), out.end(), [] (const af::Event& a, const af::Event& b) { return a.start < b.start; }); return; }
        out = af::mergeLocked (keep, af::generate (src.mono.data(), src.mono.size(), src.sampleRate, src.phrases, src.tempo, st, src.sectionEnd, src.sectionDensity));
    }

    //==========================================================================
    // design/autofx_ai.png (2026-11-10): the dark AI look - the real waveforms (the vocal and each FX clip's own sound),
    // a round Play / Pause, Stop, back to the start, the time and the bar, Dry | With FX, Zoom; the locks on the clips.
    class Dialog : public Component, private Timer
    {
    public:
        // the settings, the FX as shown (locked ones included) and whether the AUTO FX bus gets its live plug-ins
        // hand: the mode and the marks (handToVar)
        std::function<void (const af::Settings&, const std::vector<af::Event>&, bool, const var& hand)> onCreate;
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
            zoom.setColour (Slider::trackColourId, K::accent); zoom.setColour (Slider::backgroundColourId, K::chipOff);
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
                removed.clear();
                regenerate();
            };
            cancel.onClick = [this] { close(); };
            create.onClick = [this]
            {
                save (settings, liveBus);
                auto cb = onCreate; auto s = settings; auto ev = events; auto lb = liveBus; const auto hand = handToVar (mode, marks, locked, removed);
                close();
                if (cb) cb (s, ev, lb, hand);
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
                k.setPopupMenuEnabled (false);
                k.addMouseListener (&knobKeys, false);
            };
            // (2026-12-26, tools-68) a double-click resets a knob, a right-click asks for its value
            knobKeys.f = [this] (Slider& k)
            {
                Component::SafePointer<Slider> sp (&k);
                UI::askValue (k.getScreenBounds(), "Value (" + String (k.getMinimum(), 0) + " ... " + String (k.getMaximum(), 0) + k.getTextValueSuffix() + ")", String (k.getValue(), k.getInterval() < 1.0 ? 1 : 0), "20 = set   +5 / --5 = up / down by 5",
                              [sp] (const String& t) { if (sp != nullptr) if (auto x = UI::parseValueEdit (t, sp->getValue(), sp->getMinimum(), sp->getMaximum())) sp->setValue (*x); });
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
            {
                const af::Settings d;                       // (the values a new installation starts with)
                const std::pair<Slider*, double> back[10] = { { &density, d.density * 100 }, { &level, d.levelDb }, { &variety, d.variety }, { &underDensity, d.underDensity * 100 }, { &underLevel, d.underLevelDb },
                                                              { &underVariety, d.underVariety }, { &startDensity, d.startDensity * 100 }, { &fillDensity, d.fillDensity * 100 }, { &washDensity, d.washDensity * 100 }, { &pumpDensity, d.pumpDensity * 100 } };
                for (auto& b : back) b.first->setDoubleClickReturnValue (true, b.second);
            }
            // the modes and the recipes (user 2026-12-22, design/autofx_marks_mock.png)
            look.accA = K::accent; look.accB = K::accent2; look.accGrad = Colour (0xff2a72d6);
            playBtn.colour = K::accent;
            recipes = loadRecipes();
            mode = jlimit (0, 2, Settings::get().getIntValue ("autofx.mode", (int) automatic));
            const char* mn[3] = { "Automatic", "By hand", "Mixed" };
            for (int i = 0; i < 3; ++i)
            {
                auto& b = modeBtn[(size_t) i];
                b.setButtonText (mn[i]); b.getProperties().set ("pill", true);
                b.setClickingTogglesState (true); b.setRadioGroupId (8851);
                b.setToggleState (i == mode, dontSendNotification);
                b.onClick = [this, i] { if (modeBtn[(size_t) i].getToggleState()) setMode (i); };
                addAndMakeVisible (b);
            }
            for (auto* b : { &newRecipeBtn, &sectionBtn, &clearMarksBtn }) addChildComponent (*b);
            newRecipeBtn.onClick = [this] { newRecipe(); };
            sectionBtn.onClick = [this] { markSectionEnds(); };
            clearMarksBtn.onClick = [this] { marks.clear(); regenerate(); };
            setSize (1360, 880);
            updateModeControls();
            regenerate();
        }
        int currentMode() const { return mode; }
        int numMarks() const { return (int) marks.size(); }
        const std::vector<String>& notes() const { return markNotes; }
        std::vector<af::Recipe>& allRecipes() { return recipes; }
        // the recipe `ri` (or one effect: ri -1 and `own`) at a phrase; another mark on the same phrase is replaced
        void setMark (int phrase, bool atEnd, int ri, af::Recipe own = {}, bool now = true)
        {
            if (source == nullptr || phrase < 0 || phrase >= (int) source->phrases.size()) return;
            marks.erase (std::remove_if (marks.begin(), marks.end(), [&] (const Mark& m) { return m.phrase == phrase; }), marks.end());
            Mark m; m.phrase = phrase; m.atEnd = atEnd; m.recipeIndex = ri;
            m.recipe = ri >= 0 && ri < (int) recipes.size() ? recipes[(size_t) ri] : std::move (own);
            marks.push_back (std::move (m));
            std::sort (marks.begin(), marks.end(), [] (const Mark& a, const Mark& b) { return a.phrase < b.phrase; });
            if (mode == automatic) { modeBtn[(size_t) mixed].setToggleState (true, dontSendNotification); setMode (mixed, false); }
            if (now) regenerate();
        }
        void removeMark (int phrase)
        {
            marks.erase (std::remove_if (marks.begin(), marks.end(), [&] (const Mark& m) { return m.phrase == phrase; }), marks.end());
            regenerate();
        }
        void setMode (int m, bool regen = true)
        {
            mode = jlimit (0, 2, m);
            Settings::get().setValue ("autofx.mode", mode);
            updateModeControls(); resized(); repaint();
            if (regen) regenerate();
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
        // (2026-12-26, tools-41) a right-click on an FX: another one in its place, off, or locked - the others stay as they are
        void fxMenu (size_t i)
        {
            if (i >= events.size() || computing) return;
            const int id = genId;
            Component::SafePointer<Dialog> safe (this);
            auto still = [safe, id, i] { return safe != nullptr && safe->genId == id && i < safe->events.size(); };
            PopupMenu m;
            auto mk = isHand (events[i]) ? std::find_if (marks.begin(), marks.end(), [&] (const Mark& x) { return x.phrase == events[i].phrase; }) : marks.end();
            if (mk != marks.end())
                m.addItem (String (CharPointer_UTF8 ("Another recipe or effect here\xe2\x80\xa6")), [safe, phrase = mk->phrase, end = mk->atEnd] { if (safe != nullptr) safe->placeMenu (phrase, end); });
            else m.addItem ("Another FX here", [safe, still, i] { if (still()) safe->anotherHere (i); });
            m.addItem ("Remove", [safe, still, i] { if (still()) safe->removeFx (i); });
            m.addSeparator();
            m.addItem (isLocked (events[i]) ? "Unlock" : "Lock (Random and every change keep it)", [safe, still, i] { if (still()) safe->toggleLock (i); });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
        }
        void anotherHere (size_t i)
        {
            if (source == nullptr || i >= events.size()) return;
            // (2026-12-26, main-27) looked for on its own thread; when nothing else fits, the header says so
            if (computing) return;
            auto st = settings; st.duck = ! liveBus;
            const int id = genId, phrase = events[i].phrase, slot = events[i].slot(); const double start = events[i].start; const String was (events[i].label);
            computing = true; create.setEnabled (false); repaint();
            Thread::launch ([src = source, st, id, phrase, slot, start, was, alive_ = alive, w = work, safe = Component::SafePointer<Dialog> (this)]
            {
                std::lock_guard<std::mutex> one (w->lock);
                auto pick = another (*src, st, phrase, slot, was, [w] { return w->latest < 0; });
                MessageManager::callAsync ([safe, id, phrase, slot, start, was, alive_, pick = std::move (pick)]
                {
                    if (! *alive_ || safe == nullptr || id != safe->genId) return;          // (made anew meanwhile: that ends "making")
                    safe->computing = false; safe->create.setEnabled (true); safe->repaint();
                    if (! pick)
                    {
                        safe->headNote = "no other FX fits there";
                        Timer::callAfterDelay (4000, [safe] { if (safe != nullptr) { safe->headNote = {}; safe->repaint(); } });
                        return;
                    }
                    for (size_t k = 0; k < safe->events.size(); ++k)
                        if (auto& e = safe->events[k]; e.phrase == phrase && e.slot() == slot && e.start == start && was == String (e.label)) { safe->replaceFx (k, *pick); return; }
                });
            });
        }
        String headNote;
        // the FX i is `e` now (locked, so it stays), or gone; nothing else is made again
        void replaceFx (size_t i, const af::Event& e)
        {
            unlockAt (events[i]);
            locked.push_back (e); events[i] = e; fxChanged();
        }
        void removeFx (size_t i)
        {
            if (i >= events.size()) return;
            const auto e = events[i];
            unlockAt (e);
            if (isHand (e))              // out of its mark: that effect goes from the mark's own copy of the recipe
                for (size_t k = 0; k < marks.size(); ++k)
                    if (marks[k].phrase == e.phrase)
                    {
                        auto& items = marks[k].recipe.items;
                        if (auto it = std::find_if (items.begin(), items.end(), [&] (const af::RecipeItem& x) { return x.kind == e.kind; }); it != items.end()) items.erase (it);
                        marks[k].recipeIndex = -1;
                        if (items.empty()) marks.erase (marks.begin() + (long) k);
                        break;
                    }
            if (! isHand (e) || mode == mixed) removed.push_back ({ e.phrase, e.slot() });          // (it does not come back with the next change; Random forgets it)
            events.erase (events.begin() + (long) i);
            fxChanged();
        }
        std::vector<std::pair<int, int>> removed;
        void dropRemoved (std::vector<af::Event>& ev) const
        {
            ev.erase (std::remove_if (ev.begin(), ev.end(), [this] (const af::Event& e)
            {
                return ! isLocked (e) && ! isHand (e) && std::any_of (removed.begin(), removed.end(), [&e] (const std::pair<int, int>& r) { return r.first == e.phrase && r.second == e.slot(); });
            }), ev.end());
        }
        void unlockAt (const af::Event& e) { locked.erase (std::remove_if (locked.begin(), locked.end(), [&] (const af::Event& l) { return l.phrase == e.phrase && l.slot() == e.slot() && l.start == e.start; }), locked.end()); }
        void fxChanged()
        {
            restored = false;                       // (c10-16)
            ++eventsVersion; updateRandomText(); repaint();
            if (playing && onPlay && ! dryBtn[0].getToggleState()) onPlay (fxMix(), source->sampleRate, playAt);
        }
        bool isLocked (const af::Event& e) const
        {
            return std::any_of (locked.begin(), locked.end(), [&] (const af::Event& l) { return l.phrase == e.phrase && l.slot() == e.slot() && l.start == e.start && l.label == e.label; });
        }
        int numLocked() const { return (int) locked.size(); }
        ~Dialog() override { if (onStop) onStop(); *alive = false;      // the preview always off when it closes (278)
            work->latest = -1; setLookAndFeel (nullptr); }              // (tools-63: the FX in the making run out on their own thread, nothing waits for them)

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
        void restore (const af::Settings& st, bool live_, std::vector<af::Event> current, const var& hand = {})
        {
            ++genId;                                           // (the first roll of the constructor is not wanted)
            const auto key = settings;
            settings = st; settings.keyTonic = key.keyTonic; settings.keyMinor = key.keyMinor;
            liveBus = live_; live.setToggleState (liveBus, dontSendNotification);
            syncKnobs();
            events = std::move (current); locked.clear(); ++eventsVersion;
            // (2026-12-26, tools-6) the marks and the mode too: without them the next change made everything from nothing. One made before
            // they were kept: its FX are locked, so none is lost
            marks.clear(); handEvents.clear(); removed.clear();
            if (hand.isObject())
            {
                locked = lockedFromVar (hand, events);          // (c10-3)
                if (auto* a = hand["removed"].getArray()) for (auto& i : *a) removed.push_back ({ (int) i["p"], (int) i["s"] });
                mode = jlimit (0, 2, (int) hand["mode"]);
                for (auto& m : marksFromVar (hand, recipes)) if (source != nullptr && m.phrase >= 0 && m.phrase < (int) source->phrases.size()) marks.push_back (m);
                if (mode != automatic) for (auto& e : events) if (std::any_of (marks.begin(), marks.end(), [&] (const Mark& m) { return m.phrase == e.phrase; })) handEvents.push_back (e);
                for (int i = 0; i < 3; ++i) modeBtn[(size_t) i].setToggleState (i == mode, dontSendNotification);
                updateModeControls(); resized();
            }
            else if (mode != automatic) locked = events;
            updateRandomText();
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
            if (source == nullptr || source->mono.empty()) { events.clear(); handEvents.clear(); ++eventsVersion; repaint(); return; }
            auto st = settings; st.duck = ! liveBus;          // a live ducking compressor on the bus does it instead
            const int id = ++genId;
            restored = false;
            computing = true; create.setEnabled (false); repaint();
            auto src = source; auto lk = locked; auto alive_ = alive; auto mk = marks; const int md = mode;
            Component::SafePointer<Dialog> safe (this);
            work->latest = id;
            Thread::launch ([src, lk, st, id, alive_, safe, mk, md, w = work]
            {
                std::lock_guard<std::mutex> one (w->lock);
                if (w->latest != id) return;                    // a request still waiting is not needed any more
                std::vector<af::Event> ev, hand; std::vector<String> nt;
                computeFx (*src, lk, st, mk, md, ev, hand, nt);
                MessageManager::callAsync ([safe, id, alive_, ev = std::move (ev), hand = std::move (hand), nt = std::move (nt)]() mutable
                {
                    if (! *alive_ || safe == nullptr || id != safe->genId) return;
                    safe->handEvents = std::move (hand); safe->dropRemoved (ev); safe->events = std::move (ev); safe->markNotes = std::move (nt); ++safe->eventsVersion; safe->computing = false; safe->create.setEnabled (true); safe->updateRandomText(); safe->repaint();
                    if (safe->playing && safe->onPlay && ! safe->dryBtn[0].getToggleState()) safe->onPlay (safe->fxMix(), safe->source->sampleRate, safe->playAt);
                });
            });
        }
        // the same, now (tests)
        void regenerateNow()
        {
            ++genId;
            auto st = settings; st.duck = ! liveBus;
            if (source != nullptr && ! source->mono.empty()) computeFx (*source, locked, st, marks, mode, events, handEvents, markNotes);
            else { events.clear(); handEvents.clear(); markNotes.clear(); }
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
            g.fillAll (K::bg);
            // the header
            g.setColour (K::header); g.fillRect (0, 0, getWidth(), headerH);
            g.setColour (K::line); g.fillRect (0, headerH - 1, getWidth(), 1);
            spark (g, 26, (float) headerH / 2, 9.0f, C::cyan);
            g.setColour (C::text); g.setFont (FontOptions (21.0f, Font::bold));
            g.drawText ("Auto FX", 42, 0, 110, headerH, Justification::centredLeft);
            {
                const String dot (CharPointer_UTF8 ("  \xc2\xb7  "));
                String info; info << "AI listened:  \"" << (source ? source->name : String()) << "\"" << dot << (source ? (int) source->phrases.size() : 0) << (source && source->phrases.size() == 1 ? " phrase" : " phrases") << dot
                                  << (headNote.isNotEmpty() ? headNote : computing ?String (CharPointer_UTF8 ("making\xe2\x80\xa6")) : String ((int) events.size()) + " FX" + (restored ? "  (as made)" : ""))
                                  << dot << (source ? source->tempoText : String());
                const int w = GlyphArrangement::getStringWidthInt (FontOptions (12.5f), info) + 50;
                auto chip = Rectangle<float> (160, (float) headerH / 2 - 14, (float) std::min (w, modeBtn[0].getX() - 180), 28);
                g.setColour (Colour (0xff1a1a1a)); g.fillRoundedRectangle (chip, 14.0f);
                g.setColour (K::line2); g.drawRoundedRectangle (chip, 14.0f, 1.0f);
                spark (g, chip.getX() + 16, chip.getCentreY(), 6.5f, K::accent2);
                g.setColour (C::text); g.setFont (FontOptions (12.5f));
                g.drawText (info, chip.withTrimmedLeft (30).withTrimmedRight (10).toNearestInt(), Justification::centredLeft, true);
            }
            // the left panel
            auto panel = [&] (Rectangle<int> r)
            {
                g.setColour (K::panel); g.fillRoundedRectangle (r.toFloat(), 12.0f);
                g.setColour (K::line); g.drawRoundedRectangle (r.toFloat(), 12.0f, 1.0f);
            };
            panel (leftArea); panel (previewArea);
            if (mode != automatic) { paintRecipes (g); paintPreview (g, previewArea); return; }
            for (auto& r : rows) paintRow (g, r);
            // the knobs
            g.setColour (K::line); g.fillRect (leftArea.getX() + 14, knobArea.getY() - 6, leftArea.getWidth() - 28, 1);
            g.setColour (C::text2); g.setFont (FontOptions (10.0f, Font::bold));
            struct Grp { const char* t; Slider* first; int n; };
            const Grp grps[4] = { { "Phrase ends", &density, 3 }, { "Under the voice", &underDensity, 3 }, { "SWELL / FILL", &startDensity, 2 }, { "Ducking", &washDensity, 2 } };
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
            {
                const int mw[3] = { 92, 76, 70 };
                int mx = mine.getX() - 24 - (mw[0] + mw[1] + mw[2]);
                for (int i = 0; i < 3; ++i) { modeBtn[(size_t) i].setBounds (mx, headerH / 2 - 15, mw[i], 30); mx += mw[i]; }
            }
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
            newRecipeBtn.setBounds (leftArea.getRight() - 136, leftArea.getY() + 10, 122, 28);
            const int bw = (leftArea.getWidth() - 34) / 2;
            sectionBtn.setBounds (leftArea.getX() + 12, leftArea.getBottom() - 48, bw, 36);
            clearMarksBtn.setBounds (sectionBtn.getRight() + 10, leftArea.getBottom() - 48, bw, 36);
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
            if (mode != automatic && leftArea.contains (e.getPosition()))
            {
                auto& at = cardsArea.contains (e.position) ? cardsAt : itemsAt;
                at = jlimit (0.0f, &at == &cardsAt ? cardsMax : itemsMax, at - w.deltaY * 220.0f);
                repaint (leftArea); return;
            }
            if (! lanesArea.contains (e.position)) return;
            if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { zoom.setValue (std::clamp (zoom.getValue() * std::exp ((double) Wheel::amount (w) * 2.2), 1.0, 16.0)); return; }       // (2026-12-26, control-3: by how far, not by how many moves)
            viewStart -= Wheel::amount (w) * viewLen() * 0.25; clampView(); repaint (previewArea);
        }
        void mouseDown (const MouseEvent& e) override
        {
            grabKeyboardFocus();
            if (mode != automatic)
            {
                for (auto& h : placeHits) if (h.r.contains (e.position)) { placeMenu (h.a, h.b != 0); return; }
                if (leftArea.contains (e.getPosition())) { recipeClick (e); return; }
            }
            for (size_t i = 0; i < hits.size(); ++i)
                if (hits[i].expanded (2.0f).contains (e.position)) { if (e.mods.isPopupMenu()) fxMenu (i); else toggleLock (i); return; }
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
                g.setColour (Colour (over ? 0xff3a3a3a : 0xff303030)); g.fillRoundedRectangle (r, 9.0f);
                const float cx = r.getCentreX(), cy = r.getCentreY();
                g.setColour (Colours::white); g.fillRect (cx - 7, cy - 7, 2.5f, 14.0f);
                Path p; p.addTriangle (cx + 7, cy - 7, cx + 7, cy + 7, cx - 4, cy); g.fillPath (p);
            }
        };

        // ---- the modes, the recipes and the marks (user 2026-12-22, design/autofx_marks_mock.png)
        int mode = automatic;
        std::array<TextButton, 3> modeBtn;
        TextButton newRecipeBtn { "+ New recipe" }, sectionBtn { "At every section end" }, clearMarksBtn { "Clear marks" };
        std::vector<af::Recipe> recipes;
        int curRecipe = 0;
        std::vector<Mark> marks;
        std::vector<af::Event> handEvents;          // the marks' FX (as made)
        std::vector<String> markNotes;              // what did not fit at a mark
        struct Hit { Rectangle<float> r; int a = -1, b = -1, what = 0; };
        std::vector<Hit> recipeHits, itemHits, placeHits;
        Rectangle<float> addItemRect, cardsArea, itemsArea;
        float cardsAt = 0, cardsMax = 0, itemsAt = 0, itemsMax = 0;          // how far the two lists are scrolled (points)

        static double defaultLevel (af::Kind k) { const auto p = af::placeOf (k); return p == af::Place::before ? -9.0 : p == af::Place::over ? -14.0 : -7.0; }
        bool isHand (const af::Event& e) const
        {
            return std::any_of (handEvents.begin(), handEvents.end(), [&] (const af::Event& h) { return h.phrase == e.phrase && h.kind == e.kind && h.start == e.start; });
        }
        int sectionEndCount() const
        {
            if (source == nullptr || ! source->sectionEnd) return 0;
            int n = 0; for (auto& p : source->phrases) if (source->sectionEnd (p.end)) ++n;
            return n;
        }
        void updateModeControls()
        {
            const bool rm = mode != automatic;
            for (auto* k : { &density, &level, &variety, &underDensity, &underLevel, &underVariety, &startDensity, &fillDensity, &washDensity, &pumpDensity })
                k->setVisible (! rm);
            newRecipeBtn.setVisible (rm); sectionBtn.setVisible (rm); clearMarksBtn.setVisible (rm);
            const int n = sectionEndCount();
            sectionBtn.setButtonText (n > 0 ? "At every section end (" + String (n) + ")" : String ("At every section end"));
            sectionBtn.setEnabled (n > 0 && ! recipes.empty());
            random.setEnabled (mode != byHand);
        }
        // a recipe changed: remembered, and the marks that use it made again
        void recipeChanged()
        {
            saveRecipes (recipes);
            for (auto& m : marks) if (m.recipeIndex == curRecipe && curRecipe < (int) recipes.size()) m.recipe = recipes[(size_t) curRecipe];
            updateModeControls();
            regenerate();
        }
        void newRecipe()
        {
            recipes.push_back ({ "Recipe " + std::to_string (recipes.size() + 1), {} });
            curRecipe = (int) recipes.size() - 1;
            cardsAt = 1.0e6f; itemsAt = 0;                      // (the end of the list, where the new one is; held to the range when drawn)
            saveRecipes (recipes); updateModeControls(); repaint();
            addItemMenu();
        }
        void markSectionEnds()
        {
            if (source == nullptr || ! source->sectionEnd || recipes.empty()) return;
            const int ri = jlimit (0, (int) recipes.size() - 1, curRecipe);
            for (size_t i = 0; i < source->phrases.size(); ++i)
                if (source->sectionEnd (source->phrases[i].end)) setMark ((int) i, true, ri, {}, false);
            regenerate();
        }
        void addItemMenu()
        {
            if (recipes.empty()) return;
            PopupMenu m;
            const af::Place order[3] = { af::Place::before, af::Place::over, af::Place::after };
            const char* head[3] = { "Before the phrase", "Over its words", "After it" };
            for (int pi = 0; pi < 3; ++pi)
            {
                m.addSectionHeader (head[pi]);
                for (int k = 0; k < af::numKinds; ++k)
                    if (af::placeOf ((af::Kind) k) == order[pi])
                        m.addItem (kindTitle (k), [this, k]
                        {
                            if (curRecipe >= (int) recipes.size()) return;
                            recipes[(size_t) curRecipe].items.push_back ({ (af::Kind) k, settings.choice[k], defaultLevel ((af::Kind) k) });
                            itemsAt = 1.0e6f;
                            recipeChanged();
                        });
            }
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
        }
        void recipeMenu (int i)
        {
            PopupMenu m;
            m.addItem (String (CharPointer_UTF8 ("Rename\xe2\x80\xa6")), [this, i]
            {
                auto* w = new AlertWindow ("Recipe", "A name for this recipe", MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", String (recipes[(size_t) i].name));
                w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
                Component::SafePointer<Dialog> safe (this);
                w->enterModalState (true, ModalCallbackFunction::create ([safe, w, i] (int r)
                {
                    if (r != 1 || safe == nullptr || i >= (int) safe->recipes.size()) return;
                    if (auto n = w->getTextEditorContents ("name").trim(); n.isNotEmpty())
                    {
                        safe->recipes[(size_t) i].name = n.toStdString();
                        for (auto& mk : safe->marks) if (mk.recipeIndex == i) mk.recipe.name = n.toStdString();
                        saveRecipes (safe->recipes); safe->repaint();
                    }
                }), true);
            });
            m.addItem ("Duplicate", [this, i] { auto r = recipes[(size_t) i]; r.name += " 2"; recipes.push_back (r); curRecipe = (int) recipes.size() - 1; cardsAt = 1.0e6f; itemsAt = 0; saveRecipes (recipes); repaint(); });
            m.addItem ("Delete", recipes.size() > 1, false, [this, i]
            {
                recipes.erase (recipes.begin() + i);
                for (auto& mk : marks) { if (mk.recipeIndex == i) mk.recipeIndex = -1; else if (mk.recipeIndex > i) --mk.recipeIndex; }   // the marks keep their FX
                curRecipe = jlimit (0, (int) recipes.size() - 1, curRecipe >= i ? curRecipe - 1 : curRecipe);
                saveRecipes (recipes); updateModeControls(); repaint();
            });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
        }
        void recipeClick (const MouseEvent& e)
        {
            for (auto& h : recipeHits)
                if (h.r.contains (e.position))
                {
                    if (curRecipe != h.a) itemsAt = 0;
                    curRecipe = h.a; repaint();
                    if (e.mods.isPopupMenu()) recipeMenu (h.a);
                    return;
                }
            if (addItemRect.contains (e.position)) { addItemMenu(); return; }
            for (auto& h : itemHits)
            {
                if (! h.r.contains (e.position) || h.a >= (int) recipes.size() || h.b >= (int) recipes[(size_t) h.a].items.size()) continue;
                auto& item = recipes[(size_t) h.a].items[(size_t) h.b];
                const int ri = h.a, ii = h.b;
                if (h.what == 3) { recipes[(size_t) ri].items.erase (recipes[(size_t) ri].items.begin() + ii); recipeChanged(); return; }
                PopupMenu m;
                if (h.what == 1)
                {
                    const auto ch = af::choices (item.kind, source ? source->tempo.beatsPerBar : 4);
                    for (int c = 0; c < (int) ch.size(); ++c)
                        m.addItem (String (CharPointer_UTF8 (ch[(size_t) c].first.c_str())), true, item.choice == c,
                                   [this, ri, ii, c] { if (ri < (int) recipes.size() && ii < (int) recipes[(size_t) ri].items.size()) { recipes[(size_t) ri].items[(size_t) ii].choice = c; recipeChanged(); } });
                }
                else
                {
                    for (double l : { 0.0, -3.0, -6.0, -7.0, -9.0, -12.0, -14.0, -18.0, -24.0 })
                        m.addItem (UI::whole (l).replace ("-", String (CharPointer_UTF8 ("\xe2\x88\x92"))) + " dB", true, std::abs (item.levelDb - l) < 0.01,
                                   [this, ri, ii, l] { if (ri < (int) recipes.size() && ii < (int) recipes[(size_t) ri].items.size()) { recipes[(size_t) ri].items[(size_t) ii].levelDb = l; recipeChanged(); } });
                }
                m.showMenuAsync (PopupMenu::Options().withMousePosition());
                return;
            }
        }
        // a place found on the vocal (a phrase's start or end): a recipe there, one effect, or the mark off
        void placeMenu (int phrase, bool atEnd)
        {
            if (source == nullptr || phrase < 0 || phrase >= (int) source->phrases.size()) return;
            const auto& p = source->phrases[(size_t) phrase];
            const double t = atEnd ? p.end : p.start;
            const int bpb = jmax (1, source->tempo.beatsPerBar);
            const double b = source->tempo.toBeats (t);
            PopupMenu m;
            m.addSectionHeader (String (atEnd ? "Phrase end" : "Phrase start") + String (CharPointer_UTF8 (" \xc2\xb7 bar ")) + String (std::floor (b / bpb) + 1 + std::fmod (b, (double) bpb) / 10.0, 1));
            for (int i = 0; i < (int) recipes.size(); ++i)
                m.addItem (String (recipes[(size_t) i].name), [this, phrase, atEnd, i] { curRecipe = i; setMark (phrase, atEnd, i); });
            PopupMenu one;
            for (int k = 0; k < af::numKinds; ++k)
                one.addItem (kindTitle (k), [this, phrase, atEnd, k]
                { setMark (phrase, atEnd, -1, af::Recipe { kindTitle (k), { { (af::Kind) k, settings.choice[k], defaultLevel ((af::Kind) k) } } }); });
            m.addSeparator();
            m.addSubMenu (String (CharPointer_UTF8 ("One Effect\xe2\x80\xa6")), one);
            const bool has = std::any_of (marks.begin(), marks.end(), [&] (const Mark& mk) { return mk.phrase == phrase; });
            if (has) m.addItem ("Remove the Mark (automatic there)", [this, phrase] { removeMark (phrase); });
            m.showMenuAsync (PopupMenu::Options().withMousePosition());
        }

        void paintRecipes (Graphics& g)
        {
            using namespace AiLook;
            recipeHits.clear(); itemHits.clear(); addItemRect = {};
            auto L = leftArea.reduced (12, 0).toFloat();
            float y = (float) leftArea.getY() + 10;
            g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
            g.drawText ("Recipes", (int) L.getX() + 4, (int) y, 120, 28, Justification::centredLeft);
            g.setColour (C::text3); g.setFont (FontOptions (11.0f));
            g.drawText ("several effects at one place", (int) L.getX() + 108, (int) y, 200, 28, Justification::centredLeft);
            y += 38;
            const float cardH = recipes.size() > 5 ? 46.0f : 56.0f;
            // (2026-12-26, tools-40) both lists scroll (the wheel): the 7th recipe and the 5th effect could not be seen
            auto bar = [&] (Rectangle<float> r, float total, float at)
            {
                if (total <= r.getHeight() + 0.5f) return;
                const float h = jmax (24.0f, r.getHeight() * r.getHeight() / total);
                g.setColour (Colours::white.withAlpha (0.25f)); g.fillRoundedRectangle (r.getRight() + 3.0f, r.getY() + (r.getHeight() - h) * at / (total - r.getHeight()), 4.0f, h, 2.0f);
            };
            const float cardsAll = (float) recipes.size() * (cardH + 7);
            cardsArea = { L.getX(), y, L.getWidth(), jmin (cardsAll, (float) leftArea.getY() + 330 + cardH - y) };
            cardsMax = jmax (0.0f, cardsAll - cardsArea.getHeight()); cardsAt = jlimit (0.0f, cardsMax, cardsAt);
            bar (cardsArea, cardsAll, cardsAt);
            g.saveState(); g.reduceClipRegion (cardsArea.expanded (1.0f, 0.0f).toNearestInt());
            y -= cardsAt;
            for (int i = 0; i < (int) recipes.size(); ++i)
            {
                if (y + cardH < cardsArea.getY() || y > cardsArea.getBottom()) { y += cardH + 7; continue; }
                const auto& r = recipes[(size_t) i];
                const bool sel = i == curRecipe;
                Rectangle<float> c (L.getX(), y, L.getWidth(), cardH);
                g.setColour (sel ? K::selCard : K::card); g.fillRoundedRectangle (c, 9.0f);
                g.setColour (sel ? K::accent : K::line2); g.drawRoundedRectangle (c.reduced (0.5f), 9.0f, sel ? 1.5f : 1.0f);
                g.setColour (C::text); g.setFont (FontOptions (13.0f, Font::bold));
                g.drawText (String (r.name), (int) c.getX() + 12, (int) c.getY() + 7, (int) c.getWidth() - 190, 18, Justification::centredLeft, true);
                int used = 0; for (auto& mk : marks) if (mk.recipeIndex == i) ++used;
                if (used > 0)
                {
                    const String u = String (used) + (used == 1 ? " mark" : " marks");
                    const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (10.5f), u) + 12;
                    const float nx = c.getX() + 16 + (float) GlyphArrangement::getStringWidthInt (FontOptions (13.0f, Font::bold), String (r.name));
                    g.setColour (K::chipOff); g.fillRoundedRectangle (nx, c.getY() + 8, tw, 16, 4.0f);
                    g.setColour (C::text2); g.setFont (FontOptions (10.5f)); g.drawText (u, (int) nx, (int) c.getY() + 8, (int) tw, 16, Justification::centred);
                }
                String tags;
                for (auto& it : r.items) tags << (tags.isEmpty() ? "" : String (CharPointer_UTF8 (" \xc2\xb7 "))) << kindTitle (it.kind);
                if (tags.isEmpty()) tags = "(empty - add an effect)";
                g.setColour (C::text2); g.setFont (FontOptions (11.0f));
                g.drawText (tags, (int) c.getX() + 12, (int) c.getY() + (int) cardH - 24, (int) c.getWidth() - 180, 16, Justification::centredLeft, true);
                // the small picture: the mark (a white line) and where each effect sits around it
                auto mini = Rectangle<float> (c.getRight() - 160, c.getY() + 7, 148, cardH - 14);
                g.setColour (Colour (0xff141414)); g.fillRoundedRectangle (mini, 6.0f);
                g.setColour (Colour (0xff2c2c2c)); g.drawRoundedRectangle (mini, 6.0f, 1.0f);
                const float mx = mini.getX() + 74;
                const int n = (int) r.items.size();
                for (int j = 0; j < n; ++j)
                {
                    const float h = (mini.getHeight() - 6) / (float) n - 2, yy = mini.getY() + 3 + (float) j * (h + 2);
                    const auto pl = af::placeOf (r.items[(size_t) j].kind);
                    const float a = pl == af::Place::before ? mx - 24 : pl == af::Place::over ? mx - 38 : mx, w = pl == af::Place::before ? 24.0f : pl == af::Place::over ? 38.0f : 30.0f;
                    g.setColour (kindColour (r.items[(size_t) j].kind)); g.fillRoundedRectangle (a, yy, w, h, 2.0f);
                }
                g.setColour (Colours::white); g.fillRect (mx, mini.getY(), 1.5f, mini.getHeight());
                recipeHits.push_back ({ c.getIntersection (cardsArea), i, -1, 0 });
                y += cardH + 7;
            }
            g.restoreState();
            // the chosen recipe's effects
            y = cardsArea.getBottom() + 6;
            g.setColour (K::line); g.fillRect (L.getX(), y, L.getWidth(), 1.0f);
            y += 8;
            if (curRecipe < (int) recipes.size())
            {
                const auto& r = recipes[(size_t) curRecipe];
                g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
                g.drawText ("Edit", (int) L.getX() + 4, (int) y, 60, 26, Justification::centredLeft);
                g.setColour (C::text); g.setFont (FontOptions (14.0f, Font::bold));
                g.drawText (String (r.name), (int) L.getX() + 58, (int) y, (int) L.getWidth() - 200, 26, Justification::centredLeft, true);
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText ("right-click a recipe: rename / delete", (int) L.getRight() - 220, (int) y, 216, 26, Justification::centredRight);
                y += 32;
                const float itemsAll = (float) r.items.size() * 54.0f;
                itemsArea = { L.getX(), y, L.getWidth(), jmin (itemsAll, jmax (54.0f, (float) sectionBtn.getY() - 132.0f - y)) };
                itemsMax = jmax (0.0f, itemsAll - itemsArea.getHeight()); itemsAt = jlimit (0.0f, itemsMax, itemsAt);
                bar (itemsArea, itemsAll, itemsAt);
                g.saveState(); g.reduceClipRegion (itemsArea.expanded (1.0f, 0.0f).toNearestInt());
                y -= itemsAt;
                for (int j = 0; j < (int) r.items.size(); ++j)
                {
                    if (y + 48 < itemsArea.getY() || y > itemsArea.getBottom()) { y += 54; continue; }
                    const auto& it = r.items[(size_t) j];
                    const auto col = kindColour (it.kind);
                    Rectangle<float> row (L.getX(), y, L.getWidth(), 48);
                    g.setColour (K::card); g.fillRoundedRectangle (row, 9.0f);
                    g.setColour (K::line2); g.drawRoundedRectangle (row.reduced (0.5f), 9.0f, 1.0f);
                    g.setColour (col); g.fillRoundedRectangle (row.getX() + 10, row.getY() + 8, 4, row.getHeight() - 16, 2.0f);
                    g.setColour (C::text); g.setFont (FontOptions (12.5f, Font::bold));
                    g.drawText (kindTitle (it.kind), (int) row.getX() + 22, (int) row.getY() + 6, 150, 17, Justification::centredLeft, true);
                    const auto pl = af::placeOf (it.kind);
                    for (int q = 0; q < 3; ++q)
                    {
                        Rectangle<float> pc (row.getX() + 22 + (float) q * 47, row.getY() + 27, 45, 14);
                        const bool on = (int) pl == q;
                        g.setColour (on ? col : K::chipOff); g.fillRoundedRectangle (pc, 3.0f);
                        g.setColour (on ? Colours::white : C::text3); g.setFont (FontOptions (8.5f, Font::bold));
                        g.drawText (placeName ((af::Place) q), pc.toNearestInt(), Justification::centred);
                    }
                    auto pill = [&] (Rectangle<float> pr, const String& t, int what)
                    {
                        g.setColour (Colour (0xff1a1a1a)); g.fillRoundedRectangle (pr, 6.0f);
                        g.setColour (K::line2); g.drawRoundedRectangle (pr, 6.0f, 1.0f);
                        g.setColour (C::text); g.setFont (FontOptions (11.5f));
                        g.drawText (t, pr.reduced (8, 0).toNearestInt(), Justification::centredLeft, true);
                        g.setColour (C::text3); g.setFont (FontOptions (8.0f));
                        g.drawText (String (CharPointer_UTF8 ("\xe2\x96\xbc")), pr.reduced (6, 0).toNearestInt(), Justification::centredRight);
                        itemHits.push_back ({ pr.getIntersection (itemsArea), curRecipe, j, what });
                    };
                    const auto ch = af::choices (it.kind, source ? source->tempo.beatsPerBar : 4);
                    const String cv = ch.empty() ? String() : String (CharPointer_UTF8 (ch[(size_t) jlimit (0, (int) ch.size() - 1, it.choice)].first.c_str()));
                    const String minus (CharPointer_UTF8 ("\xe2\x88\x92"));
                    pill ({ row.getRight() - 196, row.getCentreY() - 13, 86, 26 }, cv.replace ("-", minus), 1);
                    pill ({ row.getRight() - 104, row.getCentreY() - 13, 74, 26 }, UI::tempoText (it.levelDb).replace ("-", minus) + " dB", 2);
                    Rectangle<float> x (row.getRight() - 26, row.getCentreY() - 10, 20, 20);
                    g.setColour (C::text3); g.setFont (FontOptions (14.0f)); g.drawText (String (CharPointer_UTF8 ("\xc3\x97")), x.toNearestInt(), Justification::centred);
                    itemHits.push_back ({ x.getIntersection (itemsArea), curRecipe, j, 3 });
                    y += 54;
                }
                g.restoreState();
                y = itemsArea.getBottom();
                addItemRect = { L.getX(), y, L.getWidth(), 34 };
                Path dash; dash.addRoundedRectangle (addItemRect.reduced (0.5f), 9.0f);
                Path out; const float d[2] = { 5.0f, 4.0f };
                PathStrokeType (1.4f).createDashedStroke (out, dash, d, 2);
                g.setColour (Colour (0xff4b4b4b)); g.fillPath (out);
                g.setColour (C::text2); g.setFont (FontOptions (12.5f, Font::bold));
                g.drawText ("+ Add an effect", addItemRect.toNearestInt(), Justification::centred);
                y += 46;
            }
            // how to use it, and what did not fit
            g.setColour (C::text3); g.setFont (FontOptions (11.5f));
            wrapText (g, String (CharPointer_UTF8 ("Click a \xe2\x96\xbc on the vocal (a phrase start or end) and pick a recipe. "))
                         + (mode == mixed ? "The rest of the song stays automatic (dashed); Random rolls only that." : "Only the marked places get FX."),
                      { L.getX() + 4, y, L.getWidth() - 8, 34 }, FontOptions (11.5f), C::text3, 2);
            y += 40;
            for (size_t i = 0; i < markNotes.size() && y < (float) sectionBtn.getY() - 20; ++i, y += 18)
            {
                g.setColour (K::warn); g.setFont (FontOptions (11.5f));
                g.drawText (String (CharPointer_UTF8 ("\xe2\x9a\xa0 ")) + markNotes[i], (int) L.getX() + 4, (int) y, (int) L.getWidth() - 8, 16, Justification::centredLeft, true);
            }
        }

        AiLook::Look look;
        struct KnobKeys : public MouseListener
        {
            std::function<void (Slider&)> f;
            void mouseUp (const MouseEvent& e) override { if (auto* s = dynamic_cast<Slider*> (e.eventComponent); s != nullptr && e.mods.isPopupMenu() && f) f (*s); }
        } knobKeys;
        std::shared_ptr<Source> source;
        af::Settings settings;
        std::vector<af::Event> events;
        std::vector<af::Event> locked;
        int genId = 0, eventsVersion = 0;
        bool restored = false;                  // opened as it was made (until the first change)
        bool computing = false;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
        struct Work { std::mutex lock; std::atomic<int> latest { 0 }; };      // one at a time, the last request wins
        std::shared_ptr<Work> work = std::make_shared<Work>();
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
            m.addItem (String (CharPointer_UTF8 ("Save These Settings As\xe2\x80\xa6")), [this]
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
            if (source != nullptr) { settings.keyTonic = source->key.tonic; settings.keyMinor = source->key.minor; }       // (2026-12-26, main-6: a preset has no key, the song's one stays)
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
                g.drawText ("Style", r.area.getX() + 16, r.area.getY() + 4, 80, 14, Justification::centredLeft);
                {
                    Rectangle<float> tag ((float) r.area.getX() + 84, (float) r.area.getY() + 3, 22, 15);
                    g.setColour (K::accent); g.fillRoundedRectangle (tag, 5.0f);
                    g.setColour (Colours::white); g.setFont (FontOptions (9.5f, Font::bold)); g.drawText ("AI", tag, Justification::centred);
                }
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (styleNote(), r.area.getX() + 114, r.area.getY() + 3, 260, 15, Justification::centredLeft, true);
                for (int i = 0; i < numStyleChips; ++i)
                {
                    auto c = styleChip (r, i).toFloat();
                    const bool sel = settings.style == styleOrder[i];
                    if (sel) { g.setColour (K::accent); g.fillRoundedRectangle (c, 11.0f); }
                    else { g.setColour (K::chipOff); g.fillRoundedRectangle (c, 11.0f); }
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
                g.setColour ((on ? K::card : K::cardOff)); g.fillRoundedRectangle (bg, 9.0f);
                // the switch, in the FX's colour
                auto sw = Rectangle<float> (bg.getX() + 8, bg.getCentreY() - 9, 32, 18);
                g.setColour (on ? col : K::chipOff); g.fillRoundedRectangle (sw, 9.0f);
                g.setColour (Colours::white); g.fillEllipse (on ? sw.getRight() - 16 : sw.getX() + 2, sw.getY() + 2, 14, 14);
                // (2026-12-26, design-13: the second line lost its lower edge: both lines inside the 25 px card)
                g.setColour (on ? C::text : C::text2); g.setFont (FontOptions (12.5f, Font::bold));
                g.drawText (kindTitle (r.kind), (int) bg.getX() + 50, r.area.getY() + 2, 200, 14, Justification::centredLeft);
                const auto ch = af::choices ((af::Kind) r.kind, 4);
                const int textW = chipRect (r, 0, (int) ch.size()).getX() - ((int) bg.getX() + 50) - 6;
                wrapText (g, kindHelp (r.kind), Rectangle<float> (bg.getX() + 50, (float) r.area.getY() + 14, (float) textW, 13), FontOptions (10.0f), C::text3, 1);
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
            g.setColour (sel ? col : K::chipOff.withAlpha (on ? 1.0f : 0.5f)); g.fillRoundedRectangle (r.toFloat(), 11.0f);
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
            const auto c = closed ? Colour (0xff202020) : Colours::white;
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
            g.setColour (K::line); g.fillRect (area.getX() + 14, inner.getY() - 6, area.getWidth() - 28, 1);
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
                    for (int q = 1; q < bpb; ++q) { const float xq = xOf (source->tempo.toSeconds (bar * (double) bpb + q)); g.setColour (K::grid); g.fillRect (xq, (float) ruler.getBottom(), 1.0f, lanesBottom - (float) ruler.getBottom()); }
                if (bar % every) continue;
                const float x = xOf (source->tempo.toSeconds (bar * (double) bpb));
                g.setColour (K::gridBar); g.fillRect (x, (float) ruler.getBottom(), 1.0f, lanesBottom - (float) ruler.getBottom());
                g.setColour (C::text2); g.setFont (FontOptions (10.5f)); g.drawText (String (bar + 1), (int) x + 3, ruler.getY(), 40, ruler.getHeight(), Justification::centredLeft);
            }
            }
            // the vocal lane
            auto vr = Rectangle<int> (inner.getX(), inner.getY(), inner.getWidth(), vocH);
            g.setColour (Colour (0xffdddddd)); g.fillRoundedRectangle ((float) vr.getX() + 2, (float) vr.getY() + 8, 4.0f, (float) vocH - 16, 2.0f);
            g.setColour (C::text); g.setFont (FontOptions (14.0f, Font::bold));
            g.drawText ("Vox", vr.getX() + 14, vr.getY(), labelW - 16, vocH, Justification::centredLeft);
            {
                Graphics::ScopedSaveState s2 (g);
                g.reduceClipRegion (Rectangle<int> ((int) x0, vr.getY(), (int) w + 1, vocH));
                for (auto& p : source->phrases) { g.setColour (Colour (0xff2f2f2f)); g.fillRoundedRectangle (xOf (p.start), (float) vr.getY() + 6, jmax (2.0f, xOf (p.end) - xOf (p.start)), (float) vocH - 12, 8.0f); }
                float vmax = 0; for (auto v : vocPeaks) vmax = std::max (vmax, v);
                wave (g, vocPeaks, 0.0, Rectangle<float> (x0, (float) vr.getY() + 8, w, (float) vocH - 16), Colour (0xffe8e8e8), Colour (0xffc8cdff), vmax * 0.95f, x0, x0 + w);
            }
            g.setColour (K::line); g.fillRect (inner.getX(), vr.getBottom() + 2, inner.getWidth(), 1);
            placeHits.clear();
            if (mode != automatic)
            {
                Graphics::ScopedSaveState s3 (g);
                g.reduceClipRegion (Rectangle<int> ((int) x0 - 6, vr.getY(), (int) w + 12, vocH));
                for (int i = 0; i < (int) source->phrases.size(); ++i)
                    for (int end = 0; end < 2; ++end)
                    {
                        const float x = xOf (end ? source->phrases[(size_t) i].end : source->phrases[(size_t) i].start);
                        if (x < x0 - 2 || x > x0 + w + 2) continue;
                        Path tri; tri.addTriangle (x - 5.5f, (float) vr.getY() + 1, x + 5.5f, (float) vr.getY() + 1, x, (float) vr.getY() + 10);
                        g.setColour (end ? K::accent2 : Colour (0xff14b8a6)); g.fillPath (tri);
                        placeHits.push_back ({ Rectangle<float> (x - 8, (float) vr.getY(), 16, 16), i, end, 0 });
                    }
            }
            auto laneRect = [&] (int i) { return Rectangle<int> (inner.getX(), vr.getBottom() + 4 + i * laneH, inner.getWidth(), laneH); };
            for (int i = 0; i < lanes; ++i)
            {
                auto lr = laneRect (i);
                const auto c = kindColour (kinds[(size_t) i]);
                g.setColour (K::line); g.fillRect (lr.getX(), lr.getBottom() - 1, lr.getWidth(), 1);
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
                    const bool autoOne = mode == mixed && ! isHand (e);
                    g.setColour (c.withAlpha (autoOne ? 0.10f : 0.22f)); g.fillRoundedRectangle (r, 8.0f);
                    if (ei < fxPeaks.size()) wave (g, fxPeaks[ei], e.start, r.reduced (3, 4), c.brighter (0.6f).withMultipliedAlpha (autoOne ? 0.5f : 1.0f), c.withMultipliedAlpha (autoOne ? 0.5f : 1.0f), fmax * 0.9f, r.getX() + 3, r.getRight() - 3);
                    const bool lk = isLocked (e);
                    if (autoOne && ! lk)
                    {
                        Path rr; rr.addRoundedRectangle (r.reduced (0.7f), 8.0f);
                        Path out; const float d[2] = { 5.0f, 4.0f };
                        PathStrokeType (1.4f).createDashedStroke (out, rr, d, 2);
                        g.setColour (c.withAlpha (0.75f)); g.fillPath (out);
                    }
                    else { g.setColour (lk ? Colours::white : c.withAlpha (0.9f)); g.drawRoundedRectangle (r, 8.0f, lk ? 2.2f : 1.4f); }
                    if (lk) lock (g, r.getRight() - 13, r.getY() + 12, true);
                    else if ((int) ei == hover) { g.setColour (Colours::white.withAlpha (0.5f)); g.drawRoundedRectangle (r, 8.0f, 1.4f); lock (g, r.getRight() - 13, r.getY() + 12, false); }
                }
            }
            if (hover >= 0 && hover < (int) hits.size() && ! isLocked (events[(size_t) hover]))
            {
                auto r = hits[(size_t) hover];
                auto tip = Rectangle<float> (r.getRight() + 6, r.getY(), 80, 22);
                g.setColour (Colour (0xf02c2c2f)); g.fillRoundedRectangle (tip, 6.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (11.0f)); g.drawText ("click: lock", tip.toNearestInt(), Justification::centred);
            }
            // the marks (By hand / Mixed): a blue line through every lane and a flag with a lock and the recipe's name
            if (mode != automatic)
            {
                Graphics::ScopedSaveState s4 (g);
                g.reduceClipRegion (Rectangle<int> ((int) x0, ruler.getY(), (int) w + 1, (int) lanesBottom - ruler.getY()));
                for (size_t m = 0; m < marks.size(); ++m)
                {
                    const auto& mk = marks[m];
                    if (mk.phrase >= (int) source->phrases.size()) continue;
                    const auto& p = source->phrases[(size_t) mk.phrase];
                    const float x = xOf (mk.atEnd ? p.end : p.start);
                    g.setColour (K::accent); g.fillRect (x - 1.0f, (float) ruler.getBottom(), 2.0f, lanesBottom - (float) ruler.getBottom());
                    const String t = String ((int) m + 1) + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (mk.recipe.name);
                    const float tw = (float) GlyphArrangement::getStringWidthInt (FontOptions (11.0f, Font::bold), t) + 30;
                    Rectangle<float> f (x - 1, (float) ruler.getY(), tw, (float) ruler.getHeight());
                    g.setColour (K::accent); g.fillRoundedRectangle (f, 5.0f); g.fillRect (f.withWidth (6.0f));
                    g.setColour (Colours::white);
                    g.fillRoundedRectangle (f.getX() + 7, f.getCentreY() - 1, 8, 6, 1.2f);
                    Path sh; sh.addCentredArc (f.getX() + 11, f.getCentreY() - 1, 2.6f, 3.0f, 0.0f, -MathConstants<float>::halfPi, MathConstants<float>::halfPi, true);
                    g.strokePath (sh, PathStrokeType (1.3f));
                    g.setFont (FontOptions (11.0f, Font::bold));
                    g.drawText (t, f.withTrimmedLeft (20).toNearestInt(), Justification::centredLeft, true);
                }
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
            g.setColour (K::line); g.fillRect (area.getX() + 14, area.getBottom() - 70, area.getWidth() - 28, 1);
            g.setColour (C::text2); g.setFont (FontOptions (12.0f));
            g.drawText ("EQ, reverb and ducking under the voice", live.getRight() + 4, live.getY(), 260, live.getHeight(), Justification::centredLeft);
            {
                std::map<int, int> count; for (auto& e : events) ++count[(int) e.kind];
                String sum; int nEnds = 0, nUnder = 0, nDuck = 0;
                for (auto& [k, n] : count) { if (af::slotOf (k) == 0) nEnds += n; else if (af::slotOf (k) == 1) nUnder += n; else if (af::slotOf (k) >= 4) nDuck += n; }
                sum << "AI placed " << (int) events.size() << " FX on the tempo: " << nEnds << " at the phrase ends, " << nUnder << " under the voice"
                    << (nDuck > 0 ? ", " + String (nDuck) + " ducking" : String());
                if (mode != automatic)
                {
                    sum = String ((int) marks.size()) + (marks.size() == 1 ? " mark" : " marks") + " by hand, " + String ((int) handEvents.size()) + " FX";
                    if (mode == mixed) sum << "  +  " << (int) (events.size() - std::min (events.size(), handEvents.size())) << " automatic (dashed)";
                    if (! markNotes.empty()) sum << "   " << String (CharPointer_UTF8 ("\xe2\x9a\xa0 ")) << markNotes.front();
                }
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
