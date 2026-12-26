#pragma once
#include "MouseActions.h"
#include "Project.h"

//==============================================================================
// Automation helpers: every track can show one automation lane under its clips.
// The shown parameter is stored on the track (survives save / reopen).
namespace Automation
{
    inline const Identifier shownID ("maxAutoShown"), paramID ("maxAutoParam"), placeID ("maxAutoPlace");
    constexpr int laneH = 74;

    inline bool isShown (const te::Track& t) { return (bool) t.state.getProperty (shownID, false); }

    inline void setShown (te::Track& t, bool b) { t.state.setProperty (shownID, b, nullptr); }

    inline String keyFor (const te::AutomatableParameter& p)
    {
        return (p.getPlugin() != nullptr ? p.getPlugin()->itemID.toString() : String()) + "/" + p.paramID;
    }

    // parameters worth automating, in a sensible order: volume, pan, then plugins top to bottom
    inline Array<te::AutomatableParameter*> paramsFor (te::Track& t)
    {
        Array<te::AutomatableParameter*> out, rest;
        for (auto p : t.getAllAutomatableParams())
        {
            auto* plug = p->getPlugin();
            if (dynamic_cast<te::LevelMeterPlugin*> (plug) != nullptr) continue;
            // (2026-12-26, app4-11) a folder that became a bus: its fader is the bus's; the VCA behind it stays at 0 dB ("Volume" was there twice)
            if (dynamic_cast<te::VCAPlugin*> (plug) != nullptr && ! p->hasAutomationPoints())
                if (auto* f = dynamic_cast<te::FolderTrack*> (&t); f != nullptr && f->getVolumePlugin() != nullptr) continue;
            if (dynamic_cast<te::VolumeAndPanPlugin*> (plug) != nullptr || dynamic_cast<te::VCAPlugin*> (plug) != nullptr) out.add (p);
            else rest.add (p);
        }
        out.addArray (rest);
        return out;
    }

    inline te::AutomatableParameter* current (te::Track& t)
    {
        auto all = paramsFor (t);
        auto key = t.state.getProperty (paramID).toString();
        for (auto p : all) if (keyFor (*p) == key) return p;
        // (2026-12-26, app4-15) the copy of a track or folder: its plug-ins have new IDs. The same parameter of the plug-in at the same place
        // (a line chosen in an older version has no place: the fader's Volume / Pan only)
        const auto id = key.fromFirstOccurrenceOf ("/", false, false);
        const auto from = t.state.getProperty (placeID).toString();
        const bool copied = from.isNotEmpty() && ! from.startsWith (t.itemID.toString() + ":");       // (else the plug-in was removed: Volume)
        const int place = from.fromLastOccurrenceOf (":", false, false).getIntValue();
        for (auto p : all)
            if (auto* plug = p->getPlugin(); plug != nullptr && p->paramID == id
                && (copied ? t.pluginList.indexOf (plug) == place : from.isEmpty() && dynamic_cast<te::VolumeAndPanPlugin*> (plug) != nullptr)) return p;
        return all.isEmpty() ? nullptr : all.getFirst();     // default: volume
    }

    // the parameter whose line the track shows
    inline void choose (te::Track& t, te::AutomatableParameter& p)
    {
        t.state.setProperty (paramID, keyFor (p), nullptr);
        t.state.setProperty (placeID, t.itemID.toString() + ":" + String (p.getPlugin() != nullptr ? t.pluginList.indexOf (p.getPlugin()) : -1), nullptr);
    }

    inline String displayName (te::AutomatableParameter& p)
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr)
            return p.getParameterName();                        // "Volume", "Pan"
        if (dynamic_cast<te::VCAPlugin*> (p.getPlugin()) != nullptr) return "Volume";      // (a plain folder's fader)
        return p.getPluginAndParamName();
    }

    inline bool hasAnyAutomation (te::Track& t)
    {
        for (auto p : paramsFor (t)) if (p->hasAutomationPoints()) return true;
        return false;
    }
}

//==============================================================================
// (2026-12-26, arrange-38) a time range of an automation line: its points moved, deleted, copied and pasted together, the line outside it untouched
// (two points close to each other at both ends hold it)
namespace AutoRange
{
    inline constexpr double gap = 0.0005;       // s
    inline const Identifier rootID ("MAXCLIP"), kindID ("kind"), lenID ("len"), pointID ("P"), tID ("t"), vID ("v"), cID ("c");

    inline float valueAt (te::AutomatableParameter& p, double t) { return p.getCurve().getValueAt (te::TimePosition::fromSeconds (jmax (0.0, t)), p.getCurrentBaseValue()); }

