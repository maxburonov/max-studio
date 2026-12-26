#include "maxdsp/RackModule.h"
#include "maxdsp/Finite.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace maxdsp
{
    namespace
    {
        struct RackDefault { const char* module; const char* control; const char* text; };
#include "RackDefaultsData.inc"
        struct RackControlSpec { const char* module; const char* control; int isSwitch; double lo, hi, def; const char* words; const char* defWord; };
#include "RackControlsData.inc"
#include "RackShapeData.inc"

        // a Lab value as the settings' folder names write it: spaces -> _, ':' dropped ("6:1" -> "61", "Brit 4k E" -> "Brit_4k_E")
        std::string norm (std::string s)
        {
            std::string o;
            for (char c : s) { if (c == ':') continue; o += c == ' ' ? '_' : c; }
            return o;
        }
        bool numeric (const std::string& s) { char* e = nullptr; std::strtod (s.c_str(), &e); return e != s.c_str(); }
        const char* defaultText (const std::string& module, const std::string& control)
        {
            for (auto& d : rackDefaults) if (module == d.module && control == d.control) return d.text;
            return nullptr;
        }
        bool exactControl (const std::string& c)
        {
            return c == "Output" || c == "Output_Gain" || c == "Mix" || c == "Trim" || c == "PhaseReverse";
        }
        // settings "<control>_-_<value>" of a table, as (control, value text, index)
        template <typename T, typename F>
        void eachSetting (const T* list, int n, F f)
        {
            for (int i = 0; i < n; ++i)
            {
                const std::string s = list[i].setting; const auto p = s.find ("_-_");
                if (p != std::string::npos) f (s.substr (0, p), s.substr (p + 3), i);
            }
        }
    }

    bool RackModule::controls (const std::string& c) const
    {
        if (cData == nullptr) return false;
        const std::string pre = c + "_-_";
        for (int i = 0; i < cData->numSettings; ++i) if (std::strncmp (cData->settings[i].setting, pre.c_str(), pre.size()) == 0) return true;
        return false;
    }

    std::vector<RackModule::Control> RackModule::controlsOf (const std::string& n)
    {
        std::vector<Control> v;
        auto all = [] (auto&& f) { for (auto& c : rackControls) f (c); for (auto& c : rackShapeControls) f (c); };
        all ([&] (const RackControlSpec& c)
        {
            if (n == c.module)
            {
                Control x; x.name = c.control; x.isSwitch = c.isSwitch != 0; x.lo = c.lo; x.hi = c.hi; x.def = c.def; x.defWord = c.defWord;
                std::string w = c.words; size_t p = 0;
                while (! w.empty() && p <= w.size()) { const size_t q = w.find ('|', p); x.words.push_back (w.substr (p, q == std::string::npos ? std::string::npos : q - p)); if (q == std::string::npos) break; p = q + 1; }
                v.push_back (x);
            }
        });
        return v;
    }

    // (306) a band's frequency / Q knob: the band's fitted centre (or Q) at the knob, log-interpolated between the steps
    static double shapeAt (const RackEqShapeData& d, double k)
    {
        if (k <= d.knob[0]) return d.val[0];
        if (k >= d.knob[d.n - 1]) return d.val[d.n - 1];
        int i = 1; while (d.knob[i] < k) ++i;
        const double t = (std::log (k) - std::log (d.knob[i - 1])) / (std::log (d.knob[i]) - std::log (d.knob[i - 1]));
        return std::exp (std::log (d.val[i - 1]) + t * (std::log (d.val[i]) - std::log (d.val[i - 1])));
    }
    namespace rackeq
    {
        int numShapes() { return (int) (sizeof (rackEqShapes) / sizeof (rackEqShapes[0])); }
        const RackEqShapeData& shape (int i) { return rackEqShapes[i]; }
    }

    std::string RackModule::key (std::string s) { for (auto& c : s) if (c == ' ') c = '_'; return s; }

    std::vector<std::string> RackModule::names()
    {
        std::vector<std::string> v;
        for (int i = 0; i < rackeq::numModules(); ++i)
        {
            std::string n = rackeq::module (i).name;
            if (n == "CS-Lift_High") n = "CS-Lift"; else if (n == "CS-Lift_Low") continue;
            v.push_back (n);
        }
        for (int i = 0; i < rackcurve::numModules(); ++i) if (std::string (rackcurve::module (i).name) != "Revival_Thickness" && std::string (rackcurve::module (i).name).find ("_F_") == std::string::npos) v.push_back (rackcurve::module (i).name);
        for (int i = 0; i < rackdyn::numModules(); ++i) v.push_back (rackdyn::module (i).name);
        v.push_back ("Trimmer");
        return v;
    }

    RackModule::Engine RackModule::engineOf (const std::string& n)
    {
        if (n == "Trimmer") return Engine::trim;
        if (n == "CS-Lift" || rackeq::find (n.c_str()) != nullptr) return Engine::eq;
        if (rackcurve::find (n.c_str()) != nullptr) return Engine::curve;
        if (rackdyn::find (n.c_str()) != nullptr) return Engine::dyn;
        return Engine::none;
    }

    bool RackModule::create (const std::string& n, double sampleRate, int soundVersion)
    {
        sound = soundVersion; firLate = 0; want = Settings(); taken = Settings(); bandNow = {}; first = true; isPosted = false; stale = held = false; tables.clear(); spectra.clear();
        for (auto& e : extra) e.state = 0;
        modName = n; sr = sampleRate > 0 ? sampleRate : 48000.0; eng = engineOf (n);
        knobs.clear(); choices.clear(); bands.clear(); chains.clear(); subs.clear(); hasBase = false; defaultsOf.clear();
        eqData = nullptr; cData = nullptr; dData = nullptr; outGain = mix = 1.0; cut.reset(); cutWanted.reset(); sectionsOff.clear();
        curA = curB = wantA = wantB = oldA = oldB = nextA = nextB = -1; behind = fadeLeft = 0;
        // the module's defaults (numbers as knobs, words as choices)
        for (auto& d : rackDefaults)
            if (n == d.module)
            {
                const std::string t = norm (d.text);
                if (numeric (t)) knobs[d.control] = std::atof (t.c_str()); else choices[d.control] = t;
            }
        switch (eng)
        {
            case Engine::eq:
            {
                std::vector<const RackEqModuleData*> parts;
                if (n == "CS-Lift") parts = { rackeq::find ("CS-Lift_High"), rackeq::find ("CS-Lift_Low") };
                else parts = { rackeq::find (n.c_str()) };
                for (auto* m : parts)
                {
                    if (m == nullptr) continue;
                    if (m->numPar > 0 && ! hasBase) { base.set (m->g0, std::vector<Sos> (m->par, m->par + m->numPar), sr); hasBase = true; eqData = m; }
                    std::vector<std::string> ctl;
                    eachSetting (m->bands, m->numBands, [&] (const std::string& c, const std::string&, int) { if (std::find (ctl.begin(), ctl.end(), c) == ctl.end()) ctl.push_back (c); });
                    for (auto& c : ctl)
                    {
                        if (exactControl (c)) continue;   // FG-A's Output Gain: exact here
                        auto b = std::make_unique<RackEqBand>();
                        const double at = knobs.count (c) ? knobs[c] : 0.0;
                        if (bands.size() < want.band.size() && b->set (*m, c.c_str(), at, sr)) { want.band[bands.size()].value = at; bands.emplace_back (c, std::move (b)); }
                    }
                }
                for (int i = 0; i < rackeq::numShapes(); ++i) if (n == rackeq::shape (i).module) bandShape[rackeq::shape (i).band] = { 1.0, 1.0 };
                auto addSub = [&] (const std::string& sub, const std::string& defModule)
                {
                    auto e = std::make_unique<RackModule>(); e->modName = sub; e->defaultsOf = defModule; e->eng = Engine::curve; e->sr = sr;
                    e->sound = sound;
                    e->cData = rackcurve::find (sub.c_str()); if (e->cData == nullptr || subs.size() >= want.part.size()) return;
                    e->knobs = knobs; e->choices = choices; subs.push_back (std::move (e));
                };
                if (n == "Revival") addSub ("Revival_Thickness", "Revival");
                for (int i = 0; i < rackcurve::numModules(); ++i)
                {
                    const std::string cm = rackcurve::module (i).name, pre = n + "_F_";
                    if (cm.rfind (pre, 0) == 0) addSub (cm, n);   // a measured filter (FG-S HPF, FG-N High-Pass, CS-EQ HP / LP)
                }
                break;
            }
            case Engine::curve: cData = rackcurve::find (n.c_str()); break;
            case Engine::dyn: dData = rackdyn::find (n.c_str()); break;
            default: break;
        }
        auto setupCurve = [&] (RackModule& r)
        {
            if (r.cData == nullptr) return;
            r.chains.resize ((size_t) r.cData->numSettings);
            for (int i = 0; i < r.cData->numSettings; ++i) { r.chains[(size_t) i].setting = i; r.chains[(size_t) i].c.prepare (r.cData->settings[i], r.sr, 128, r.sound >= 1); }
            r.firLate = r.cData->numSettings > 0 ? rackcurve::firDelay (r.cData->settings[0], r.sr, r.sound >= 1) : 0;
            const int H = 4096 + 512;
            for (auto& h : r.hist) h.assign ((size_t) H, 0.0f);
            for (auto& d : r.dryLine) d.assign ((size_t) 4096, 0.0f);
            r.fadeLen = (int) (0.025 * r.sr);
        };
        setupCurve (*this); for (auto& e : subs) setupCurve (*e);
        if (eng == Engine::none) return false;
        { const auto k0 = knobs; const auto c0 = choices;
          for (auto& [c, v] : k0) knob (c, v);
          for (auto& [c, v] : c0) choice (c, v); }
        for (auto& e : subs) e->pickCurve();
        if (auto* cd = rackcut::find (n)) for (auto* c : { &cut, &cutWanted }) { *c = std::make_unique<RackCut>(); (*c)->prepare (*cd, sr); }
        variants.prepare (n, sr); variantsWanted.prepare (n, sr);
        for (auto& [c, v] : knobs) variantsWanted.setKnob (c, v);
        for (auto& [c, w] : choices) variantsWanted.setChoice (c, w);
        for (auto& [c, w] : std::map<std::string, std::string> (choices)) if (c.size() > 3 && c.compare (c.size() - 3, 3, "_On") == 0) choice (c, w);
        updateBandOn();
        stale = true; publish();
        reset();
        return true;
    }

    void RackModule::setKnob (const std::string& control, double value) { knob (key (control), value); publish(); }
    void RackModule::setChoice (const std::string& control, const std::string& word) { choice (key (control), word); publish(); }

    // (2026-12-26, plugins-25) the controls' side: what they ask for now, into the mailbox (a set not taken yet is replaced)
    void RackModule::publish()
    {
        if (held) return;
        if (std::exchange (stale, false)) { if (eng == Engine::curve) pickCurve(); if (eng == Engine::dyn) updateDyn(); }
        if (cutWanted != nullptr) want.cut = cutWanted->targets();
        const auto& v = variantsWanted.wanted(); want.numVar = std::min ((int) v.size(), RackVariants::maxSections);
        std::copy (v.begin(), v.begin() + want.numVar, want.var.begin());
        for (size_t i = 0; i < subs.size(); ++i) { const auto& s = subs[i]->want; want.part[i] = { s.drive, s.w, s.a, s.b }; }
        while (mailbox.test_and_set (std::memory_order_acquire)) {}
        if (isPosted && posted.a != want.a) setExtra (posted.a, 0);
        posted = want; isPosted = true;
        mailbox.clear (std::memory_order_release);
    }

    // the audio side: the newest set, if there is one (never waits)
    void RackModule::take()
    {
        if (mailbox.test_and_set (std::memory_order_acquire)) return;
        const bool any = std::exchange (isPosted, false); if (any) taken = posted;
        mailbox.clear (std::memory_order_release);
        if (any) apply (taken);
    }

    void RackModule::apply (const Settings& s)
    {
        outGain = s.outGain * s.polarity; mix = s.mix;
        if (eng == Engine::eq)
            for (size_t k = 0; k < bands.size() && k < s.band.size(); ++k)
            {
                auto& now = bandNow[k]; const auto& b = s.band[k];
                if (b.value != now.value || first) bands[k].second->setValue (b.value);
                if (b.freq != now.freq || b.q != now.q) bands[k].second->setShape (b.freq, b.q);
                now = b;
            }
        first = false;
        if (cut != nullptr) cut->take (s.cut);
        if (! variants.empty()) variants.take (s.var.data(), s.numVar);
        if (eng == Engine::dyn && dData != nullptr) { if (dData->isGate) gate.set (s.gate); else comp.set (s.comp); }
        auto curve = [] (RackModule& m, double d, int a, int b, double w)
        {
            if (m.cData == nullptr || a < 0) return;
            m.setExtra (a, 2);
            m.drive = d; m.wantA = a; m.wantB = b; m.wantW = w;
            if (m.curA < 0) { m.curA = a; m.curB = b; m.curW = w; }        // (not heard yet)
            else if (a == m.curA && b == m.curB) m.curW = w;
            m.freeExtras();
        };
        curve (*this, s.drive, s.a, s.b, s.w);
        for (size_t i = 0; i < subs.size(); ++i) curve (*subs[i], s.part[i].drive, s.part[i].a, s.part[i].b, s.part[i].w);
    }

    // the audio side gives back the made chains it does not hear any more
    void RackModule::freeExtras()
    {
        for (int i = 0; i < (int) extra.size(); ++i)
        {
            const int n = (int) chains.size() + i;
            const bool used = n == wantA || n == curA || (fadeLeft > 0 && n == oldA) || (behind > 0 && n == nextA);
            if (! used && extra[(size_t) i].state.load (std::memory_order_acquire) == 2) extra[(size_t) i].state.store (0, std::memory_order_release);
        }
    }

    void RackModule::knob (const std::string& c, double value)
    {
        knobs[c] = value; choices.erase (c); stale |= eng != Engine::curve || ! exactControl (c);
        if (cutWanted != nullptr && cutWanted->setKnob (c, value)) return;
        variantsWanted.setKnob (c, value);
        for (auto& e : subs) if (e->controls (c)) { e->knob (c, value); e->pickCurve(); return; }
        if (c == "Output" || c == "Output_Gain" || c == "Trim") { if (eng != Engine::dyn) want.outGain = std::pow (10.0, value / 20.0); }
        if (c == "Mix" && (eng != Engine::dyn || sound >= 2)) want.mix = std::clamp (value / 100.0, 0.0, 1.0);
        if (eng == Engine::eq) for (size_t k = 0; k < bands.size(); ++k) if (bands[k].first == c) want.band[k].value = value;
        if (eng == Engine::eq)
            for (int i = 0; i < rackeq::numShapes(); ++i)
            {
                const auto& d = rackeq::shape (i);
                if (modName != d.module || c != d.control) continue;
                const double k = (! d.isQ && value < 20.0) ? value * 1000.0 : value;   // the Lab's "1.50" is kHz
                const double r = shapeAt (d, k) / shapeAt (d, d.def);
                auto it = bandShape.find (d.band); if (it == bandShape.end()) continue;
                (d.isQ ? it->second.second : it->second.first) = r;
                for (size_t b = 0; b < bands.size(); ++b) if (bands[b].first == d.band) { want.band[b].freq = it->second.first; want.band[b].q = it->second.second; }
            }
    }

    void RackModule::choice (const std::string& c, const std::string& word)
    {
        choices[c] = norm (word); knobs.erase (c); stale = true;
        if (c == "PhaseReverse" || (c == "Phase_Reverse" && sound >= 1 && eng == Engine::curve)) want.polarity = choices[c] == "On" ? -1.0 : 1.0;   // exact
        if (cutWanted != nullptr && cutWanted->setChoice (c, choices[c])) return;
        if (variantsWanted.setChoice (c, choices[c])) return;
        // (306) a section's own on / off key ("Air_On", "HF_On", "High_Lift_On"): off = its bands pass flat
        if (c.size() > 3 && c.compare (c.size() - 3, 3, "_On") == 0)
        {
            const std::string sec = c.substr (0, c.size() - 3);
            sectionsOff.erase (std::remove (sectionsOff.begin(), sectionsOff.end(), sec), sectionsOff.end());
            if (choices[c] == "Off") sectionsOff.push_back (sec);
            variantsWanted.setSectionOff (sec, choices[c] == "Off");
            updateBandOn();
        }
        for (auto& e : subs) if (e->controls (c)) { e->choice (c, word); e->pickCurve(); return; }
    }

    // (306) the mic modules: a changed mic with Intensity moved too - the mic's own measured curve, driven harder by the
    // Intensity's input gain (fitted on B-47 / FG-47's Intensity steps: the default curve's harmonics at k x input,
    // tools/vmrfit/fit/mic_intensity_drive.json; harmonics within 2 .. 5 dB, an approximation of the joint setting)
    static double micDrive (const std::string& mod, double intensity)
    {
        struct T { const char* m; double x[9]; double k[9]; };
        static const T t[] {
            { "Blackbird_Studio", { 100, 106, 113, 119, 125, 131, 138, 144, 150 }, { 1, 0.974278, 1.11566, 1.13324, 1.1511, 1.18149, 1.22538, 1.27091, 1.30447 } },
            { "Classic_Tubes", { 100, 106, 113, 119, 125, 131, 138, 144, 150 }, { 1, 1.11566, 1.12735, 1.14511, 1.16316, 1.1511, 1.2001, 1.21901, 1.23179 } },
        };
        for (auto& e : t)
            if (mod == e.m)
            {
                if (intensity <= e.x[0]) return e.k[0];
                for (int i = 1; i < 9; ++i) if (intensity <= e.x[i]) return e.k[i - 1] + (e.k[i] - e.k[i - 1]) * (intensity - e.x[i - 1]) / (e.x[i] - e.x[i - 1]);
                return e.k[8];
            }
        return 1.0;
    }

    void RackModule::pickCurve()
    {
        if (cData == nullptr) return;
        // the control moved farthest from its default (numbers: share of its measured range; words: 1 when changed)
        std::string bestC; double bestD = -1; std::vector<std::string> moved;
        Steps per;
        eachSetting (cData->settings, cData->numSettings, [&] (const std::string& c, const std::string& v, int i) { per[c].push_back ({ v, i }); });
        for (auto& [c, list] : per)
        {
            if (exactControl (c) || (sound >= 1 && c == "Phase_Reverse")) continue;
            const char* dt = defaultText (defaultsOf.empty() ? modName : defaultsOf, c);
            double d = 0;
            if (choices.count (c)) d = dt != nullptr && norm (dt) != choices[c] ? 1.0 : 0.0;
            else if (knobs.count (c) && dt != nullptr && numeric (norm (dt)))
            {
                double lo = 1e9, hi = -1e9; for (auto& [v, i] : list) { const double x = std::atof (v.c_str()); lo = std::min (lo, x); hi = std::max (hi, x); }
                d = hi > lo ? std::abs (knobs[c] - std::atof (norm (dt).c_str())) / (hi - lo) : 0.0;
            }
            if (d > bestD || bestC.empty()) { bestD = d; bestC = c; }
            if (d > 1e-9) moved.push_back (c);
        }
        const auto p = pairOf (per, bestC, false);
        // the Lab measured every other mic with Intensity at 138 (its companion; independent test 2026-11-12): that mic's curve
        // already carries 138, so the knob drives by k(Intensity) / k(138)
        // (their Intensity stays that fitted drive: on another mic nothing more of it was measured)
        const bool mics = bestC == "Microphone" && knobs.count ("Intensity") > 0;
        want.drive = mics ? micDrive (modName, knobs["Intensity"]) / micDrive (modName, 138.0) : 1.0;
        want.a = p.a; want.b = p.b; want.w = p.w;
        if (sound >= 1 && moved.size() > 1 && ! mics)
        {
            // what is multiplied into: the input gain when it is moved (the others are then driven by it), else the farthest
            const std::string base = std::find (moved.begin(), moved.end(), "Input") != moved.end() ? "Input" : bestC;
            moved.erase (std::remove (moved.begin(), moved.end(), base), moved.end());
            if (const int made = combine (per, base, moved); made >= 0) { want.a = made; want.b = -1; want.w = 0; }
        }
    }

    // a control's two measured settings around its value (or around its default)
    RackModule::Pair RackModule::pairOf (Steps& per, const std::string& c, bool atDefault)
    {
        Pair r; auto& list = per[c];
        const char* dt = defaultText (defaultsOf.empty() ? modName : defaultsOf, c);
        if (choices.count (c))
        {
            const std::string word = atDefault && dt != nullptr ? norm (dt) : choices[c];
            for (auto& [v, i] : list) if (v == word) r.a = i;
        }
        else
        {
            std::vector<std::pair<double, int>> pts; for (auto& [v, i] : list) pts.push_back ({ std::atof (v.c_str()), i });
            std::sort (pts.begin(), pts.end());
            const double x = atDefault && dt != nullptr ? std::atof (norm (dt).c_str()) : knobs.count (c) ? knobs[c] : (pts.empty() ? 0 : pts.front().first);
            if (! pts.empty())
            {
                if (x <= pts.front().first) r.a = pts.front().second;
                else if (x >= pts.back().first) r.a = pts.back().second;
                else for (size_t k = 1; k < pts.size(); ++k) if (pts[k].first >= x) { r.a = pts[k - 1].second; r.b = pts[k].second; r.w = (x - pts[k - 1].first) / (pts[k].first - pts[k - 1].first); break; }
            }
        }
        if (r.a < 0) r.a = 0;
        return r;
    }

    // a setting's curve as a table; its even harmonics' sign is not in the measurement (the fits have both), so all get the same
    const std::vector<float>& RackModule::tableOf (int setting)
    {
        auto& t = tables[setting];
        if (t.empty())
        {
            const auto& s = cData->settings[setting]; const double sgn = s.curve[0] < 0 ? -1.0 : 1.0;
            t.resize ((size_t) rackcurve::tableSize + 1);
            for (int i = 0; i <= rackcurve::tableSize; ++i) t[(size_t) i] = (float) (sgn * rackcurve::curve (s.curve, sgn * rackcurve::tableX (i)));
        }
        return t;
    }
    const std::vector<std::complex<float>>& RackModule::spectrumOf (int setting)
    {
        auto& s = spectra[setting];
        if (s.empty())
        {
            const auto h = rackcurve::firAt (cData->settings[setting], sr, true); kernelLen = (int) h.size();
            int n = 1; while (n < 2 * kernelLen) n <<= 1;
            if (fft.n != n) fft.init (n);
            s.assign ((size_t) n, {}); std::copy (h.begin(), h.end(), s.begin()); fft.run (s.data(), false);
        }
        return s;
    }

    // (2026-12-26, plugins-6) one chain for several moved controls: the base's curve and FIR times every other control's
    // measured ratio to its default. Filters (High Pass, Proximity) have no part in the curve. -1: no free chain.
    int RackModule::combine (Steps& per, const std::string& base, const std::vector<std::string>& others)
    {
        Extra* to = nullptr; int n = (int) chains.size();
        for (auto& e : extra) { if (e.state.load (std::memory_order_acquire) == 0) { to = &e; break; } ++n; }
        if (to == nullptr) return -1;
        using C = std::complex<float>;
        const auto b = pairOf (per, base, false);
        const auto& Ha = spectrumOf (b.a); std::vector<C> H (Ha.begin(), Ha.end()); const int N = (int) H.size();
        if (b.b >= 0) { const auto& Hb = spectrumOf (b.b); for (int k = 0; k < N; ++k) H[(size_t) k] = (float) (1 - b.w) * H[(size_t) k] + (float) b.w * Hb[(size_t) k]; }
        std::vector<float> f (tableOf (b.a));
        if (b.b >= 0) { const auto& tb = tableOf (b.b); for (size_t i = 0; i < f.size(); ++i) f[i] = (float) ((1 - b.w) * f[i] + b.w * tb[i]); }
        const double g = base == "Input" && knobs.count (base) ? std::pow (10.0, knobs[base] / 20.0) : 1.0;
        for (auto& c : others)
        {
            const auto now = pairOf (per, c, false), def = pairOf (per, c, true);
            auto spec = [&] (const Pair& p, int k) { const C x = spectrumOf (p.a)[(size_t) k]; return p.b < 0 ? x : (float) (1 - p.w) * x + (float) p.w * spectrumOf (p.b)[(size_t) k]; };
            for (auto* p : { &now, &def }) for (int i : { p->a, p->b }) if (i >= 0) spectrumOf (i);
            float top = 0; std::vector<C> D ((size_t) N); for (int k = 0; k < N; ++k) { D[(size_t) k] = spec (def, k); top = std::max (top, std::norm (D[(size_t) k])); }
            for (int k = 0; k < N; ++k) { const C d = D[(size_t) k]; H[(size_t) k] *= spec (now, k) * std::conj (d) / (std::norm (d) + 1e-9f * top); }
            if (c == "High_Pass_Filter" || c == "Proximity") continue;
            const std::vector<float>* t[4] = { &tableOf (now.a), now.b >= 0 ? &tableOf (now.b) : nullptr, &tableOf (def.a), def.b >= 0 ? &tableOf (def.b) : nullptr };
            auto val = [] (const std::vector<float>* p, const std::vector<float>* q, double w, double x) { const double v = rackcurve::look (*p, x); return q == nullptr ? v : (1 - w) * v + w * rackcurve::look (*q, x); };
            for (int i = 0; i <= rackcurve::tableSize; ++i)
            {
                const double x = std::clamp (rackcurve::tableX (i) * g, -8.0, 8.0), d = val (t[2], t[3], def.w, x);
                if (std::abs (d) > 1e-6) f[(size_t) i] *= (float) std::clamp (val (t[0], t[1], now.w, x) / d, 0.0, 8.0);
            }
        }
        fft.run (H.data(), true);
        std::vector<float> h ((size_t) kernelLen); for (int i = 0; i < kernelLen; ++i) h[(size_t) i] = H[(size_t) i].real();
        to->c.prepare (std::move (f), h); to->state.store (1, std::memory_order_release);
        return n;
    }

    // a new pair: its chains are first given the last input, then the old blend fades out while they fade in.
    // (2026-12-24) a few samples of that input at a time: all 4608 at once took up to 3.5 ms inside one audio block
    // (measured on the server), more than a small buffer has. A pick made meanwhile is taken after this one.
    void RackModule::followWanted()
    {
        const int H = (int) hist[0].size();
        if (behind <= 0)
        {
            if (fadeLeft > 0 || wantA < 0 || (wantA == curA && wantB == curB)) return;
            nextA = wantA; nextB = wantB; nextW = wantW; behind = H - 8;
            for (int k : { nextA, nextB }) if (k >= 0 && k != curA && k != curB) chainAt (k).reset();
        }
        else ++behind;                                                   // this sample came in
        for (int s = 0; s < 4 && behind > 0; ++s, --behind)
        {
            const size_t at = (size_t) ((histPos - behind + 1 + 2 * H) % H);
            for (int k : { nextA, nextB })
                if (k >= 0 && k != curA && k != curB) for (int ch = 0; ch < 2; ++ch) chainAt (k).process (hist[ch][at], ch);
        }
        if (behind > 0) return;
        oldA = curA; oldB = curB; oldW = sound >= 4 && wS >= 0 ? wS : curW; wS = -1;
        curA = nextA; curB = nextB; curW = nextA == wantA && nextB == wantB ? wantW : nextW; fadeLeft = fadeLen;
        behind = 0; justTaken = true;
        freeExtras();
    }

    void RackModule::updateDyn()
    {
        if (dData == nullptr) return;
        std::vector<std::pair<std::string, double>> kv;
        for (auto& [c, v] : knobs) if (sound < 2 || c != "Mix") kv.push_back ({ c, v });   // (2026-12-26, dsp-21) from sound 2 Mix is a real dry / wet blend, see process()
        if (sound >= 3)
        {
            // (2026-12-26, c8-1) only what stands away from its default
            std::vector<rackdyn::Knob> k; std::vector<std::string> words;
            for (auto& [c, v] : kv) if (const char* t = defaultText (modName, c)) k.push_back ({ c, v, std::atof (norm (t).c_str()) });
            for (auto& [c, word] : choices) if (const char* t = defaultText (modName, c); t == nullptr || norm (t) != word) words.push_back (c + "_-_" + word);
            const auto r = rackdyn::moved (*dData, k, words);
            if (dData->isGate) want.gate = rackdyn::gateParams (r.v); else { want.comp = rackdyn::compParams (r.v); want.comp.rmsShare = r.rmsShare; }
            return;
        }
        auto p = rackdyn::params (*dData, kv);
        // switches: the measured setting with that word adds its difference from the default
        for (auto& [c, word] : choices)
        {
            const std::string want = c + "_-_" + word;
            const char* dt = defaultText (modName, c); if (dt != nullptr && norm (dt) == word) continue;
            for (int i = 0; i < dData->numSettings; ++i)
                if (want == dData->settings[i].setting && dData->settings[i].numParams >= dData->numParams)
                { for (int k = 0; k < dData->numParams; ++k) p[(size_t) k] += dData->settings[i].p[k] - dData->def[k]; break; }
        }
        if (dData->isGate) want.gate = rackdyn::gateParams (p); else want.comp = rackdyn::compParams (p);
    }

    void RackModule::reset()
    {
        take();
        base.reset(); for (auto& [c, b] : bands) b->reset();
        for (int k : { wantA, wantB }) if (k >= 0 && ! chains.empty()) chainAt (k).reset();     // (the others are cleared when they are chosen)
        for (auto& h : hist) std::fill (h.begin(), h.end(), 0.0f);
        for (auto& d : dryLine) std::fill (d.begin(), d.end(), 0.0f);
        histPos = dryPos = 0; fadeLeft = 0; oldA = oldB = -1; behind = 0;
        if (wantA >= 0) { curA = wantA; curB = wantB; curW = wantW; }
        if (cData != nullptr) freeExtras();
        comp.prepare (sr); gate.prepare (sr); comp.setGlide (sound >= 4); gate.setGlide (sound >= 4); wS = -1;
        outGainS = outGain; mixS = mix;
        for (auto& e : subs) e->reset();
        if (cut != nullptr) cut->reset();
        variants.reset();
    }

    void RackModule::updateBandOn()
    {
        for (size_t k = 0; k < bands.size() && k < want.band.size(); ++k)
        {
            want.band[k].on = true;
            for (auto& sec : sectionsOff)
            {
                const auto& b = bands[k].first;
                if (b.rfind (sec, 0) == 0 && (b.size() == sec.size() || b[sec.size()] == '_')) want.band[k].on = false;
            }
        }
    }

    int RackModule::latency() const
    {
        int l = 0;
        if (eng == Engine::curve && ! chains.empty()) l = chains[0].c.latency() + firLate;   // (2026-12-26, plugins-11: the FIR's own delay too)
        for (auto& e : subs) l += e->latency();
        return l;
    }

    void RackModule::process (float* const* ch, int numChannels, int numSamples)
    {
        if (ch == nullptr || numChannels <= 0) return;
        take();
        const int nc = std::min (2, numChannels);
        silenceBadSamples (ch, nc, numSamples);
        if (eng == Engine::dyn)
        {
            if (dData != nullptr && dData->isGate) gate.process (ch, nc, numSamples);
            else if (sound < 2 || (mix >= 1.0 && mixS > 0.99999)) { comp.process (ch, nc, numSamples); mixS = mix; }
            else
            {
                // (2026-12-26, dsp-21) the measured Mix steps are a linear blend of the input and the whole compressor
                const double k = 1.0 - std::exp (-1.0 / (0.02 * sr));
                for (int at = 0; at < numSamples; at += 64)
                {
                    const int n = std::min (64, numSamples - at); float dry[2][64]; float* p[2] {};
                    for (int c = 0; c < nc; ++c) { p[c] = ch[c] + at; std::copy (p[c], p[c] + n, dry[c]); }
                    comp.process (p, nc, n);
                    for (int i = 0; i < n; ++i)
                    {
                        mixS += (mix - mixS) * k;
                        for (int c = 0; c < nc; ++c) if (std::isfinite (dry[c][i])) p[c][i] = (float) (dry[c][i] + (p[c][i] - dry[c][i]) * mixS);
                    }
                }
            }
            if (! variants.empty()) for (int i = 0; i < numSamples; ++i) for (int c = 0; c < nc; ++c) ch[c][i] = variants.process (ch[c][i], c);
            if (! goodOrSilent (ch, nc, numSamples)) reset();
            return;
        }
        const double gStep = 1.0 - std::exp (-1.0 / (0.02 * sr));
        for (int i = 0; i < numSamples; ++i)
        {
            outGainS += (outGain - outGainS) * gStep; mixS += (mix - mixS) * gStep;
            if (sound < 4 || wS < 0) wS = curW; else if (wS != curW) wS = std::abs (curW - wS) < 1.0e-6 ? curW : wS + (curW - wS) * gStep;
            for (int c = 0; c < nc; ++c)
            {
                const float x = ch[c][i];
                double y = x;
                if (eng == Engine::trim) y = x * outGainS;             // (the polarity is in the gain: it turns over 20 ms)
                else if (eng == Engine::eq)
                {
                    if (hasBase) y = base.process ((float) y, c);
                    for (size_t k = 0; k < bands.size(); ++k) { const float o = bands[k].second->process ((float) y, c); if (bandNow[k].on) y = o; }
                    if (cut != nullptr) y = cut->process ((float) y, c);
                    y *= outGainS;
                    y = x + (y - x) * mixS;
                }
                else if (eng == Engine::curve)
                {
                    const int H = (int) hist[0].size(); hist[c][(size_t) histPos] = x;
                    // each chain in use runs once per sample; the current and the fading-out blends are made from them
                    int idx[4] = { curA, curB, fadeLeft > 0 ? oldA : -1, fadeLeft > 0 ? oldB : -1 }; double out[4] {};
                    for (int k = 0; k < 4; ++k)
                    {
                        if (idx[k] < 0) continue;
                        int same = -1; for (int j = 0; j < k; ++j) if (idx[j] == idx[k]) same = j;
                        out[k] = same >= 0 ? out[same] : chainAt (idx[k]).process ((float) (x * drive), c) / drive;
                    }
                    auto blend = [&] (int ka, int kb, double w) { return idx[kb] >= 0 ? (1 - w) * out[ka] + w * out[kb] : out[ka]; };
                    double wet = blend (0, 1, wS);
                    if (fadeLeft > 0 && idx[2] >= 0) { const double t = (double) fadeLeft / fadeLen; wet = wet * (1 - t) + blend (2, 3, oldW) * t; }
                    // the dry part waits for the wet one (the convolver's block)
                    const int L = chains.empty() ? 0 : chains[0].c.latency() + firLate, D = (int) dryLine[0].size();
                    dryLine[c][(size_t) dryPos] = x; const float dry = dryLine[c][(size_t) ((dryPos - L + D) % D)];
                    y = dry + (wet * outGainS - dry) * mixS;
                    if (c == nc - 1) { followWanted(); if (std::exchange (justTaken, false)) ++fadeLeft; histPos = (histPos + 1) % H; dryPos = (dryPos + 1) % D; if (fadeLeft > 0 && --fadeLeft == 0) freeExtras(); }
                }
                ch[c][i] = (float) y;
            }
        }
        for (auto& e : subs) e->process (ch, numChannels, numSamples);
        if (! variants.empty()) for (int i = 0; i < numSamples; ++i) for (int c = 0; c < nc; ++c) ch[c][i] = variants.process (ch[c][i], c);
        if (! goodOrSilent (ch, nc, numSamples)) reset();
    }
}
