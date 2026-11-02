#pragma once
#include "Project.h"

//==============================================================================
// Automation helpers: every track can show one automation lane under its clips.
// The shown parameter is stored on the track (survives save / reopen).
namespace Automation
{
    inline const Identifier shownID ("maxAutoShown"), paramID ("maxAutoParam");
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
            if (dynamic_cast<te::VolumeAndPanPlugin*> (plug) != nullptr) out.add (p);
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
        return all.isEmpty() ? nullptr : all.getFirst();     // default: volume
    }

    inline String displayName (te::AutomatableParameter& p)
    {
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr)
            return p.getParameterName();                        // "Volume", "Pan"
        return p.getPluginAndParamName();
    }

    inline bool hasAnyAutomation (te::Track& t)
    {
        for (auto p : paramsFor (t)) if (p->hasAutomationPoints()) return true;
        return false;
    }
}

//==============================================================================
// Remembers the plugin parameter the user touched last (a knob in a plugin window,
// Smart Controls, a fader...), for "Automate last touched parameter".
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
//  ⌥-click/double-click a point = delete   right-click = lane menu
class AutomationLane : public Component, private Timer
{
public:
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
        auto col = TrackHelpers::colourOf (*track).brighter (0.25f);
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
        g.setColour (n > 0 ? col : col.withAlpha (0.35f));
        g.strokePath (p, PathStrokeType (n > 0 ? 1.8f : 1.2f));

        if (n > 0)
        {
            Path fill (p);
            fill.lineTo ((float) getWidth(), (float) getHeight());
            fill.lineTo (0.0f, (float) getHeight());
            fill.closeSubPath();
            g.setColour (col.withAlpha (0.10f));
            g.fillPath (fill);
        }

        for (int i = 0; i < n; ++i)
        {
            auto pt = pointPos (*param, i);
            if (pt.x < -6 || pt.x > getWidth() + 6) continue;
            bool hot = i == dragIndex || i == hoverIndex;
            g.setColour (hot ? Colours::white : col);
            g.fillEllipse (pt.x - 4.0f, pt.y - 4.0f, 8.0f, 8.0f);
            g.setColour (c.bg0);
            g.drawEllipse (pt.x - 4.0f, pt.y - 4.0f, 8.0f, 8.0f, 1.0f);
        }

        g.setFont (FontOptions (10.0f));
        g.setColour (c.text3);
        if (n == 0)
            g.drawText ("Click to add automation points for " + Automation::displayName (*param), getLocalBounds().reduced (8, 4), Justification::topLeft);
        if (dragIndex >= 0)
        {
            auto pt = pointPos (*param, dragIndex);
            auto txt = param->valueToString (curve.getPointValue (dragIndex));
            g.setColour (c.bg2.withAlpha (0.9f));
            auto box = Rectangle<float> (pt.x + 8.0f, jlimit (2.0f, (float) getHeight() - 18.0f, pt.y - 8.0f), 70.0f, 16.0f);
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (c.text);
            g.drawText (txt, box, Justification::centred);
        }
    }

    void mouseDown (const MouseEvent& e) override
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
            if (hit >= 0) { curve.removePoint (hit, &um); repaint(); return; }
            showMenu (*param);
            return;
        }
        if (hit >= 0 && e.mods.isAltDown()) { curve.removePoint (hit, &um); repaint(); return; }

        if (hit < 0)
        {
            auto t = timeAt (e.x);
            auto v = yToValue (*param, e.position.y);
            if (curve.getNumPoints() == 0)
                curve.addPoint (te::TimePosition(), param->getCurrentValue(), 0.0f, &um);   // hold the current value up to here
            hit = curve.addPoint (t, v, 0.0f, &um);
        }
        dragIndex = hit;
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (dragIndex < 0) return;
        auto* param = Automation::current (*track);
        if (param == nullptr) return;
        auto& curve = param->getCurve();
        auto t = timeAt (e.x);
        auto v = yToValue (*param, e.position.y);
        if (e.mods.isShiftDown())                         // shift = value only
            t = curve.getPointTime (dragIndex);
        dragIndex = curve.movePoint (*param, dragIndex, t, v, false, &project.getEdit().getUndoManager());
        repaint();
    }

    void mouseUp (const MouseEvent&) override { dragIndex = -1; repaint(); }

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
    int lastPoints = -1;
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
        if (view.snap && ! ModifierKeys::getCurrentModifiers().isCommandDown())
        {
            auto& ts = project.getEdit().tempoSequence;
            auto b = ts.toBeats (te::TimePosition::fromSeconds (s)).inBeats();
            auto g = jmax (0.0625, view.gridBeats * 0.25);       // automation snaps 4x finer than the grid
            s = ts.toTime (te::BeatPosition::fromBeats (std::round (b / g) * g)).inSeconds();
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

    void showMenu (te::AutomatableParameter& param)
    {
        PopupMenu m;
        auto* pp = &param;
        m.addItem ("Clear automation of " + Automation::displayName (param), param.hasAutomationPoints(), false,
                   [this, pp] { pp->getCurve().clear (&project.getEdit().getUndoManager()); repaint(); });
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
            if (param != lastParam || n != lastPoints || (n == 0 && v != lastValue))
            { lastParam = param; lastPoints = n; lastValue = v; repaint(); }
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

    inline String nameOf (Kind k) { return k == Kind::vol ? "Take Vol" : k == Kind::pan ? "Take Pan" : k == Kind::pitch ? "Take Pitch" : String(); }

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

    // default (no points) value, normalised 0..1 for drawing
    inline float neutral (Kind k) { return k == Kind::vol ? 1.0f : 0.5f; }
}