    // (2026-12-26, c4-19) a bent segment that is cut by a range is first drawn with straight pieces that follow the bend (a point put on
    // it changed the bend on one side and lost it on the other)
    inline void straighten (te::AutomatableParameter& p, const double* cuts, int numCuts, UndoManager* um)
    {
        auto& c = p.getCurve();
        std::vector<std::pair<double, float>> add;
        std::vector<int> bent;
        for (int i = 0; i + 1 < c.getNumPoints(); ++i)
        {
            const double a = c.getPointTime (i).inSeconds(), b = c.getPointTime (i + 1).inSeconds();
            const float va = c.getPointValue (i), vb = c.getPointValue (i + 1);
            if (std::abs (c.getPointCurve (i)) < 1.0e-6f || std::abs (vb - va) < 1.0e-9f) continue;
            bool cut = false;                       // (one right before the segment's end leaves the bend as good as it is)
            for (int k = 0; k < numCuts; ++k) cut = cut || (cuts[k] > a + 1.0e-5 && cuts[k] < b - 1.5 * gap);
            if (! cut) continue;
            bent.push_back (i);
            const float tolerance = 0.004f * std::abs (vb - va);
            std::function<void (double, float, double, float, int)> split = [&] (double s, float vs, double e, float ve, int depth)
            {
                bool straight = depth > 1;
                for (double f : { 0.25, 0.5, 0.75 }) straight = straight && std::abs (valueAt (p, s + (e - s) * f) - (vs + (ve - vs) * (float) f)) <= tolerance;
                if (straight || depth >= 12 || e - s < 0.004) return;
                const double m = 0.5 * (s + e);
                const float vm = valueAt (p, m);
                split (s, vs, m, vm, depth + 1);
                add.push_back ({ m, vm });
                split (m, vm, e, ve, depth + 1);
            };
            split (a, va, b, vb, 0);
        }
        for (int i : bent) c.setCurveValue (i, 0.0f, um);
        for (auto& [t, v] : add) c.addPoint (te::TimePosition::fromSeconds (t), v, 0.0f, um);
    }

    // points at both ends, inside and just outside, with the values the line has there now
    inline void pin (te::AutomatableParameter& p, double s, double e, UndoManager* um)
    {
        auto& c = p.getCurve();
        const double at[] = { s - gap, s, e, e + gap };
        float v[4];
        for (int i = 0; i < 4; ++i) v[i] = valueAt (p, at[i]);
        straighten (p, at, 4, um);
        for (int i = 0; i < 4; ++i)
        {
            if (at[i] < 0.0) continue;
            bool there = false;
            for (int k = 0; k < c.getNumPoints(); ++k) there = there || std::abs (c.getPointTime (k).inSeconds() - at[i]) < 1.0e-5;
            if (! there) c.addPoint (te::TimePosition::fromSeconds (at[i]), v[i], 0.0f, um);
        }
    }
    inline std::vector<int> inside (te::AutomatableParameter& p, double s, double e)
    {
        std::vector<int> out;
        auto& c = p.getCurve();
        for (int i = 0; i < c.getNumPoints(); ++i)
            if (const double t = c.getPointTime (i).inSeconds(); t > s - 2.0e-5 && t < e + 2.0e-5) out.push_back (i);
        return out;
    }
    // the points between the ends go (the line runs straight from end to end); returns how many
    inline int remove (te::AutomatableParameter& p, double s, double e, UndoManager* um)
    {
        if (p.getCurve().getNumPoints() == 0) return 0;
        pin (p, s, e, um);
        const auto in = inside (p, s, e);
        if (in.size() < 2) return 0;
        for (int i = in.back() - 1; i > in.front(); --i) p.getCurve().removePoint (i, um);
        p.getCurve().setCurveValue (in.front(), 0.0f, um);
        return (int) in.size() - 2;
    }
    // values as 0 .. 1 of the parameter's range, so they can go to another parameter
    inline ValueTree copy (te::AutomatableParameter& p, double s, double e)
    {
        ValueTree root (rootID);
        root.setProperty (kindID, "automation", nullptr);
        root.setProperty (lenID, e - s, nullptr);
        auto& c = p.getCurve();
        auto put = [&] (double t, float v, float k)
        {
            ValueTree x (pointID);
            x.setProperty (tID, t, nullptr); x.setProperty (vID, p.valueRange.convertTo0to1 (p.getValueRange().clipValue (v)), nullptr); x.setProperty (cID, k, nullptr);
            root.appendChild (x, nullptr);
        };
        put (0.0, valueAt (p, s), 0.0f);
        for (int i = 0; i < c.getNumPoints(); ++i)
            if (const double t = c.getPointTime (i).inSeconds(); t > s + 2.0e-5 && t < e - 2.0e-5) put (t - s, c.getPointValue (i), c.getPointCurve (i));
        put (e - s, valueAt (p, e), 0.0f);
        return root;
    }
    inline void paste (te::AutomatableParameter& p, const ValueTree& root, double at, UndoManager* um)
    {
        const double len = root[lenID];
        if (len < 0.001 || root.getNumChildren() < 2) return;
        auto& c = p.getCurve();
        if (c.getNumPoints() == 0) c.addPoint (te::TimePosition(), p.getCurrentValue(), 0.0f, um);
        pin (p, at, at + len, um);
        const auto in = inside (p, at, at + len);
        for (auto i = in.rbegin(); i != in.rend(); ++i) c.removePoint (*i, um);
        for (auto x : root)
            c.addPoint (te::TimePosition::fromSeconds (at + (double) x[tID]), p.valueRange.convertFrom0to1 (jlimit (0.0f, 1.0f, (float) x[vID])), (float) x[cID], um);
    }
}

