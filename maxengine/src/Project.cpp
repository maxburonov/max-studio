#include "maxengine/Project.h"
#include "maxengine/Json.h"
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace maxengine
{
    std::vector<Track::Step> Track::resolvedChain() const
    {
        std::vector<Step> out;
        if (chain.empty())
        {
            for (int i = 0; i < (int) inserts.size(); ++i) out.push_back ({ Step::insert, i });
            for (int i = 0; i < (int) sends.size(); ++i) if (sends[(size_t) i].pre) out.push_back ({ Step::send, i });
            out.push_back ({ Step::fader, 0 });
            for (int i = 0; i < (int) sends.size(); ++i) if (! sends[(size_t) i].pre) out.push_back ({ Step::send, i });
            return out;
        }
        std::vector<int> ins (inserts.size(), 0), snd (sends.size(), 0); int faders = 0;
        for (auto& st : chain)
        {
            if (st.kind == Step::fader) ++faders;
            else if (st.kind == Step::insert && st.index >= 0 && st.index < (int) ins.size()) ++ins[(size_t) st.index];
            else if (st.kind == Step::send && st.index >= 0 && st.index < (int) snd.size()) ++snd[(size_t) st.index];
            else throw std::runtime_error ("track " + name + ": its chain names an insert or send that is not there");
        }
        bool ok = faders == 1;
        for (int c : ins) ok = ok && c == 1;
        for (int c : snd) ok = ok && c == 1;
        if (! ok) throw std::runtime_error ("track " + name + ": its chain must hold every insert, every send and the fader once");
        return chain;
    }

    std::string Project::sourcePath (const std::string& key) const
    {
        auto it = sources.find (key);
        if (it == sources.end()) throw std::runtime_error ("no source named " + key);
        const auto& p = it->second;
        return (! p.empty() && p[0] == '/') || dir.empty() ? p : dir + "/" + p;
    }

    Project Project::load (const std::string& path)
    {
        const auto j = Json::parseFile (path);
        Project p;
        const auto slash = path.find_last_of ('/');
        p.dir = slash == std::string::npos ? std::string (".") : path.substr (0, slash);
        p.sampleRate = j.num ("sampleRate", 48000);
        p.length = j.num ("length", 0);
        p.masterVolumeDb = j.num ("masterVolumeDb", 0);
        {
            const auto law = j.str ("panLaw", "linear");
            const char* names[] = { "linear", "-2.5", "-3", "-4.5", "-6", "-3c", "-4.5c", "-6c" };
            bool ok = false;
            for (int i = 0; i < 8; ++i) if (law == names[i]) { p.panLaw = (PanLaw) i; ok = true; }
            if (! ok) throw std::runtime_error ("unknown panLaw " + law);
        }
        if (auto* s = j.find ("sources")) for (auto& [k, v] : s->o) p.sources[k] = v.s;
        for (auto& tj : j.arr ("tracks"))
        {
            Track t;
            t.name = tj.str ("name"); t.volumeDb = tj.num ("volumeDb", 0); t.pan = tj.num ("pan", 0);
            t.mute = tj.flag ("mute", false); t.solo = tj.flag ("solo", false);
            for (auto& cj : tj.arr ("clips"))
            {
                Clip c;
                c.source = cj.str ("source"); c.start = cj.num ("start", 0); c.length = cj.num ("length", 0);
                c.offset = cj.num ("offset", 0); c.gainDb = cj.num ("gainDb", 0);
                c.fadeIn = cj.num ("fadeIn", 0); c.fadeOut = cj.num ("fadeOut", 0);
                c.fadeInType = (Fade) (int) cj.num ("fadeInType", 1); c.fadeOutType = (Fade) (int) cj.num ("fadeOutType", 1);
                c.mute = cj.flag ("mute", false);
                c.reversed = cj.flag ("reversed", false); c.loopStart = cj.num ("loopStart", 0); c.loopLength = cj.num ("loopLength", 0);
                c.pan = cj.num ("pan", 0);
                if (p.sources.find (c.source) == p.sources.end()) throw std::runtime_error ("clip on " + t.name + ": no source named " + c.source);
                t.clips.push_back (c);
            }
            for (auto& mj : tj.arr ("midiClips"))
            {
                MidiClip m; m.start = mj.num ("start", 0); m.length = mj.num ("length", 0); m.mute = mj.flag ("mute", false);
                for (auto& nj : mj.arr ("notes"))
                    m.notes.push_back ({ nj.num ("start", 0), nj.num ("length", 0), (int) nj.num ("note", 60), (int) nj.num ("velocity", 100), (int) nj.num ("channel", 0) });
                t.midiClips.push_back (std::move (m));
            }
            t.folder = tj.flag ("folder", false); t.parent = (int) tj.num ("parent", -1); t.returnBus = (int) tj.num ("returnBus", -1);
            for (auto& sj : tj.arr ("sends"))
                t.sends.push_back ({ (int) sj.num ("bus", 0), sj.num ("gainDb", 0), sj.flag ("pre", false), sj.flag ("mute", false) });
            for (auto& a : tj.arr ("volumeAutomation")) t.volumeAutomation.push_back ({ a.num ("time", 0), a.num ("db", 0) });
            for (auto& a : tj.arr ("panAutomation")) t.panAutomation.push_back ({ a.num ("time", 0), a.num ("pan", 0) });
            for (auto& ij : tj.arr ("inserts"))
            {
                Insert in; in.type = ij.str ("type");
                for (auto& [k, v] : ij.o) if (v.kind == Json::number) in.params[k] = v.n;
                in.sidechain = (int) ij.num ("sidechain", -1);
                in.params.erase ("sidechain");
                t.inserts.push_back (std::move (in));
            }
            // "chain": ["insert:0", "send:1", "fader", ...]
            for (auto& cj : tj.arr ("chain"))
            {
                Track::Step st;
                const auto colon = cj.s.find (':');
                const auto kind = cj.s.substr (0, colon);
                st.kind = kind == "insert" ? Track::Step::insert : kind == "send" ? Track::Step::send : Track::Step::fader;
                if (kind != "insert" && kind != "send" && kind != "fader") throw std::runtime_error ("track " + t.name + ": a chain step must be insert:N, send:N or fader");
                st.index = colon == std::string::npos ? 0 : std::atoi (cj.s.c_str() + colon + 1);
                t.chain.push_back (st);
            }
            t.resolvedChain();
            if (t.parent >= (int) p.tracks.size() || (t.parent >= 0 && ! p.tracks[(size_t) t.parent].folder))
                throw std::runtime_error ("track " + t.name + ": its parent must be a folder listed before it");
            p.tracks.push_back (std::move (t));
        }
        for (auto& ij : j.arr ("masterInserts"))
        {
            Insert in; in.type = ij.str ("type");
            for (auto& [k, v] : ij.o) if (v.kind == Json::number) in.params[k] = v.n;
            p.masterInserts.push_back (std::move (in));
        }
        if (p.length <= 0) throw std::runtime_error ("the project has no length");
        return p;
    }

    void panGains (double db, double pan, PanLaw law, float& l, float& r)
    {
        const float gain = db > -100.0 ? (float) std::pow (10.0, db / 20.0) : 0.0f;
        const float p = (float) std::fmin (1.0, std::fmax (-1.0, pan));
        if (law == PanLaw::linear) { l = gain - p * gain; r = gain + p * gain; return; }
        // sine laws: the quarter sine raised to a power sets how deep the centre sits (-3 dB at power 1);
        // "compensated": the same curve lifted so the centre is 0 dB and a hard pan is louder
        const float halfPi = 1.5707963267948966f, x = (p + 1.0f) * 0.5f;
        float ratio = 1.0f;
        switch (law)
        {
            case PanLaw::minus2point5: ratio = 2.5f / 3.0f; break;
            case PanLaw::minus4point5: case PanLaw::comp4point5: ratio = 1.5f; break;
            case PanLaw::minus6: case PanLaw::comp6: ratio = 2.0f; break;
            default: break;
        }
        const bool comp = law == PanLaw::comp3 || law == PanLaw::comp4point5 || law == PanLaw::comp6;
        const float lift = comp ? std::pow (2.0f, ratio * 0.5f) : 1.0f;
        l = std::pow (std::sin ((1.0f - x) * halfPi), ratio) * gain * lift;
        r = std::pow (std::sin (x * halfPi), ratio) * gain * lift;
    }

    void trackGains (double db, double pan, PanLaw law, bool stereo, float& l, float& r)
    {
        if (law != PanLaw::linear && ! stereo) { panGains (db, pan, law, l, r); return; }
        const float g = db > -100.0 ? (float) std::pow (10.0, db / 20.0) : 0.0f;
        const float p = (float) std::fmin (1.0, std::fmax (-1.0, pan));
        l = g * std::fmin (1.0f, 1.0f - p);
        r = g * std::fmin (1.0f, 1.0f + p);
    }

    double faderPosition (double db) { return db > -100.0 ? std::exp ((db - 6.0) / 20.0) : 0.0; }
    double faderDb (double pos) { return pos > 0.0 ? 20.0 * std::log (pos) + 6.0 : -100.0; }

    double automationValue (const std::vector<AutoPoint>& pts, double time, bool volume)
    {
        if (pts.empty()) return 0;
        if (time <= pts.front().time) return pts.front().value;
        if (time >= pts.back().time) return pts.back().value;
        size_t i = 1;
        while (i < pts.size() && pts[i].time <= time) ++i;
        const auto& a = pts[i - 1]; const auto& b = pts[i];
        const double x = b.time > a.time ? (time - a.time) / (b.time - a.time) : 1.0;
        if (! volume) return a.value + (b.value - a.value) * x;
        const double pa = faderPosition (a.value), pb = faderPosition (b.value);
        return faderDb (pa + (pb - pa) * x);
    }

    float fadeGain (Fade f, float a)
    {
        const float halfPi = 1.5707963267948966f;
        switch (f)
        {
            case Fade::convex:  return std::sin (a * halfPi);
            case Fade::concave: return 1.0f - std::cos (a * halfPi);
            case Fade::sCurve:  return (1.0f - a) * (1.0f - std::cos (a * halfPi)) + a * std::sin (a * halfPi);
            case Fade::linear:  break;
        }
        return a;
    }
}
