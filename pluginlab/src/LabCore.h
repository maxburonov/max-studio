#pragma once
// Max Plugin Lab: what to collect, the list of settings a plugin is measured at, and the test signals.
// Shared by the window (estimates) and the measuring helper process (the real run).
#include <JuceHeader.h>

namespace lab
{
using namespace juce;

inline String appVersion() { return "1.7.2"; }

//==============================================================================
// what to collect (the cards and the three selectors of the window)
struct Collect
{
    bool levels = true, sweep = true, attRel = true, harmonics = true, material = true, everyParam = true,
         presets = true, panel = true, checks = true;
    int  knobSteps = 9;          // positions of a knob across its range (5, 9 or 17)
    bool dynPairs = true;        // dynamics: attack / release / ratio / knee also measured with the threshold driven
    bool combos = true;          // (1.5) every combination of the switches, each at the default and the driven levels
    bool pValues = true, pState = true, pPanel = true, pRender = true, pFiles = true;
    int  runMode = 0;            // 0 auto (DSP-card plugins in real time), 1 always offline, 2 always real time
    int  mixMode = 0;            // 0 fully wet when the plugin has a mix control, 1 as the plugin has it
    bool learnModules = false;   // (1.7.2) with learns: after listening, each module alone ("<Module> On" switches: only that one on)
    bool learnSignals = false;   // (1.7.2) with learns: the test signals (levels, sweep ... as chosen) through the learnt chain too
    bool learns = false;         // (1.7, user 2026-11-13: Instinct) a plugin that learns from the audio: every material file in a
                                 // new instance, heard once first ("learn"), the parameters and state after that kept, then rendered
    int  whenDone = 0;           // 0 a zip for Max Studio, 1 the folder only
    double deviceRate = 48000.0; // the interface's rate (DSP-card plugins run at it)
    String materialDir;          // vocal / drums / bass / mix WAVs (the null tests)
    String onlyParams;           // (1.7.1) "Every parameter" only for these names (comma separated; empty = all) - e.g. a
                                 // plugin that sets itself: only its macro controls ("Intensity, Match Amount")
    bool onlyHas (const String& name) const
    {
        if (onlyParams.trim().isEmpty()) return true;
        for (auto& n : StringArray::fromTokens (onlyParams, ",;", "\"")) if (n.trim().equalsIgnoreCase (name.trim())) return true;
        return false;
    }

    #define MAXLAB_BOOLS X(levels) X(sweep) X(attRel) X(harmonics) X(material) X(everyParam) X(presets) X(panel) X(checks) \
                         X(dynPairs) X(combos) X(pValues) X(pState) X(pPanel) X(pRender) X(pFiles) X(learns) X(learnModules) X(learnSignals)
    std::unique_ptr<XmlElement> toXml() const
    {
        auto x = std::make_unique<XmlElement> ("collect");
        #define X(n) x->setAttribute (#n, n);
        MAXLAB_BOOLS
        #undef X
        x->setAttribute ("knobSteps", knobSteps); x->setAttribute ("runMode", runMode); x->setAttribute ("mixMode", mixMode);
        x->setAttribute ("whenDone", whenDone); x->setAttribute ("deviceRate", deviceRate); x->setAttribute ("materialDir", materialDir); x->setAttribute ("onlyParams", onlyParams);
        return x;
    }
    static Collect fromXml (const XmlElement* x)
    {
        Collect c;
        if (x == nullptr) return c;
        #define X(n) c.n = x->getBoolAttribute (#n, c.n);
        MAXLAB_BOOLS
        #undef X
        c.knobSteps = x->getIntAttribute ("knobSteps", c.knobSteps); c.runMode = x->getIntAttribute ("runMode", c.runMode);
        c.mixMode = x->getIntAttribute ("mixMode", c.mixMode); c.whenDone = x->getIntAttribute ("whenDone", c.whenDone);
        c.deviceRate = x->getDoubleAttribute ("deviceRate", c.deviceRate); c.materialDir = x->getStringAttribute ("materialDir"); c.onlyParams = x->getStringAttribute ("onlyParams");
        return c;
    }
    #undef MAXLAB_BOOLS
};

//==============================================================================
// a plugin as the helper found it (parameters, presets), kept in the window's cache
struct ParamInfo { int index = 0; String name; int steps = 0; bool automatable = true; float def = 0; String defText; };

struct PluginInfo
{
    String error;
    int latency = 0, programs = 0;
    StringArray programNames;
    int filePresets = 0;                  // (1.1) the maker's preset files on disk that are rendered too (Slate .epf ...)
    std::vector<ParamInfo> params;

