#pragma once
// (2026-12-26, big test 2, "control") the same hand movement means the same thing everywhere: the wheel, a fine drag, a drag that can be
// given up with Esc, and where the keyboard goes after a click. Included by Common.h.

// The wheel and the trackpad. A trackpad sends 60 - 120 tiny moves a second and goes on by itself after the fingers left (momentum), a mouse
// wheel a few big ones: whatever is counted in whole pixels or steps keeps the rest for the next move (slow swipes did nothing, fast ones flew)
namespace Wheel
{
    inline float amount (const MouseWheelDetails& w) { return std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY; }

    // (2026-12-26, user) over a knob or a fader: how far up (+). The one rule, the same as the program's own sliders have: fingers up = up,
    // also with natural scrolling (our plug-ins' knobs went the other way there)
    inline float turn (const MouseWheelDetails& w) { return (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY) * (w.isReversed ? -1.0f : 1.0f); }

    struct Pixels       // d x perUnit in whole pixels
    {
        double rest = 0.0;
        int take (double d)
        {
            if (d * rest < 0.0) rest = 0.0;               // (turned round)
            rest += d;
            const int n = (int) rest;
            rest -= n;
            return n;
        }
    };

    struct Steps        // a stepped knob, a list: one step a notch, on a trackpad one per about 15 px of the fingers' way; momentum turns nothing
    {
        double rest = 0.0;
        uint32 last = 0;
        int take (const MouseWheelDetails& w) { return take (w, amount (w)); }              // a list
        int turn (const MouseWheelDetails& w) { return take (w, Wheel::turn (w)); }         // a stepped knob
        int take (const MouseWheelDetails& w, float d)
        {
            if (d == 0.0f || w.isInertial) return 0;
            if (! w.isSmooth) return d > 0.0f ? 1 : -1;
            const auto now = Time::getMillisecondCounter();
            if (now - last > 400 || d * rest < 0.0) rest = 0.0;
            last = now;
            rest += d / 0.03;
            const int n = (int) rest;
            rest -= n;
            return n;
        }
    };

    // One swipe is one thing from its first move to the end of its momentum: Cmd or Option pressed while the page still rolls zoomed (Cmd+Z right
    // after a swipe), and a swipe down drifted sideways
    struct Swipe
    {
        ModifierKeys mods;
        bool vertical = true;
        void next (const MouseEvent& e, const MouseWheelDetails& w)
        {
            const auto now = Time::getMillisecondCounter();
            const bool fresh = now - last > 150 || (wasInertial && ! w.isInertial);
            last = now; wasInertial = w.isInertial;
            if (! w.isInertial) mods = e.mods;
            const float x = std::abs (w.deltaX), y = std::abs (w.deltaY);
            if (x == y) return;
            if (fresh || ! w.isSmooth) vertical = y > x;
            else if (vertical ? x > 2.0f * y : y > 2.0f * x) vertical = ! vertical;      // (the hand really turned)
        }
        float along (const MouseWheelDetails& w) const { return vertical ? w.deltaY : w.deltaX; }
    private:
        uint32 last = 0;
        bool wasInertial = false;
    };
}

// How far up (+) a knob's drag has gone, Shift = a fifth of the way. Counted move by move: Shift pressed or let go in the middle of a drag goes on
// from the value it has (it was counted from the press, so the value jumped). One mouse, one drag at a time
struct FineDrag
{
    static float up (const MouseEvent& e, float fine = 0.2f)    { return at (e, fine).y; }
    static float right (const MouseEvent& e, float fine = 0.2f) { return at (e, fine).x; }
private:
    static Point<float> at (const MouseEvent& e, float fine)
    {
        static Point<float> last, sum; static int64 press = 0; static const Component* who = nullptr;
        if (e.mouseDownTime.toMilliseconds() != press || who != e.eventComponent)
        { press = e.mouseDownTime.toMilliseconds(); who = e.eventComponent; last = e.mouseDownPosition; sum = {}; }
        const auto d = e.position - last;
        last = e.position;
        const float k = e.mods.isShiftDown() ? fine : 1.0f;
        sum += { d.x * k, -d.y * k };
        return sum;
    }
};