//==============================================================================
// Remembers the plugin parameter the user touched last (a knob in a plugin window,
// Quick Controls, a fader...), for "Automate last touched parameter".
struct LastTouchedParam : private te::ParameterChangeHandler::Listener
{
    ~LastTouchedParam() override { detach(); }

    void attach (te::Edit& e)
    {
        if (edit == &e) return;
        detach();
        edit = &e;
        e.getParameterChangeHandler().addListener (*this);
    }

    void detach()
    {
        if (edit != nullptr) edit->getParameterChangeHandler().removeListener (*this);
        edit = nullptr;
        set (nullptr);
    }

    te::AutomatableParameter::Ptr get()
    {
        te::AutomatableParameter::Ptr p;
        bool gone = false;
        {
            const SpinLock::ScopedLockType sl (lock);
            p = param;
            // its plugin was deleted: forget it (a parameter can't outlive its plugin)
            gone = plugin != nullptr && plugin->getOwnerList() == nullptr && plugin->getOwnerTrack() == nullptr;
        }
        if (gone) { set (nullptr); return {}; }
        return p;
    }

private:
    te::Edit* edit = nullptr;
    SpinLock lock;
    te::AutomatableParameter::Ptr param;
    te::Plugin::Ptr plugin;          // kept with the parameter, so the parameter is always released first

    void set (te::AutomatableParameter* p)
    {
        te::AutomatableParameter::Ptr oldParam;
        te::Plugin::Ptr oldPlugin;
        {
            const SpinLock::ScopedLockType sl (lock);
            oldParam = std::move (param);
            oldPlugin = std::move (plugin);
            param = p;
            plugin = p != nullptr ? p->getPlugin() : nullptr;
        }
        oldParam = nullptr;              // the parameter goes before its plugin
        oldPlugin = nullptr;
    }

    void pluginParameterChanged (te::AutomatableParameter& p, bool fromAutomation) override
    {
        if (fromAutomation) return;
        set (&p);
    }
};