    std::unique_ptr<XmlElement> toXml() const
    {
        auto x = std::make_unique<XmlElement> ("info");
        x->setAttribute ("error", error); x->setAttribute ("latency", latency); x->setAttribute ("programs", programs); x->setAttribute ("filePresets", filePresets);
        for (auto& n : programNames) x->createNewChildElement ("program")->setAttribute ("name", n);
        for (auto& p : params)
        {
            auto* e = x->createNewChildElement ("param");
            e->setAttribute ("index", p.index); e->setAttribute ("name", p.name); e->setAttribute ("steps", p.steps);
            e->setAttribute ("automatable", p.automatable); e->setAttribute ("def", p.def); e->setAttribute ("defText", p.defText);
        }
        return x;
    }
    static PluginInfo fromXml (const XmlElement* x)
    {
        PluginInfo i;
        if (x == nullptr) { i.error = "no info"; return i; }
        i.error = x->getStringAttribute ("error"); i.latency = x->getIntAttribute ("latency"); i.programs = x->getIntAttribute ("programs"); i.filePresets = x->getIntAttribute ("filePresets");
        for (auto* e : x->getChildWithTagNameIterator ("program")) i.programNames.add (e->getStringAttribute ("name"));
        for (auto* e : x->getChildWithTagNameIterator ("param"))
            i.params.push_back ({ e->getIntAttribute ("index"), e->getStringAttribute ("name"), e->getIntAttribute ("steps"),
                                  e->getBoolAttribute ("automatable", true), (float) e->getDoubleAttribute ("def"), e->getStringAttribute ("defText") });
        return i;
    }
};

// DSP-card plugins (the card's own plugins, not the native "UADx" ones) only work in real time
inline bool isDspCard (const PluginDescription& d) { return d.name.startsWith ("UAD ") && ! d.name.startsWith ("UADx"); }
inline bool runsPaced (const PluginDescription& d, const Collect& c) { return c.runMode == 2 || (c.runMode == 0 && isDspCard (d)); }

inline String safeName (const String& s) { return File::createLegalFileName (s).replaceCharacter (' ', '_').substring (0, 60); }
inline String folderSafe (const String& s) { return File::createLegalFileName (s).trim().substring (0, 80); }

// controls that are not part of the sound
inline bool notSound (const String& name)
{
    const auto n = name.toLowerCase();
    return n.contains ("bypass") || n.contains ("power") || n.startsWith ("midi") || n.contains ("program") || n.contains ("meter")
        || n.contains ("audition") || n.contains (" pan") || n.endsWith ("pan") || n.startsWith ("ui ") || n.contains ("zoom")
        || n.contains ("preset") || n.contains ("undo") || n.contains ("redo") || n.contains ("solo") || n.contains ("listen")
        || n == "on" || n == "off" || n.contains ("view") || n.contains ("window") || (n.contains ("size") && n.contains ("gui"));
}
inline bool isSwitch (const ParamInfo& p) { return p.steps >= 2 && p.steps <= 40; }

// the controls that drive a dynamics plugin into gain reduction, with the two driven positions
struct Driver { int index; float mid, hard; };
inline std::vector<Driver> drivers (const std::vector<ParamInfo>& ps)
{
    std::vector<Driver> d;
    for (auto& p : ps)
    {
        const auto n = p.name.toLowerCase();
        if (n.contains ("thresh"))                                  d.push_back ({ p.index, 0.35f, 0.1f });
        else if (n.contains ("peak red"))                           d.push_back ({ p.index, 0.55f, 0.8f });
        else if (n == "input" || n == "input gain" || n == "in")    d.push_back ({ p.index, 0.65f, 0.85f });
    }
    return d;
}
inline bool isTimingControl (const String& name)
{
    const auto n = name.toLowerCase();
    for (auto k : { "attack", "release", "ratio", "knee", "hold", "lookahead", "look ahead", "range", "recovery", "atk", "rel" })
        if (n.contains (k)) return true;
    return false;
}

//==============================================================================
// one setting the plugin is measured at
struct Setting
{
    enum Kind { kPlain, kDriven, kParam, kPreset, kAgain, kRate, kPresetFile, kModule, kCombo };
    Kind kind = kPlain;
    String label;                                  // "default", "driven hard", the parameter's name, the preset's name
    int param = -1; float value = 0;               // param: the stepped control and its 0..1 value
    std::vector<std::pair<int, float>> set;        // other controls (driven)
    int program = -1;                              // preset; a preset file: its number in the list
    String source;                                 // a preset file: where it is on disk
    MemoryBlock state;                             // a preset file: the plugin state it carries (.vstpreset, a chunk), else empty
    bool vst3Preset = false;                       // state is a .vstpreset file
    double rate = 0;                               // rate: another sample rate (0 = the lab's)
    bool panel = false;                            // a picture of the panel in this setting
    bool full = false;                             // every signal (the default, driven, switch steps); else the core set
    String folder;                                 // filled in by the helper (needs the plugin's own value texts)