// the mouse has gone at least 4 px since the press (it stays so when it comes back): a click with a shaking hand moves nothing
inline bool reallyDragged (const MouseEvent& e) { return e.source.hasMovedSignificantlySincePressed() || e.getDistanceFromDragStart() >= 4; }

// The drag under way (a clip, a range, notes, a section ...): Esc gives it up and puts everything back; until the mouse is let go, no command
// changes the project under it (Undo or Delete in the middle of a drag)
struct HeldDrag
{
    static void begin (Component& c, std::function<void()> giveUp) { owner() = &c; cancel() = std::move (giveUp); }
    static void end()    { owner() = nullptr; cancel() = nullptr; }
    static bool active()
    {
        if (owner() == nullptr || ! cancel()) return false;
        if (ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()) return true;
        end(); return false;            // (its mouse-up never came: the component was hidden)
    }
    static bool escape()
    {
        if (! active()) return false;
        auto f = std::move (cancel());
        end();
        f();
        return true;
    }
private:
    static Component::SafePointer<Component>& owner() { static Component::SafePointer<Component> p; return p; }
    static std::function<void()>& cancel() { static std::function<void()> f; return f; }
};

// (control-25) one turn of a controller's knob or one move of its fader is one named undo step: without it the moves went into the step before,
// so Undo after a fader move also took back the split made before it
struct ControllerStep
{
    static void next (UndoManager& um, int64 what, const String& name)
    {
        static int64 last = 0; static uint32 at = 0;
        const auto now = Time::getMillisecondCounter();
        if (what != last || now - at > 700) um.beginNewTransaction (name);
        last = what; at = now;
    }
};

// (control-29) mute and solo as an undo step: the engine's own setMute / setSolo write past the undo manager, so Cmd+Z after M left the mute and took
// back whatever was done before it
struct TrackSwitch
{
    static void set (te::Track& t, const Identifier& what, bool on) { t.state.setProperty (what, on, &t.edit.getUndoManager()); }
    static void mute (te::Track& t, bool on) { t.edit.getUndoManager().beginNewTransaction (on ? "Mute" : "Unmute"); set (t, te::IDs::mute, on); }
    static void solo (te::Track& t, bool on) { t.edit.getUndoManager().beginNewTransaction (on ? "Solo" : "Unsolo"); set (t, te::IDs::solo, on); }
};

// Where the keyboard goes after a click. A button or a menu box that was clicked kept it: Return pressed it again (a click in an empty lane gave it to
// the first M in the window - Return muted that track instead of going to the start), the arrows turned the box or scrolled a panel. In the main
// window and the mixer's the keyboard goes back to the window (or the editor) the thing sits in; lists and text fields keep it
struct KeyHome : public FocusChangeListener
{
    std::function<Component* (Component&)> homeOf;       // nullptr: leave it (another window, a dialog)
    KeyHome()           { Desktop::getInstance().addFocusChangeListener (this); }
    ~KeyHome() override { Desktop::getInstance().removeFocusChangeListener (this); }
    void globalFocusChanged (Component* c) override
    {
        if (c == nullptr || homeOf == nullptr) return;
        auto* box = dynamic_cast<ComboBox*> (c);
        if (dynamic_cast<Button*> (c) == nullptr && (box == nullptr || box->isTextEditable()) && dynamic_cast<Viewport*> (c) == nullptr) return;
        if (c->findParentComponentOfClass<CallOutBox>() != nullptr || c->findParentComponentOfClass<AlertWindow>() != nullptr) return;
        if (auto* h = homeOf (*c); h != nullptr && h != c) h->grabKeyboardFocus();
    }
};