//==============================================================================
// The lane itself (drawn under the clips of a track)
//  click empty   = add point          drag point = move (time + value)
//  ⌥-click/double-click a point = delete   right-click = lane menu (on a point: value, delete)
//  ⌥ + drag beside the points = a time range: a drag of the line in it moves its points, Delete / Cmd+X / C / V work on them
class AutomationLane : public Component, private Timer
{
public:
    UiPulse::Follower pulseFollower { *this };
    AutomationLane (Project& p, ArrangeView& v, te::Track& t) : project (p), view (v), track (&t)
    {
        startTimerHz (15);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto light = ThemeManager::get().isLogicTheme();
        g.fillAll (light ? c.lane.darker (0.08f) : c.bg0);
        g.setColour (c.line); g.fillRect (0, 0, getWidth(), 1);
        for (int i = 1; i < 4; ++i)
        {
            g.setColour (c.line.withAlpha (0.35f));
            g.fillRect (0, area().getY() + area().getHeight() * i / 4, getWidth(), 1);
        }

        auto* param = Automation::current (*track);
        if (param == nullptr) return;
        auto& curve = param->getCurve();
        // Volume is drawn in vivid sky blue, every other parameter green; a see-through fill of the same colour
        // under the line, and each point's value written next to it
        const bool isVolume = Automation::displayName (*param).containsIgnoreCase ("volume");
        auto col = isVolume ? Colour (0xff38b6ff) : Colour (0xff7fe56c);
        auto n = curve.getNumPoints();

        // the curve
        Path p;
        auto def = param->getCurrentValue();
        for (int x = 0; x <= getWidth(); x += 2)
        {
            auto t = te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x)));
            auto v = n > 0 ? curve.getValueAt (t, def) : def;
            auto y = valueToY (*param, v);
            if (x == 0) p.startNewSubPath ((float) x, y); else p.lineTo ((float) x, y);
        }
        if (n > 0)
        {
            Path fill (p);
            fill.lineTo ((float) getWidth(), (float) getHeight());
            fill.lineTo (0.0f, (float) getHeight());
            fill.closeSubPath();
            g.setGradientFill (ColourGradient (col.withAlpha (0.20f), 0.0f, area().getY(), col.withAlpha (0.02f), 0.0f, (float) getHeight(), false));
            g.fillPath (fill);
        }
        g.setColour (Colours::black.withAlpha (n > 0 ? 0.35f : 0.15f));
        g.strokePath (p, PathStrokeType (n > 0 ? 3.2f : 2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (n > 0 ? col : col.withAlpha (0.4f));
        g.strokePath (p, PathStrokeType (n > 0 ? 1.8f : 1.2f, PathStrokeType::curved, PathStrokeType::rounded));

        for (int i = 0; i < n; ++i)
        {
            auto pt = pointPos (*param, i);
            if (pt.x < -6 || pt.x > getWidth() + 6) continue;
            bool hot = i == dragIndex || i == hoverIndex;
            const float rad = hot ? 4.5f : 3.5f;
            g.setColour (Colours::black.withAlpha (0.5f)); g.fillEllipse (pt.x - rad - 1.0f, pt.y - rad - 1.0f, rad * 2 + 2.0f, rad * 2 + 2.0f);
            g.setColour (hot ? Colours::white : col);
            g.fillEllipse (pt.x - rad, pt.y - rad, rad * 2, rad * 2);
            g.setColour (Colours::white.withAlpha (hot ? 1.0f : 0.8f));
            g.drawEllipse (pt.x - rad, pt.y - rad, rad * 2, rad * 2, 1.0f);
        }

        // the values at the points (Logic: "-20,7", "0.67")
        g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        float lastLabelEnd = -1.0e9f;
        for (int i = 0; i < n; ++i)
        {
            auto pt = pointPos (*param, i);
            if (pt.x < -40 || pt.x > getWidth() + 4 || i == dragIndex) continue;
            auto txt = param->valueToString (curve.getPointValue (i)).trim();
            if (isVolume) txt = txt.upToFirstOccurrenceOf (" ", false, false);         // "-20.7" (the lane says it is dB)
            if (txt.containsChar ('.') && txt.fromFirstOccurrenceOf (".", false, false).length() > 1)
                txt = String (txt.getDoubleValue(), 1);
            auto w = (float) GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.0f), Font::bold), txt) + 6.0f;
            if (pt.x + 3.0f < lastLabelEnd) continue;                                  // (no labels on top of each other)
            lastLabelEnd = pt.x + 3.0f + w;
            auto below = pt.y < area().getCentreY();
            auto box = Rectangle<float> (pt.x + 3.0f, below ? pt.y + 4.0f : pt.y - 18.0f, 80.0f, 14.0f);
            g.setColour (Colours::black.withAlpha (0.55f)); g.drawText (txt, box.translated (1.0f, 1.0f), Justification::centredLeft, false);
            g.setColour (col); g.drawText (txt, box, Justification::centredLeft, false);
        }
        g.setFont (FontOptions (UI::fs (10.0f)));
        g.setColour (c.text3);
        if (n == 0)
            g.drawText ("Click to add automation points for " + Automation::displayName (*param), getLocalBounds().reduced (8, 4), Justification::topLeft);
        if (dragIndex >= 0)
        {
            auto pt = pointPos (*param, dragIndex);
            auto txt = param->valueToString (curve.getPointValue (dragIndex));
            auto box = Rectangle<float> (pt.x + 8.0f, jlimit (2.0f, (float) getHeight() - 18.0f, pt.y - 8.0f), 70.0f, 16.0f);
            UI::glass (g, box, 8.0f, c.bg2.withAlpha (0.92f), 0.8f);
            g.setColour (c.text);
            g.drawText (txt, box, Justification::centred);
        }
    }

    // (307) the user's mouse actions for the automation line
    int autoSpecial = 0;
    void mouseDown (const MouseEvent& e0) override
    {
        auto r = MouseActions::resolve ("automation", e0.mods);
        autoSpecial = r.special;
        if (autoSpecial == MouseActions::nothing) { dragIndex = -1; return; }
        mouseDownStd (MouseActions::withMods (e0, r.mods));
        if (dragIndex >= 0 || rangeMode != RangeMode::none)
            HeldDrag::begin (*this, [this]              // (2026-12-26, control-11) Esc: the line as it was at the press
            {
                if (rangeMode == RangeMode::draw) dropMarquee (project.getEdit(), view);
                else if (dragIndex >= 0 || ! rangeIndex.empty()) project.getEdit().getUndoManager().undoCurrentTransactionOnly();
                rangeMode = RangeMode::none; rangeIndex.clear(); rangeValue.clear(); rangeParam = nullptr; dragIndex = -1; repaint();
            });
    }

    void mouseDownStd (const MouseEvent& e)
    {
        auto* param = Automation::current (*track);
        if (param == nullptr) return;
        auto& curve = param->getCurve();
        auto& um = project.getEdit().getUndoManager();
        um.beginNewTransaction ("Automation");
        project.selectTrack (track.get());

        auto hit = pointAt (*param, e.position);
        if (e.mods.isPopupMenu())
        {
            if (hit >= 0) { showPointMenu (*param, hit); return; }       // (2026-12-26, arrange-38: it deleted the point at once)
            // on a line between two points: its shape is in the menu
            int seg = -1;
            const double sec = view.xToSec (e.x);
            for (int i = 0; i + 1 < curve.getNumPoints(); ++i)
                if (sec >= curve.getPointTime (i).inSeconds() && sec < curve.getPointTime (i + 1).inSeconds()) { seg = i; break; }
            showMenu (*param, seg);
            return;
        }
        if (hit >= 0 && e.mods.isAltDown()) { curve.removePoint (hit, &um); repaint(); return; }

        // (2026-12-26, arrange-38) Option + drag beside the points: a time range on this line; a drag of the line inside a range moves all its points up / down
        rangeMode = RangeMode::none; rangeIndex.clear(); rangeValue.clear();
        view.press (e.position.x);
        if (hit < 0 && e.mods.isAltDown()) { rangeMode = RangeMode::draw; dropMarquee (project.getEdit(), view); dragIndex = -1; return; }
        if (hit < 0 && view.hasMarquee() && view.marqueeTracks.count (track->itemID) != 0)
        {
            const double sec = view.xToSec (e.x);
            if (sec >= view.marqueeStart && sec <= view.marqueeEnd) { rangeMode = RangeMode::move; rangeParam = param; dragIndex = -1; return; }     // (without a drag: a point, on the release)
        }
        if (view.marqueeAuto) dropMarquee (project.getEdit(), view);
        dragIndex = hit < 0 ? addPointAt (*param, e.x, e.position.y) : hit;
        grab = hit < 0 ? Point<float>() : pointPos (*param, hit) - e.position;
        timeToo = false;
        repaint();
    }
    bool timeToo = false;
    Point<float> grab;          // (2026-12-26, control-13) a point is moved from where it is; it jumped to the mouse, also with a click alone

    int addPointAt (te::AutomatableParameter& param, int x, float y)
    {
        auto& um = project.getEdit().getUndoManager();
        auto& curve = param.getCurve();
        if (curve.getNumPoints() == 0)
            curve.addPoint (te::TimePosition(), param.getCurrentValue(), 0.0f, &um);   // hold the current value up to here
        return curve.addPoint (timeAt (x), yToValue (param, y), 0.0f, &um);
    }

    void rangeDrag (const MouseEvent& e0)
    {
        const auto e = view.edgeScrolled (e0, *this, rangeMode == RangeMode::draw, false);
        if (e.getDistanceFromDragStart() < 3 && rangeIndex.empty()) return;
        auto* param = Automation::current (*track);
        if (param == nullptr) return;
        if (rangeMode == RangeMode::draw)
        {
            const double a = timeAt (roundToInt (view.pressX())).inSeconds(), b = timeAt (e.x).inSeconds();
            view.marqueeStart = jmin (a, b); view.marqueeEnd = jmax (a, b);
            view.marqueeTracks = { track->itemID };
            view.marqueeAuto = true;
            if (auto* lane = getParentComponent()) lane->repaint();
            return;
        }
        if (param != rangeParam) return;
        auto& um = project.getEdit().getUndoManager();
        auto& curve = param->getCurve();
        if (rangeIndex.empty())
        {
            if (curve.getNumPoints() == 0) curve.addPoint (te::TimePosition(), param->getCurrentValue(), 0.0f, &um);
            AutoRange::pin (*param, view.marqueeStart, view.marqueeEnd, &um);
            rangeIndex = AutoRange::inside (*param, view.marqueeStart, view.marqueeEnd);
            for (int i : rangeIndex) rangeValue.push_back (param->valueRange.convertTo0to1 (param->getValueRange().clipValue (curve.getPointValue (i))));
        }
        const float d = (e.mouseDownPosition.y - e.position.y) / (float) jmax (1, area().getHeight());
        for (size_t i = 0; i < rangeIndex.size(); ++i)
            if (rangeIndex[i] < curve.getNumPoints()) curve.setPointValue (rangeIndex[i], param->valueRange.convertFrom0to1 (jlimit (0.0f, 1.0f, rangeValue[i] + d)), &um);
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (rangeMode != RangeMode::none) { rangeDrag (e); return; }
        if (dragIndex < 0 || ! reallyDragged (e)) return;
        auto* param = Automation::current (*track);
        if (param == nullptr) return;
        auto& curve = param->getCurve();
        timeToo = timeToo || std::abs (e.getDistanceFromDragStartX()) >= 4;       // (straight up or down: the value only, the time does not go onto the grid)
        auto t = timeToo ? timeAt (roundToInt (e.position.x + grab.x)) : curve.getPointTime (dragIndex);
        auto v = yToValue (*param, e.position.y + grab.y);
        if (MouseActions::resolve ("automation", e.mods).mods.isShiftDown())     // shift = value only
            t = curve.getPointTime (dragIndex);
        if (autoSpecial == MouseActions::timeOnly)        // (307) time only: the value stays
            v = curve.getPointValue (dragIndex);
        dragIndex = curve.movePoint (*param, dragIndex, t, v, false, &project.getEdit().getUndoManager());
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        HeldDrag::end();
        if (rangeMode == RangeMode::move && rangeIndex.empty())
            if (auto* param = Automation::current (*track); param != nullptr && param == rangeParam) addPointAt (*param, e.getMouseDownX(), e.mouseDownPosition.y);
        rangeMode = RangeMode::none; rangeIndex.clear(); rangeValue.clear(); rangeParam = nullptr;
        dragIndex = -1; repaint();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (auto* param = Automation::current (*track))
        {
            auto hit = pointAt (*param, e.position);
            if (hit >= 0) { param->getCurve().removePoint (hit, &project.getEdit().getUndoManager()); dragIndex = -1; repaint(); }
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        if (auto* param = Automation::current (*track))
        {
            auto h = pointAt (*param, e.position);
            if (h != hoverIndex) { hoverIndex = h; repaint(); }
            setMouseCursor (h >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::CrosshairCursor);
        }
    }

    void mouseExit (const MouseEvent&) override { hoverIndex = -1; repaint(); }

private:
    Project& project;
    ArrangeView& view;
    te::Track::Ptr track;
    int dragIndex = -1, hoverIndex = -1;
    // (arrange-38) what a drag beside the points does; the points of the range and their values (0 .. 1) when the drag began
    enum class RangeMode { none, draw, move } rangeMode = RangeMode::none;
    te::AutomatableParameter* rangeParam = nullptr;       // (compared only, never used through)
    std::vector<int> rangeIndex;
    std::vector<float> rangeValue;
    int lastPoints = -1;
    int64 lastHash = 0;
    te::AutomatableParameter* lastParam = nullptr;
    float lastValue = 0;

    Rectangle<int> area() const { return getLocalBounds().reduced (0, 6); }

    float valueToY (te::AutomatableParameter& p, float v) const
    {
        auto norm = p.valueRange.convertTo0to1 (jlimit (p.valueRange.start, p.valueRange.end, v));
        auto a = area();
        return (float) a.getBottom() - norm * (float) a.getHeight();
    }

    float yToValue (te::AutomatableParameter& p, float y) const
    {
        auto a = area();
        auto norm = jlimit (0.0f, 1.0f, ((float) a.getBottom() - y) / (float) a.getHeight());
        return p.valueRange.convertFrom0to1 (norm);
    }

    te::TimePosition timeAt (int x) const
    {
        auto s = jmax (0.0, view.xToSec (x));
        if (view.snap && ! MouseActions::resolve ("automation", ModifierKeys::getCurrentModifiers()).mods.isCommandDown())
        {
            auto& ts = project.getEdit().tempoSequence;
            auto b = ts.toBeats (te::TimePosition::fromSeconds (s)).inBeats();
            auto g = jmax (0.0625, view.gridBeats * 0.25);       // automation snaps 4x finer than the grid
            s = ts.toTime (te::BeatPosition::fromBeats (ArrangeView::nearestLine (ts, b, g))).inSeconds();       // (2026-12-26, arrange-11)
        }
        return te::TimePosition::fromSeconds (s);
    }

    Point<float> pointPos (te::AutomatableParameter& p, int i) const
    {
        auto& c = p.getCurve();
        return { (float) view.secToX (c.getPointTime (i).inSeconds()), valueToY (p, c.getPointValue (i)) };
    }

    int pointAt (te::AutomatableParameter& p, Point<float> pos) const
    {
        for (int i = p.getCurve().getNumPoints(); --i >= 0;)
            if (pointPos (p, i).getDistanceFrom (pos) < 7.0f) return i;
        return -1;
    }

public:
    // (302) the shape of a segment: the bend is stored on the point the segment starts from (te::AutomationCurve
    // curve value, -1..1: below 0 the value moves fast at the start, above 0 fast at the end). An S-curve is two
    // bends with a point in the middle (slow - fast - slow).
    enum class Shape { linear, fastStart, fastEnd, sCurve, step };

    static void setSegmentShape (te::AutomationCurve& c, int seg, Shape s, UndoManager* um)
    {
        if (seg < 0 || seg + 1 >= c.getNumPoints()) return;
        const double t1 = c.getPointTime (seg).inSeconds(), t2 = c.getPointTime (seg + 1).inSeconds();
        const float v1 = c.getPointValue (seg), v2 = c.getPointValue (seg + 1);
        switch (s)
        {
            case Shape::linear:    c.setCurveValue (seg, 0.0f, um); break;
            case Shape::fastStart: c.setCurveValue (seg, -0.5f, um); break;
            case Shape::fastEnd:   c.setCurveValue (seg, 0.5f, um); break;
            case Shape::sCurve:
            {
                if (t2 - t1 < 0.004) { c.setCurveValue (seg, 0.0f, um); break; }
                c.setCurveValue (seg, 0.5f, um);                                   // slow start
                auto mid = c.addPoint (te::TimePosition::fromSeconds (0.5 * (t1 + t2)), 0.5f * (v1 + v2), -0.5f, um);   // then slow end
                ignoreUnused (mid);
                break;
            }
            case Shape::step:
                c.setCurveValue (seg, 0.0f, um);
                if (t2 - t1 > 0.002) c.addPoint (te::TimePosition::fromSeconds (t2 - 0.001), v1, 0.0f, um);
                break;
        }
    }
private:
    // (2026-12-26, arrange-38) a point's own menu: its value typed in, or away with it
    void showPointMenu (te::AutomatableParameter& param, int index)
    {
        te::AutomatableParameter::Ptr p (&param);
        const auto time = param.getCurve().getPointTime (index);
        Component::SafePointer<AutomationLane> safe (this);
        // (the point is found again by its time: the curve can have changed while the menu or the window was open)
        auto find = [safe, p, time] { if (safe != nullptr && Automation::current (*safe->track) == p.get()) for (int i = 0; i < p->getCurve().getNumPoints(); ++i) if (p->getCurve().getPointTime (i) == time) return i; return -1; };
        PopupMenu m;
        m.addSectionHeader (Automation::displayName (param) + ": " + param.valueToString (param.getCurve().getPointValue (index)).trim());
        m.addItem (String (CharPointer_UTF8 ("Value\xe2\x80\xa6")), [safe, p, find]
        {
            const int i = find();
            if (i < 0) return;
            auto* w = new AlertWindow (Automation::displayName (*p), "The value of this point", MessageBoxIconType::NoIcon);
            w->addTextEditor ("value", p->valueToString (p->getCurve().getPointValue (i)).trim());
            w->addButton ("OK", 1, KeyPress (KeyPress::returnKey)); w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
            w->enterModalState (true, ModalCallbackFunction::create ([safe, p, find, w] (int r)
            {
                const int k = find();
                const auto text = w->getTextEditorContents ("value").trim();
                if (r != 1 || k < 0 || text.isEmpty()) return;
                auto& um = safe->project.getEdit().getUndoManager();
                um.beginNewTransaction ("Automation value");
                p->getCurve().setPointValue (k, p->getValueRange().clipValue (p->stringToValue (text)), &um);
                safe->repaint();
            }), true);
        });
        m.addItem ("Delete", [safe, p, find]
        {
            const int i = find();
            if (i < 0) return;
            auto& um = safe->project.getEdit().getUndoManager();
            um.beginNewTransaction ("Delete automation point");
            p->getCurve().removePoint (i, &um);
            safe->repaint();
        });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }
    void showMenu (te::AutomatableParameter& param, int segment = -1)
    {
        PopupMenu m;
        auto* pp = &param;
        if (segment >= 0)
        {
            const float cv = param.getCurve().getPointCurve (segment);
            auto shapeItem = [&] (const String& name, Shape s, bool ticked)
            {
                m.addItem (name, true, ticked, [this, pp, segment, s]
                {
                    auto& um = project.getEdit().getUndoManager();
                    um.beginNewTransaction ("Automation shape");
                    setSegmentShape (pp->getCurve(), segment, s, &um);
                    repaint();
                });
            };
            m.addSectionHeader ("This segment");
            shapeItem ("Straight", Shape::linear, cv == 0.0f);
            shapeItem ("Fast start", Shape::fastStart, cv < 0.0f);
            shapeItem ("Fast end", Shape::fastEnd, cv > 0.0f);
            shapeItem ("S-curve (slow - fast - slow)", Shape::sCurve, false);
            shapeItem ("Step (hold, then jump)", Shape::step, false);
            m.addSeparator();
        }
        m.addItem ("Clear automation of " + Automation::displayName (param), param.hasAutomationPoints(), false,
                   [this, pp] { pp->getCurve().clear (&project.getEdit().getUndoManager()); repaint(); });
        m.addItem ("Steps: hold each value until the next point", param.getCurve().getNumPoints() > 1, false, [this, pp]
        {
            // a stepped line: one extra point 1 ms before every point, at the previous value
            auto& c = pp->getCurve();
            auto& um = project.getEdit().getUndoManager();
            um.beginNewTransaction ("Automation steps");
            std::vector<std::pair<double, float>> pts;
            for (int i = 0; i < c.getNumPoints(); ++i) pts.push_back ({ c.getPointTime (i).inSeconds(), c.getPointValue (i) });
            for (size_t i = 1; i < pts.size(); ++i)
            {
                auto t = pts[i].first - 0.001;
                if (t <= pts[i - 1].first + 1.0e-4 || std::abs (pts[i].second - pts[i - 1].second) < 1.0e-6) continue;
                c.addPoint (te::TimePosition::fromSeconds (t), pts[i - 1].second, 0.0f, &um);
            }
            repaint();
        });
        m.addItem ("Smooth: remove the step points", param.getCurve().getNumPoints() > 2, false, [this, pp]
        {
            auto& c = pp->getCurve();
            auto& um = project.getEdit().getUndoManager();
            um.beginNewTransaction ("Automation smooth");
            for (int i = c.getNumPoints() - 1; --i >= 1;)
                if (c.getPointTime (i + 1).inSeconds() - c.getPointTime (i).inSeconds() < 0.0015) c.removePoint (i, &um);
            repaint();
        });
        m.addItem ("Hide automation lane", [this] { Automation::setShown (*track, false); view.changed(); });
        m.showMenuAsync ({});
    }

    void timerCallback() override
    {
        // follow playback / external changes cheaply
        if (auto* param = Automation::current (*track))
        {
            auto n = param->getCurve().getNumPoints();
            auto v = param->getCurrentValue();
            // (2026-12-26, arrange-44) the points themselves too: an Undo of a moved point left the old line on the screen
            const auto hash = UI::treeHash (param->getCurve().state);
            if (param != lastParam || n != lastPoints || hash != lastHash || (n == 0 && v != lastValue))
            { lastParam = param; lastPoints = n; lastHash = hash; lastValue = v; repaint(); }
        }
    }
};