    static Setting make (Kind k, const String& label, int param = -1, float value = 0.0f, bool full = false)
    {
        Setting s; s.kind = k; s.label = label; s.param = param; s.value = value; s.full = full;
        return s;
    }
};

inline std::vector<Setting> plan (const PluginInfo& info, const Collect& c, bool paced)
{
    std::vector<Setting> out;
    out.push_back (Setting::make (Setting::kPlain, "default", -1, 0.0f, true));
    out.back().panel = c.panel;
    const auto drv = drivers (info.params);
    if (! drv.empty())
    {
        auto mid = Setting::make (Setting::kDriven, "driven", -1, 0.0f, true), hard = Setting::make (Setting::kDriven, "driven hard", -1, 0.0f, true);
        for (auto& d : drv) { mid.set.push_back ({ d.index, d.mid }); hard.set.push_back ({ d.index, d.hard }); }
        out.push_back (mid); out.push_back (hard);
    }
    if (c.everyParam)
        for (auto& p : info.params)
        {
            if (! p.automatable || notSound (p.name) || ! c.onlyHas (p.name)) continue;
            const bool sw = isSwitch (p);
            const int n = sw ? p.steps : jlimit (2, 33, c.knobSteps);
            for (int k = 0; k < n; ++k)
            {
                auto s = Setting::make (Setting::kParam, p.name, p.index, (float) k / (float) (n - 1), sw);
                s.panel = c.panel && sw;
                out.push_back (s);
            }
            // a dynamics plugin's timing controls only show while it compresses: those once more with it driven
            if (c.dynPairs && ! drv.empty() && isTimingControl (p.name))
                for (int k = 0; k < n; ++k)
                {
                    auto s = Setting::make (Setting::kDriven, p.name, p.index, (float) k / (float) (n - 1));
                    for (auto& d : drv) if (d.index != p.index) s.set.push_back ({ d.index, d.mid });
                    out.push_back (s);
                }
        }
    // (1.5, user 2026-11-11 15:15) every combination of the switches (a tape machine: tape x speed x machine x bias),
    // each at the default level and with the drive control at its driven positions - one control at a time does not
    // show how they act together. At most 96 combinations (a plugin with more switches: left out, said in the report).
    if (c.everyParam && c.combos)
    {
        std::vector<const ParamInfo*> sw;
        for (auto& p : info.params) if (p.automatable && ! notSound (p.name) && isSwitch (p) && p.steps <= 8 && c.onlyHas (p.name)) sw.push_back (&p);
        int total = 1;
        for (auto* p : sw) total *= p->steps;
        if (sw.size() >= 2 && total <= 96)
        {
            std::vector<std::vector<std::pair<int, float>>> levels { {} };
            if (! drv.empty())
            {
                std::vector<std::pair<int, float>> mid, hard;
                for (auto& d : drv) { mid.push_back ({ d.index, d.mid }); hard.push_back ({ d.index, d.hard }); }
                levels.push_back (mid); levels.push_back (hard);
            }
            for (int k = 0; k < total; ++k)
                for (auto& lv : levels)
                {
                    auto s = Setting::make (Setting::kCombo, "combination");
                    int r = k;
                    for (auto* p : sw) { const int step = r % p->steps; r /= p->steps; s.set.push_back ({ p->index, (float) step / (float) (p->steps - 1) }); }
                    for (auto& v : lv) s.set.push_back (v);
                    out.push_back (s);
                }
        }
    }
    if (c.presets && c.pRender)
        for (int i = 0; i < info.programs; ++i)
        {
            auto s = Setting::make (Setting::kPreset, i < info.programNames.size() ? info.programNames[i] : String (i));
            s.program = i;
            out.push_back (s);
        }
    // (1.1) the maker's preset files (the plugin's own preset menu, e.g. Slate's .epf): each rendered like a preset;
    // filled in by the helper (it reads each file against the plugin's parameters, the ones it can't read are dropped)
    if (c.presets && c.pRender)
        for (int i = 0; i < info.filePresets; ++i)
        {
            auto s = Setting::make (Setting::kPresetFile, "preset file " + String (i + 1));
            s.program = i;
            out.push_back (s);
        }
    out.push_back (Setting::make (Setting::kAgain, "default again", -1, 0.0f, true));      // the repeat check: must come out as the first
    if (c.checks && ! paced)
        for (double r : { 44100.0, 96000.0 })
        {
            auto s = Setting::make (Setting::kRate, "default @" + String (r / 1000.0, 1) + "k");
            s.rate = r;
            out.push_back (s);
        }
    return out;
}

//==============================================================================
// the test signals: name, length, the tail recorded after it, and how to make it
struct Signal
{
    String file, what;
    double seconds = 0, tail = 0;
    bool offlineOnly = false, defaultOnly = false, rateCheck = false;
    bool fullOnly = false;                          // only in the full settings (the core set: levels, sweep, attrel, voice)
    double maxSeconds = 30.0;                       // material: at most this long
    std::function<void (AudioBuffer<float>&, double)> make;
    File source;                                   // material: a WAV from the material folder
};

namespace detail
{
    inline double amp (double db) { return std::pow (10.0, db / 20.0); }
    inline void tone (AudioBuffer<float>& b, double sr, int start, int len, double hz, double db, int chMask = 3)
    {
        const double a = amp (db);
        for (int i = 0; i < len && start + i < b.getNumSamples(); ++i)
        {
            const float v = (float) (a * std::sin (MathConstants<double>::twoPi * hz * (start + i) / sr));
            if (chMask & 1) b.addSample (0, start + i, v);
            if (chMask & 2) b.addSample (1, start + i, v);
        }
    }
    // log sweep 20 Hz .. 20 kHz, 8 s (Farina), 10 ms fades, peak at db
    inline void sweep (AudioBuffer<float>& b, double sr, double db, bool leftOnly = false)
    {
        const int n = (int) (8.0 * sr);
        b.setSize (2, n); b.clear();
        const double f1 = 20.0, f2 = 20000.0, T = 8.0, L = T / std::log (f2 / f1), a = amp (db);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            double v = a * std::sin (MathConstants<double>::twoPi * f1 * L * (std::exp (t / L) - 1.0));
            v *= jmax (0.0, jmin (1.0, jmin (t / 0.01, (T - t) / 0.01)));
            b.setSample (0, i, (float) v);
            if (! leftOnly) b.setSample (1, i, (float) v);
        }
    }
    // a static curve: hz, -48 .. 0 dBFS in 3 dB steps of 400 ms (the last 100 ms of each step is the settled level)
    inline void levels (AudioBuffer<float>& b, double sr, double hz)
    {
        const int step = (int) (0.4 * sr);
        b.setSize (2, 17 * step); b.clear();
        for (int k = 0; k < 17; ++k) tone (b, sr, k * step, step, hz, -48.0 + 3.0 * k);
    }
    // a step up and back: 1 s at low, 1 s at high, 2 s at low (1 kHz)
    inline void step (AudioBuffer<float>& b, double sr, double low, double high)
    {
        b.setSize (2, (int) (4 * sr)); b.clear();
        tone (b, sr, 0, (int) sr, 1000.0, low); tone (b, sr, (int) sr, (int) sr, 1000.0, high); tone (b, sr, (int) (2 * sr), (int) (2 * sr), 1000.0, low);
    }
    // tone bursts at -10 dBFS (5, 20, 80, 300 ms) on a -30 dBFS bed, 1.2 s apart: attack against length
    inline void bursts (AudioBuffer<float>& b, double sr)
    {
        const double lens[] = { 0.005, 0.020, 0.080, 0.300 };
        const int total = (int) ((1.0 + 4 * 1.5) * sr);
        b.setSize (2, total); b.clear();
        int pos = (int) sr;
        int cursor = 0;
        for (double L : lens)
        {
            tone (b, sr, cursor, pos - cursor, 1000.0, -30.0);
            const int n = (int) (L * sr);
            tone (b, sr, pos, n, 1000.0, -10.0);
            cursor = pos + n;
            pos += (int) (1.5 * sr);
        }
        tone (b, sr, cursor, total - cursor, 1000.0, -30.0);
    }
    // a synthesised drum loop, 120 BPM, 4 bars: kick, snare, hats (peak -6 dBFS)
    inline void drums (AudioBuffer<float>& b, double sr)
    {
        const int n = (int) (8.0 * sr), eighth = (int) (0.25 * sr);
        b.setSize (2, n); b.clear();
        Random rnd (7);
        auto kick = [&] (int at)
        {
            double ph = 0;
            for (int i = 0; i < (int) (0.45 * sr) && at + i < n; ++i)
            {
                const double t = i / sr, f = 45.0 + 75.0 * std::exp (-t / 0.04);
                ph += MathConstants<double>::twoPi * f / sr;
                const float v = (float) (std::sin (ph) * std::exp (-t / 0.18));
                b.addSample (0, at + i, v); b.addSample (1, at + i, v);
            }
        };
        auto snare = [&] (int at)
        {
            for (int i = 0; i < (int) (0.3 * sr) && at + i < n; ++i)
            {
                const double t = i / sr;
                const float v = (float) (0.55 * (rnd.nextFloat() * 2.0f - 1.0f) * std::exp (-t / 0.07)
                                         + 0.4 * std::sin (MathConstants<double>::twoPi * 185.0 * t) * std::exp (-t / 0.05));
                b.addSample (0, at + i, v); b.addSample (1, at + i, v);
            }
        };
        auto hat = [&] (int at, float g)
        {
            float prev = 0;
            for (int i = 0; i < (int) (0.05 * sr) && at + i < n; ++i)
            {
                const float w = rnd.nextFloat() * 2.0f - 1.0f, v = (w - prev) * g * (float) std::exp (-(i / sr) / 0.012);
                prev = w;
                b.addSample (0, at + i, v); b.addSample (1, at + i, v);
            }
        };
        for (int e = 0; e < 32; ++e)
        {
            const int at = e * eighth, inBar = e % 8;
            hat (at, inBar % 2 == 0 ? 0.25f : 0.15f);
            if (inBar == 0 || inBar == 4 || inBar == 5) kick (at);
            if (inBar == 2 || inBar == 6) snare (at);
        }
        const float pk = b.getMagnitude (0, n);
        if (pk > 0) b.applyGain ((float) amp (-6.0) / pk);
    }
    // steady tones for the harmonics: 100 Hz, 1 kHz, 5 kHz at -24, -12, -6, 0 dBFS, 0.75 s each
    inline void tones (AudioBuffer<float>& b, double sr)
    {
        const int seg = (int) (0.75 * sr);
        b.setSize (2, 12 * seg); b.clear();
        int k = 0;
        for (double hz : { 100.0, 1000.0, 5000.0 })
            for (double db : { -24.0, -12.0, -6.0, 0.0 })
                tone (b, sr, (k++) * seg, seg, hz, db);
    }
    // intermodulation: SMPTE (60 Hz + 7 kHz, 4:1) at -12 and -3 dBFS peak, CCIF (19 + 20 kHz) at -12 and -3, 1 s each
    inline void imd (AudioBuffer<float>& b, double sr)
    {
        const int seg = (int) sr;
        b.setSize (2, 4 * seg); b.clear();
        int k = 0;
        for (double pk : { -12.0, -3.0 })
        {
            const double a = amp (pk);
            tone (b, sr, k * seg, seg, 60.0, Decibels::gainToDecibels (a * 0.8));
            tone (b, sr, k * seg, seg, 7000.0, Decibels::gainToDecibels (a * 0.2));
            ++k;
        }
        for (double pk : { -12.0, -3.0 })
        {
            const double a = amp (pk) * 0.5;
            tone (b, sr, k * seg, seg, 19000.0, Decibels::gainToDecibels (a));
            tone (b, sr, k * seg, seg, 20000.0, Decibels::gainToDecibels (a));
            ++k;
        }
    }
}

