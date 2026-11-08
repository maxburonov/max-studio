#include "mspitch/edit/NoteEdits.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace mspitch
{
    bool NoteEdit::isIdentity() const
    {
        return std::abs (shiftCents) < 1e-9 && centerCorrection < 1e-9 && std::abs (driftPreserve - 1.0) < 1e-9
            && std::abs (ornamentPreserve - 1.0) < 1e-9 && std::abs (formantCents) < 1e-9 && std::abs (gainDb) < 1e-9
            && std::abs (transition - 1.0) < 1e-9;
    }

    NoteEdit NoteEdits::get (const Note& n) const
    {
        for (auto& e : edits) if (e.firstFrame == n.firstFrame) return e;
        NoteEdit e; e.firstFrame = n.firstFrame; return e;
    }

    void NoteEdits::set (const NoteEdit& e)
    {
        auto it = std::find_if (edits.begin(), edits.end(), [&] (auto& x) { return x.firstFrame == e.firstFrame; });
        if (e.isIdentity()) { if (it != edits.end()) edits.erase (it); return; }
        if (it != edits.end()) *it = e; else edits.push_back (e);
    }

    double NoteEdits::editedCentre (const Note& n, const Scale& scale) const
    {
        const auto e = get (n);
        const double base = n.centreCents + e.shiftCents;
        if (e.centerCorrection <= 0.0 || scale.degrees.empty()) return base;
        return base + e.centerCorrection * (scale.nearest (base).targetCents - base);
    }

    namespace
    {
        constexpr double pi = 3.141592653589793;
        double smoother (double x) { x = std::clamp (x, 0.0, 1.0); return x * x * x * (x * (x * 6.0 - 15.0) + 10.0); }
        bool legatoPair (const F0Track& t, const Note& a, const Note& b)
        {
            if (b.firstFrame - a.lastFrame > 2 || a.lastFrame < 0 || b.firstFrame >= (int) t.frames.size()) return false;
            for (int f = a.lastFrame; f <= b.firstFrame; ++f) if (! t.frames[(size_t) f].voiced) return false;
            return true;
        }
        // the original curve between frames (linear), voiced frames only
        double origAt (const F0Track& t, double fs)
        {
            const int n = (int) t.frames.size();
            int f0 = std::clamp ((int) std::floor (fs), 0, n - 1), f1 = std::min (n - 1, f0 + 1);
            const double x = std::clamp (fs - f0, 0.0, 1.0);
            const auto& A = t.frames[(size_t) f0]; const auto& B = t.frames[(size_t) f1];
            if (! A.voiced) return B.cents;
            if (! B.voiced) return A.cents;
            return A.cents + (B.cents - A.cents) * x;
        }
        // the slow part of the original (moving average, voiced frames) - the sung slide is measured on it, so vibrato
        // at a note's end does not count as sliding
        double slowAt (const F0Track& t, int f, int half, int lo, int hi)
        {
            double s = 0; int k = 0;
            for (int q = std::max (lo, f - half); q <= std::min (hi, f + half); ++q) if (t.frames[(size_t) q].voiced) { s += t.frames[(size_t) q].cents; ++k; }
            return k ? s / k : t.frames[(size_t) f].cents;
        }

        struct JoinShape { int boundary, sungL, sungR, newL, newR; };   // frames: sung and new half lengths

        JoinShape joinShape (const F0Track& t, const Note& a, const Note& b, double na, double nb, double factor, const EditParams& p)
        {
            const double h = t.hopSeconds;
            const int B = b.firstFrame;
            const double ca = a.centreCents, cb = b.centreCents;
            const int maxSung = std::max (1, (int) std::lround (p.transitionMaxSung / h));
            const int minSide = std::max (1, (int) std::lround (p.transitionMinSide / h));
            // the sung slide: from the boundary outwards while the slow curve is still on its way (progress 8% .. 92%)
            int sL = minSide, sR = minSide;
            if (std::abs (cb - ca) >= 40.0)
            {
                const int sm = std::max (1, (int) std::lround (0.012 / h));
                auto prog = [&] (int f) { return (slowAt (t, f, sm, a.firstFrame, b.lastFrame) - ca) / (cb - ca); };
                int f = B - 1; while (f > a.firstFrame && B - f < maxSung && prog (f) > 0.08) --f;
                sL = std::max (minSide, B - f);
                f = B; while (f < b.lastFrame && f - B < maxSung && prog (f) < 0.92) ++f;
                sR = std::max (minSide, f - B);
            }
            // the new length: the sung one, stretched a little less than the interval (a wider leap takes a bit longer,
            // its steepest point stays close to the sung one); with no sung slide, a natural length for the interval;
            // a changed interval never glides faster than that natural floor
            const double sungI = std::abs (cb - ca), newI = std::abs (nb - na);
            const double changed = std::clamp (std::abs (newI - sungI) / 100.0, 0.0, 1.0);
            const double natural = (p.transitionBase + p.transitionPerSemitone * newI / 100.0) / h;
            const double stretch = sungI >= 40.0 ? std::pow (std::clamp (newI / sungI, 0.05, 20.0), p.transitionStretch) : -1.0;
            auto side = [&] (int sung, const Note& n)
            {
                double w = stretch > 0 ? sung * stretch : sung + changed * std::max (0.0, natural - sung);
                w = std::max (w, changed * natural);
                w *= std::clamp (factor, 0.25, 4.0);
                const double cap = std::max (1.0, p.transitionMaxShare * (n.lastFrame - n.firstFrame + 1));
                return (int) std::lround (std::clamp (w, (double) std::min (minSide, (int) cap), cap));
            };
            const auto capSung = [&] (int s, const Note& n) { return std::min (s, std::max (1, (int) (p.transitionMaxShare * (n.lastFrame - n.firstFrame + 1)))); };
            return { B, capSung (sL, a), capSung (sR, b), side (sL, a), side (sR, b) };
        }
    }

    Transition NoteEdits::transitionAt (const F0Track& t, const std::vector<Note>& notes, size_t i, const Scale& scale, const EditParams& p) const
    {
        Transition tr;
        if (i + 1 >= notes.size() || t.hopSeconds <= 0) return tr;
        const auto& a = notes[i]; const auto& b = notes[i + 1];
        tr.factor = get (b).transition;
        tr.boundary = b.firstFrame;
        if (! legatoPair (t, a, b)) return tr;
        const auto js = joinShape (t, a, b, editedCentre (a, scale), editedCentre (b, scale), tr.factor, p);
        tr.legato = true;
        tr.first = js.boundary - js.newL; tr.last = js.boundary + js.newR - 1;
        tr.seconds = (js.newL + js.newR) * t.hopSeconds;
        return tr;
    }

    EditedCurve NoteEdits::apply (const F0Track& t, const std::vector<Note>& notes, const Scale& scale, const EditParams& p) const
    {
        const size_t n = t.frames.size();
        EditedCurve out;
        out.cents.assign (n, 0.0); out.shift.assign (n, 0.0); out.formant.assign (n, 0.0); out.gainDb.assign (n, 0.0);
        std::vector<double> ed (n, 0.0);
        for (size_t f = 0; f < n; ++f) if (t.frames[f].voiced) ed[f] = out.cents[f] = t.frames[f].cents;
        if (t.hopSeconds <= 0 || edits.empty()) return out;
        const int half = std::max (1, (int) std::lround (p.slowSeconds / t.hopSeconds / 2));

        // 1. each edited note's body: its own centre, drift and ornament
        for (auto& note : notes)
        {
            const auto e = get (note);
            if (e.isIdentity()) continue;
            const double c0 = note.centreCents, c1 = editedCentre (note, scale);
            for (int f = note.firstFrame; f <= note.lastFrame && f < (int) n; ++f)
            {
                if (! t.frames[(size_t) f].voiced) continue;
                const double slow = slowAt (t, f, half, note.firstFrame, note.lastFrame);
                const double raw = t.frames[(size_t) f].cents;
                ed[(size_t) f] = c1 + e.driftPreserve * (slow - c0) + e.ornamentPreserve * (raw - slow);
                out.formant[(size_t) f] = e.formantCents;
                out.gainDb[(size_t) f] = e.gainDb;
            }
        }
        // 2. transitions between touching notes, rebuilt from the sung slide (only where one side was edited);
        //    the transitions never overlap (each half <= 45% of its note), so they all read the same bodies
        const std::vector<double> body (ed);
        for (size_t i = 0; i + 1 < notes.size(); ++i)
        {
            const auto& a = notes[i]; const auto& b = notes[i + 1];
            const auto ea = get (a), eb = get (b);
            if ((ea.isIdentity() && eb.isIdentity()) || ! legatoPair (t, a, b)) continue;
            const double ca = a.centreCents, cb = b.centreCents, na = editedCentre (a, scale), nb = editedCentre (b, scale);
            const auto js = joinShape (t, a, b, na, nb, eb.transition, p);
            const double w = std::clamp ((std::abs (cb - ca) - 20.0) / 40.0, 0.0, 1.0);    // 0: no sung slide to follow
            for (int f = js.boundary - js.newL; f < js.boundary + js.newR; ++f)
            {
                if (f < 0 || f >= (int) n || ! t.frames[(size_t) f].voiced) continue;
                // x in [-1, 1): where in the new transition; the sung curve is read at the same place of the sung one
                const double x = f < js.boundary ? (double) (f - js.boundary) / js.newL : (double) (f - js.boundary) / js.newR;
                const double fs = js.boundary + (x < 0 ? x * js.sungL : x * js.sungR);
                const double o = origAt (t, fs);
                const double S = smoother ((x + 1.0) * 0.5);
                const double u = std::abs (cb - ca) > 1e-6 ? std::clamp ((o - ca) / (cb - ca), -0.15, 1.15) : S;
                const double U = w * u + (1.0 - w) * S;
                const double T = na + U * (nb - na) + (1.0 - w) * (o - (ca + S * (cb - ca)));
                // the outer third of each half blends into the notes' bodies, so drift / vibrato edits meet it smoothly
                const double e = 0.5 - 0.5 * std::cos (pi * std::clamp ((1.0 - std::abs (x)) / 0.35, 0.0, 1.0));
                ed[(size_t) f] = body[(size_t) f] + e * (T - body[(size_t) f]);
            }
        }
        for (size_t f = 0; f < n; ++f)
            if (t.frames[f].voiced) { out.cents[f] = ed[f]; out.shift[f] = ed[f] - t.frames[f].cents; }
        return out;
    }

    double NoteEdits::sibilantGain (const Sibilant& sb) const
    {
        for (auto& e : sibilants) if (e.firstFrame == sb.firstFrame) return e.gainDb;
        return 0.0;
    }

    void NoteEdits::setSibilantGain (const Sibilant& sb, double gainDb)
    {
        auto it = std::find_if (sibilants.begin(), sibilants.end(), [&] (auto& x) { return x.firstFrame == sb.firstFrame; });
        if (std::abs (gainDb) < 1e-9) { if (it != sibilants.end()) sibilants.erase (it); return; }
        if (it != sibilants.end()) it->gainDb = gainDb; else sibilants.push_back ({ sb.firstFrame, gainDb });
    }

    void NoteEdits::applySibilants (EditedCurve& c, const SibilantTrack& sib, double hop) const
    {
        (void) hop;
        for (auto& sb : sib.segments)
        {
            const double g = sibilantGain (sb);
            if (std::abs (g) < 1e-9) continue;
            for (int f = sb.firstFrame; f <= sb.lastFrame && f < (int) c.gainDb.size(); ++f) c.gainDb[(size_t) f] = g;
        }
    }

    double NoteEdits::breathGain (const Breath& b) const
    {
        for (auto& e : breaths) if (e.firstFrame == b.firstFrame) return e.gainDb;
        return 0.0;
    }

    void NoteEdits::setBreathGain (const Breath& b, double gainDb)
    {
        gainDb = std::clamp (gainDb, breathFloorDb, breathMaxDb);
        auto it = std::find_if (breaths.begin(), breaths.end(), [&] (auto& x) { return x.firstFrame == b.firstFrame; });
        if (std::abs (gainDb) < 1e-9) { if (it != breaths.end()) breaths.erase (it); return; }
        if (it != breaths.end()) it->gainDb = gainDb; else breaths.push_back ({ b.firstFrame, gainDb });
    }

    void NoteEdits::applyBreaths (EditedCurve& c, const std::vector<Breath>& br, double hop, double ramp) const
    {
        const int n = (int) c.gainDb.size();
        const int r = hop > 0 ? std::max (1, (int) std::lround (ramp / hop)) : 1;
        for (auto& b : br)
        {
            const double g = std::clamp (breathGain (b), breathFloorDb, breathMaxDb);
            if (std::abs (g) < 1e-9) continue;
            for (int f = b.firstFrame - r; f <= b.lastFrame + r; ++f)
            {
                if (f < 0 || f >= n) continue;
                double w = 1.0;                                     // inside: the full change; the edges: a raised cosine
                if (f < b.firstFrame) w = 0.5 - 0.5 * std::cos (3.141592653589793 * (double) (f - (b.firstFrame - r)) / (double) r);
                if (f > b.lastFrame)  w = 0.5 - 0.5 * std::cos (3.141592653589793 * (double) ((b.lastFrame + r) - f) / (double) r);
                c.gainDb[(size_t) f] += g * w;
            }
        }
    }

    std::vector<bool> NoteEdits::protectedFrames (const SibilantTrack& sib, size_t frames, double hop, double pad)
    {
        std::vector<bool> p (frames, false);
        const int d = hop > 0 ? (int) std::lround (pad / hop) : 0;
        for (auto& sb : sib.segments)
            for (int f = std::max (0, sb.firstFrame - d); f <= std::min ((int) frames - 1, sb.lastFrame + d); ++f) p[(size_t) f] = true;
        return p;
    }

    void NoteEdits::correctPitch (const std::vector<Note>& notes, double cc, double drift, const std::vector<int>& only, const EditParams& p)
    {
        for (int i = 0; i < (int) notes.size(); ++i)
        {
            if (! only.empty() && std::find (only.begin(), only.end(), i) == only.end()) continue;
            if (notes[(size_t) i].confidence < p.uncertainBelow) continue;      // uncertain: never changed automatically
            auto e = get (notes[(size_t) i]);
            e.centerCorrection = std::clamp (cc, 0.0, 1.0);
            e.driftPreserve = std::clamp (drift, 0.0, 1.0);
            set (e);
        }
    }

    std::string NoteEdits::toJson() const
    {
        nlohmann::json j;
        j["format"] = "mspitch-edits"; j["version"] = 1;
        j["notes"] = nlohmann::json::array();
        for (auto& e : edits)
            j["notes"].push_back ({ { "first", e.firstFrame }, { "shift", e.shiftCents }, { "cc", e.centerCorrection },
                                    { "drift", e.driftPreserve }, { "orn", e.ornamentPreserve }, { "formant", e.formantCents }, { "gain", e.gainDb }, { "transition", e.transition } });
        if (! breaths.empty())
        {
            j["breaths"] = nlohmann::json::array();
            for (auto& e : breaths) j["breaths"].push_back ({ { "first", e.firstFrame }, { "gain", e.gainDb } });
        }
        if (! sibilants.empty())
        {
            j["sibilants"] = nlohmann::json::array();
            for (auto& e : sibilants) j["sibilants"].push_back ({ { "first", e.firstFrame }, { "gain", e.gainDb } });
        }
        return j.dump();
    }

    static std::optional<NoteEdits> noteEditsFromJsonImpl (const std::string& text, std::string* error);
    // a wrong type anywhere in the document is an error message, never a crash
    std::optional<NoteEdits> NoteEdits::fromJson (const std::string& text, std::string* error)
    {
        try { return noteEditsFromJsonImpl (text, error); }
        catch (const std::exception& e) { if (error != nullptr) *error = std::string ("not a valid mspitch-edits document: ") + e.what(); return std::nullopt; }
    }
    static std::optional<NoteEdits> noteEditsFromJsonImpl (const std::string& text, std::string* error)
    {
        auto j = nlohmann::json::parse (text, nullptr, false);
        if (j.is_discarded() || ! j.is_object() || j.value ("format", std::string()) != "mspitch-edits")
        { if (error != nullptr) *error = "not an mspitch-edits document"; return std::nullopt; }
        NoteEdits out;
        if (j.contains ("notes") && j["notes"].is_array())
            for (auto& x : j["notes"])
            {
                NoteEdit e;
                e.firstFrame = x.value ("first", -1);
                e.shiftCents = x.value ("shift", 0.0); e.centerCorrection = x.value ("cc", 0.0);
                e.driftPreserve = x.value ("drift", 1.0); e.ornamentPreserve = x.value ("orn", 1.0);
                e.formantCents = x.value ("formant", 0.0); e.gainDb = x.value ("gain", 0.0);
                e.transition = std::clamp (x.value ("transition", 1.0), 0.25, 4.0);
                // out-of-range or broken numbers (a hand-edited file): kept to what the editor itself can make
                auto lim = [] (double v, double lo, double hi, double def) { return std::isfinite (v) ? std::clamp (v, lo, hi) : def; };
                e.shiftCents = lim (e.shiftCents, -2400.0, 2400.0, 0.0); e.formantCents = lim (e.formantCents, -2400.0, 2400.0, 0.0);
                e.centerCorrection = lim (e.centerCorrection, 0.0, 1.0, 0.0); e.driftPreserve = lim (e.driftPreserve, 0.0, 1.0, 1.0);
                e.ornamentPreserve = lim (e.ornamentPreserve, 0.0, 2.0, 1.0); e.gainDb = lim (e.gainDb, -60.0, 24.0, 0.0);
                if (e.firstFrame >= 0) out.set (e);
            }
        if (j.contains ("breaths") && j["breaths"].is_array())
            for (auto& x : j["breaths"])
            {
                SibilantEdit e { x.value ("first", -1), std::clamp (x.value ("gain", 0.0), NoteEdits::breathFloorDb, NoteEdits::breathMaxDb) };
                if (e.firstFrame >= 0 && std::abs (e.gainDb) > 1e-9) out.breaths.push_back (e);
            }
        if (j.contains ("sibilants") && j["sibilants"].is_array())
            for (auto& x : j["sibilants"])
            {
                SibilantEdit e { x.value ("first", -1), std::clamp (x.value ("gain", 0.0), -60.0, 24.0) };
                if (e.firstFrame >= 0 && std::abs (e.gainDb) > 1e-9) out.sibilants.push_back (e);
            }
        return out;
    }
}