//==============================================================================
// Take (clip) envelopes: Vol / Pan / Pitch drawn over the clip and moving with it.
// They are clip-owned curves that modulate the track's own controls only while
// this clip plays: Vol = scale of the track volume, Pan = offset of the track pan,
// Pitch = a "Take Pitch" shifter added to the track on first use.
namespace Take
{
    inline const Identifier envID ("maxTakeEnv");
    enum class Kind { none, vol, pan, pitch };

    inline Kind shown (const te::Clip& c)
    {
        auto s = c.state.getProperty (envID).toString();
        return s == "vol" ? Kind::vol : s == "pan" ? Kind::pan : s == "pitch" ? Kind::pitch : Kind::none;
    }

    inline void show (te::Clip& c, Kind k)
    {
        c.state.setProperty (envID, k == Kind::vol ? "vol" : k == Kind::pan ? "pan" : k == Kind::pitch ? "pitch" : "", nullptr);
    }

    inline String nameOf (Kind k) { return k == Kind::vol ? "Take Volume" : k == Kind::pan ? "Take Pan" : k == Kind::pitch ? "Take Pitch" : String(); }

    inline te::CurveModifierType typeOf (Kind k)
    {
        return k == Kind::vol ? te::CurveModifierType::scale
             : k == Kind::pan ? te::CurveModifierType::relative
                              : te::CurveModifierType::absolute;
    }