inline Array<File> materialFiles (const String& dir)
{
    Array<File> out;
    if (dir.isEmpty() || ! File::isAbsolutePath (dir)) return out;
    for (auto& f : File (dir).findChildFiles (File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac"))
        out.add (f);
    out.sort();
    return out;
}

// the vocal of the material (written as voice.wav, the name the analysis tools know)
inline bool isVocal (const File& f) { const auto n = f.getFileNameWithoutExtension().toLowerCase(); return n.contains ("voc") || n.contains ("voice"); }

inline std::vector<Signal> signalsFor (const Collect& c, bool paced)
{
    std::vector<Signal> s;
    auto add = [&] (String file, String what, double secs, double tail, std::function<void (AudioBuffer<float>&, double)> make,
                    bool offlineOnly = false, bool defaultOnly = false, bool rateCheck = false)
    {
        if (offlineOnly && paced) return;
        Signal g; g.file = file; g.what = what; g.seconds = secs; g.tail = tail; g.make = std::move (make);
        g.offlineOnly = offlineOnly; g.defaultOnly = defaultOnly; g.rateCheck = rateCheck;
        g.fullOnly = ! (file == "levels.wav" || file == "sweep.wav" || file == "attrel.wav");
        s.push_back (std::move (g));
    };
    using namespace detail;
    if (c.sweep)
    {
        add ("ir.wav", "impulse 0.5, both sides", 0, 12, [] (auto& b, double) { b.setSize (2, 1); b.setSample (0, 0, 0.5f); b.setSample (1, 0, 0.5f); }, true);
        add ("ir_left.wav", "impulse 0.5, left only", 0, 6, [] (auto& b, double) { b.setSize (2, 1); b.clear(); b.setSample (0, 0, 0.5f); }, true);
        add ("sweep.wav", "log sweep 20 Hz-20 kHz, 8 s, -12 dBFS", 8, 8, [] (auto& b, double sr) { sweep (b, sr, -12.0); }, false, false, true);
        add ("sweep_-30.wav", "log sweep, -30 dBFS", 8, 3, [] (auto& b, double sr) { sweep (b, sr, -30.0); });
        add ("sweep_-18.wav", "log sweep, -18 dBFS", 8, 3, [] (auto& b, double sr) { sweep (b, sr, -18.0); });
        add ("sweep_-6.wav", "log sweep, -6 dBFS", 8, 3, [] (auto& b, double sr) { sweep (b, sr, -6.0); });
    }
    if (c.levels)
    {
        add ("levels.wav", "1 kHz, -48..0 dBFS in 3 dB steps of 0.4 s", 6.8, 2, [] (auto& b, double sr) { levels (b, sr, 1000.0); }, false, false, true);
        add ("levels_100hz.wav", "100 Hz, -48..0 dBFS in 3 dB steps of 0.4 s", 6.8, 2, [] (auto& b, double sr) { levels (b, sr, 100.0); });
    }
    if (c.attRel)
    {
        add ("attrel.wav", "1 kHz: 1 s at -30, +20 dB for 1 s, 2 s at -30", 4, 1, [] (auto& b, double sr) { step (b, sr, -30.0, -10.0); });
        add ("attrel_10db.wav", "1 kHz: 1 s at -30, +10 dB for 1 s, 2 s at -30", 4, 1, [] (auto& b, double sr) { step (b, sr, -30.0, -20.0); });
        add ("bursts.wav", "1 kHz bursts at -10 (5, 20, 80, 300 ms) on -30, 1.5 s apart", 7, 1, [] (auto& b, double sr) { bursts (b, sr); });
        add ("drums.wav", "synthesised drum loop, 120 BPM, peak -6 dBFS", 8, 2, [] (auto& b, double sr) { drums (b, sr); });
        add ("burst.wav", "white noise burst 0.3 s, +-0.25", 0.3, 8, [] (auto& b, double sr)
        {
            Random rnd (1); b.setSize (2, (int) (0.3 * sr));
            for (int i = 0; i < b.getNumSamples(); ++i) { const float v = (rnd.nextFloat() - 0.5f) * 0.5f; b.setSample (0, i, v); b.setSample (1, i, v); }
        }, true);
    }
    if (c.harmonics)
    {
        add ("tones.wav", "100 Hz, 1 kHz, 5 kHz at -24, -12, -6, 0 dBFS, 0.75 s each", 9, 1, [] (auto& b, double sr) { tones (b, sr); });
        add ("imd.wav", "SMPTE 60 Hz + 7 kHz 4:1 and CCIF 19 + 20 kHz, at -12 and -3 dBFS peak, 1 s each", 4, 1, [] (auto& b, double sr) { imd (b, sr); });
        add ("silence.wav", "3 s of silence (noise floor, hum)", 3, 0, [] (auto& b, double sr) { b.setSize (2, (int) (3 * sr)); b.clear(); });
    }
    if (c.checks && c.sweep)
        add ("sweep_left.wav", "log sweep -12 dBFS, left input only (mono / stereo behaviour)", 8, 3,
             [] (auto& b, double sr) { sweep (b, sr, -12.0, true); }, false, true);
    if (c.material)
    {
        // the vocal (or the first file): 15 s in every setting (voice.wav, the name the analysis tools know); every file
        // at up to 30 s in the full settings (m_<name>.wav)
        auto files = materialFiles (c.materialDir);
        int voiceIndex = -1;
        for (int i = 0; i < files.size() && voiceIndex < 0; ++i) if (isVocal (files[i])) voiceIndex = i;
        if (voiceIndex < 0 && ! files.isEmpty()) voiceIndex = 0;
        for (int i = 0; i < files.size(); ++i)
        {
            const auto& f = files.getReference (i);
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
            if (rd == nullptr || rd->sampleRate <= 0) continue;
            const double len = (double) rd->lengthInSamples / rd->sampleRate;
            if (i == voiceIndex)
            {
                Signal g; g.file = "voice.wav"; g.what = "material: " + f.getFileName() + " (first 15 s)";
                g.seconds = jmin (15.0, len); g.maxSeconds = 15.0; g.tail = 3; g.source = f; g.rateCheck = true;
                s.push_back (std::move (g));
            }
            Signal g; g.file = "m_" + safeName (f.getFileNameWithoutExtension()) + ".wav";
            g.what = "material: " + f.getFileName() + " (first 30 s)";
            g.seconds = jmin (30.0, len); g.tail = 3; g.source = f; g.fullOnly = true;
            s.push_back (std::move (g));
        }
    }
    return s;
}

// a material file read at the lab rate (linear resampling when it differs), at most 30 s, stereo
inline AudioBuffer<float> readMaterial (const File& f, double sr, double maxSeconds = 30.0)
{
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
    AudioBuffer<float> out;
    if (rd == nullptr) return out;
    const int len = (int) jmin ((int64) (rd->sampleRate * maxSeconds), rd->lengthInSamples);
    AudioBuffer<float> v (2, len);
    rd->read (&v, 0, len, 0, true, true);
    if (std::abs (rd->sampleRate - sr) < 1.0) return v;
    const double k = rd->sampleRate / sr;
    out.setSize (2, (int) (len / k));
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            const double x = i * k; const int i0 = (int) x; const float fr = (float) (x - i0);
            const float a = v.getSample (c, jmin (i0, len - 1)), b = v.getSample (c, jmin (i0 + 1, len - 1));
            out.setSample (c, i, a + (b - a) * fr);
        }
    return out;
}

// whether a signal is run in a setting
inline bool wanted (const Signal& g, const Setting& s)
{
    if (g.defaultOnly && s.kind != Setting::kPlain) return false;
    if (s.kind == Setting::kRate) return g.rateCheck;
    if (g.fullOnly && ! s.full) return false;
    return true;
}

// seconds of audio one setting takes (signals + tails + 1 s settling before each)
// (1.7.2) a plugin's module switches: "<Module> On" with a one-word module name ("EQ On", "Compress On", "De-ess On")
inline bool isModuleSwitch (const ParamInfo& p)
{
    if (! isSwitch (p) || p.steps != 2 || ! p.name.endsWithIgnoreCase (" On")) return false;
    const auto m = p.name.dropLastCharacters (3).trim();
    return m.isNotEmpty() && ! m.containsChar (' ');
}

// (1.7) the extra listening pass of a learning plugin: the material files once more per setting
inline double learnSecondsFor (const std::vector<Signal>& sig, const Setting& s)
{
    double t = 0;
    for (auto& g : sig) if (g.source != File() && wanted (g, s)) t += g.seconds + g.tail + 2.0;
    return t;
}

// (1.7.2) everything a learning plugin adds per setting: the listening pass, each module alone, the signals through it
inline double learnExtraFor (const std::vector<Signal>& sig, const Setting& s, const Collect& c, const PluginInfo& info)
{
    if (! c.learns) return 0.0;
    int mods = 0; for (auto& p : info.params) if (isModuleSwitch (p)) ++mods;
    double mat = 0, other = 0; int files = 0;
    for (auto& g : sig)
    {
        if (! wanted (g, s)) continue;
        if (g.source != File()) { mat += g.seconds + g.tail + 2.0; ++files; } else other += g.seconds + g.tail + 1.0;
    }
    return mat + (c.learnModules && mods > 0 ? mat * (mods + 1) : 0.0) + (c.learnSignals ? other * files : 0.0);
}

inline double secondsFor (const std::vector<Signal>& sig, const Setting& s)
{
    double t = 0;
    for (auto& g : sig)
    {
        if (! wanted (g, s)) continue;
        t += g.seconds + g.tail + 1.0;
    }
    return t;
}

inline String durationText (double secs)
{
    if (secs < 90) return String (jmax (1, (int) std::round (secs))) + " s";
    const int m = (int) std::round (secs / 60.0);
    if (m < 60) return String (m) + " min";
    return String (m / 60) + " h " + String (m % 60) + " min";
}
}