    inline te::AutomatableParameter* paramFor (te::Clip& c, Kind k, bool create)
    {
        auto at = dynamic_cast<te::AudioTrack*> (c.getTrack());
        if (at == nullptr) return nullptr;
        if (k == Kind::vol || k == Kind::pan)
            if (auto vp = at->getVolumePlugin())
                return k == Kind::vol ? vp->volParam.get() : vp->panParam.get();
        if (k == Kind::pitch)
        {
            for (auto p : at->pluginList)
                if (auto ps = dynamic_cast<te::PitchShiftPlugin*> (p))
                    if (p->state.getProperty ("maxTakePitch", false)) return ps->semitones.get();
            if (! create) return nullptr;
            if (auto p = at->edit.getPluginCache().createNewPlugin (te::PitchShiftPlugin::xmlTypeName, {}))
            {
                p->state.setProperty ("maxTakePitch", true, nullptr);
                at->pluginList.insertPlugin (p, 0, nullptr);
                if (auto ps = dynamic_cast<te::PitchShiftPlugin*> (p.get())) return ps->semitones.get();
            }
        }
        return nullptr;
    }

    inline te::AutomationCurveModifier::Ptr modifierFor (te::Clip& c, Kind k, bool create)
    {
        auto* param = paramFor (c, k, create);
        if (param == nullptr) return {};
        auto* list = c.getAutomationCurveList (create);
        if (list == nullptr) return {};
        auto* owner = dynamic_cast<te::EditItem*> (&param->automatableEditElement);
        for (auto m : list->getItems())
            if (m->getDestID().paramID == param->paramID && owner != nullptr && m->getDestID().automatableEditItemID == owner->itemID)
                return m;
        return create ? list->addCurve (*param) : nullptr;
    }

    // (2026-12-26, app-2-2) the line a clip has ("Take Volume"), or nothing: Glue and Merge to stereo would lose it
    inline String lineOf (te::Clip& c)
    {
        for (auto k : { Kind::vol, Kind::pan, Kind::pitch })
            if (auto m = modifierFor (c, k, false); m != nullptr && m->getCurve (typeOf (k)).curve.getNumPoints() > 0) return nameOf (k);
        return {};
    }

    // default (no points) value, normalised 0..1 for drawing
    inline float neutral (Kind k) { return k == Kind::vol ? 1.0f : 0.5f; }
}
