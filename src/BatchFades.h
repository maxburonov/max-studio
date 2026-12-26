#pragma once
#include "Project.h"

//==============================================================================
// (303) Item > Batch Fades... (design/303_batch_fades.png): fades for every selected audio clip at once.
// Per track, the selected clips in time order: a clip edge with no selected neighbour touching it gets the fade in /
// fade out; two selected clips that touch or overlap get a crossfade - Equal power (each side follows a quarter sine,
// for different material: the level holds through the joint) or Equal gain (straight lines, for the same material,
// e.g. two takes of one mic: no bump) - placed before the cut, centred on it or after it, as far as each side has audio
// to spare. "Make new" / "Change existing" choose which edges are touched. Three presets (click: use; Option-click:
// keep the current settings). One undo step.
namespace BatchFades
{
    struct Settings
    {
        double inMs = 10, crossMs = 20, outMs = 40;
        int inShape = 0, outShape = 0;      // 0 linear, 1 fast start (convex), 2 slow start (concave), 3 S-curve
        bool equalPower = true;
        int place = 1;                       // 0 before the cut, 1 centred, 2 after the cut
        bool makeNew = true, changeExisting = true;

        String toString() const
        {
            return StringArray { String (inMs), String (crossMs), String (outMs), String (inShape), String (outShape),
                                 equalPower ? "1" : "0", String (place), makeNew ? "1" : "0", changeExisting ? "1" : "0" }.joinIntoString ("|");
        }
        static Settings fromString (const String& s)
        {
            Settings r;
            auto p = StringArray::fromTokens (s, "|", {});
            if (p.size() < 9) return r;
            r.inMs = p[0].getDoubleValue(); r.crossMs = p[1].getDoubleValue(); r.outMs = p[2].getDoubleValue();
            r.inShape = jlimit (0, 3, p[3].getIntValue()); r.outShape = jlimit (0, 3, p[4].getIntValue());
            r.equalPower = p[5] == "1"; r.place = jlimit (0, 2, p[6].getIntValue());
            r.makeNew = p[7] == "1"; r.changeExisting = p[8] == "1";
            return r;
        }
    };

    inline te::AudioFadeCurve::Type typeFor (int shape)
    {
        switch (shape)
        {
            case 1:  return te::AudioFadeCurve::convex;
            case 2:  return te::AudioFadeCurve::concave;
            case 3:  return te::AudioFadeCurve::sCurve;
            default: return te::AudioFadeCurve::linear;
        }
    }
    inline StringArray shapeNames() { return { "Linear", "Fast start", "Slow start", "S-curve" }; }

    // (2026-12-26, app-2-6) where the cut is while a crossfade lies before or after it (kept on the right clip, in seconds of its content, so that
    // trimming and moving do not change it)
    inline const Identifier cutID { "maxXfadeCut" };

    // a crossfade of `length` s at the joint of two touching / overlapping clips, placed before / on / after the cut;
    // each side only runs on as far as it has audio (what one side lacks, the other gives)
    inline void crossfade (te::AudioClipBase& left, te::AudioClipBase& right, double length, int place, bool equalPower)
    {
        const auto lp = left.getPosition(), rp = right.getPosition();
        // an overlap goes back to the cut: the one kept from the last time while it lies in the overlap, else its middle
        const double lap = jmax (0.0, lp.getEnd().inSeconds() - rp.getStart().inSeconds()), content = rp.getStart().inSeconds() - rp.getOffset().inSeconds();
        double inRight = lap * 0.5;
        if (lap > 0.0 && right.state.hasProperty (cutID))
            if (const double k = content + (double) right.state.getProperty (cutID) - rp.getStart().inSeconds(); k > -1.0e-4 && k < lap + 1.0e-4) inRight = jlimit (0.0, lap, k);
        const double cut = rp.getStart().inSeconds() + inRight;
        const double leftLen = lp.getLength().inSeconds() - (lap - inRight), rightLen = rp.getLength().inSeconds() - inRight;
        if (leftLen <= 0.0 || rightLen <= 0.0 || rp.getEnd() <= lp.getEnd()) return;      // (2026-12-24) one clip wholly under the other: no joint
        const double want = jmin (length, jmin (leftLen, rightLen) * 0.9);
        const double speedL = Tools::fileRate (left);
        const double leftRoom  = jmax (0.0, left.getSourceLength().inSeconds() / speedL - lp.getOffset().inSeconds() - leftLen);   // audio after the left clip's end
        const double rightRoom = jmax (0.0, rp.getOffset().inSeconds() + inRight);                                                 // audio before the right clip's start
        double a = place == 0 ? 0.0 : place == 2 ? want : want * 0.5;     // the left clip runs on past the cut by a
        double b = want - a;                                                // the right clip starts b before the cut
        a = jmin (a, leftRoom); b = jmin (b, rightRoom);
        if (a + b < want) { const double more = want - a - b; a = jmin (leftRoom, a + more); b = jmin (rightRoom, want - a); }
        left.setLength (te::TimeDuration::fromSeconds (leftLen + a), true);
        right.setStart (te::TimePosition::fromSeconds (cut - b), true, false);
        right.state.setProperty (cutID, cut - content, &right.edit.getUndoManager());
        const double fade = a + b > 0.002 ? a + b : jmin (want * 0.5, 0.02);
        left.setFadeOut (te::TimeDuration::fromSeconds (fade));
        right.setFadeIn (te::TimeDuration::fromSeconds (fade));
        const auto t = equalPower ? te::AudioFadeCurve::convex : te::AudioFadeCurve::linear;
        left.setFadeOutType (t);
        right.setFadeInType (t);
    }

    // returns how many edges got a fade
    inline int apply (te::Edit& edit, const Array<te::AudioClipBase*>& clips, const Settings& s)
    {
        std::map<te::Track*, std::vector<te::AudioClipBase*>> byTrack;
        for (auto* c : clips) if (c != nullptr && c->getTrack() != nullptr) byTrack[c->getTrack()].push_back (c);
        int done = 0;
        auto wanted = [&s] (bool exists) { return exists ? s.changeExisting : s.makeNew; };
        for (auto& [t, v] : byTrack)
        {
            std::sort (v.begin(), v.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
            for (size_t i = 0; i < v.size(); ++i)
            {
                auto* c = v[i];
                const bool joinsLeft  = i > 0 && v[i - 1]->getPosition().getEnd().inSeconds() >= c->getPosition().getStart().inSeconds() - 0.001;
                const bool joinsRight = i + 1 < v.size() && c->getPosition().getEnd().inSeconds() >= v[i + 1]->getPosition().getStart().inSeconds() - 0.001;
                if (! joinsLeft && s.inMs > 0 && wanted (c->getFadeIn().inSeconds() > 0.0))
                {
                    c->setFadeIn (te::TimeDuration::fromSeconds (jmin (s.inMs / 1000.0, c->getPosition().getLength().inSeconds() * 0.5)));
                    c->setFadeInType (typeFor (s.inShape)); ++done;
                }
                if (! joinsRight && s.outMs > 0 && wanted (c->getFadeOut().inSeconds() > 0.0))
                {
                    c->setFadeOut (te::TimeDuration::fromSeconds (jmin (s.outMs / 1000.0, c->getPosition().getLength().inSeconds() * 0.5)));
                    c->setFadeOutType (typeFor (s.outShape)); ++done;
                }
                if (joinsRight && s.crossMs > 0)
                {
                    auto* r = v[i + 1];
                    const bool exists = c->getFadeOut().inSeconds() > 0.0 || r->getFadeIn().inSeconds() > 0.0
                                        || c->getPosition().getEnd() > r->getPosition().getStart();
                    if (wanted (exists)) { crossfade (*c, *r, s.crossMs / 1000.0, s.place, s.equalPower); ++done; }
                }
            }
        }
        ignoreUnused (edit);
        return done;
    }

    //==============================================================================
    class Dialog : public Component
    {
    public:
        Dialog (Project& p, Array<te::AudioClipBase*> c) : project (p)
        {
            for (auto* x : c) clips.add (x);
            auto st = Settings::fromString (::Settings::get().getValue ("batchFades.last"));
            setupRow (inL, inMs, inShape, "Fade in", st.inMs, shapeNames(), st.inShape);
            setupRow (xL, xMs, xSlope, "Crossfade", st.crossMs, { "Equal power", "Equal gain" }, st.equalPower ? 0 : 1);
            setupRow (outL, outMs, outShape, "Fade out", st.outMs, shapeNames(), st.outShape);
            placeL.setText ("Where the crossfade sits", dontSendNotification); addAndMakeVisible (placeL);
            const char* names[] = { "Before the cut", "Centred", "After the cut" };
            for (int i = 0; i < 3; ++i)
            {
                auto* b = placeB.add (new TextButton (names[i]));
                b->setRadioGroupId (303); b->setClickingTogglesState (true);
                b->setToggleState (i == st.place, dontSendNotification);
                addAndMakeVisible (b);
            }
            makeNewT.setButtonText ("Make new fades where there are none"); makeNewT.setToggleState (st.makeNew, dontSendNotification);
            changeT.setButtonText ("Change the fades already there");      changeT.setToggleState (st.changeExisting, dontSendNotification);
            addAndMakeVisible (makeNewT); addAndMakeVisible (changeT);
            presetL.setText ("Presets", dontSendNotification); addAndMakeVisible (presetL);
            hintL.setText (String (CharPointer_UTF8 ("click: use  \xc2\xb7  Option-click: keep these")), dontSendNotification);
            hintL.setColour (Label::textColourId, P().text3); addAndMakeVisible (hintL);
            for (int i = 0; i < 3; ++i)
            {
                auto* b = presetB.add (new TextButton (String (i + 1)));
                b->onClick = [this, i]
                {
                    const String key = "batchFades.preset." + String (i + 1);
                    if (ModifierKeys::getCurrentModifiers().isAltDown()) { ::Settings::get().setValue (key, current().toString()); hintL.setText ("Preset " + String (i + 1) + " kept", dontSendNotification); }
                    else if (auto v = ::Settings::get().getValue (key); v.isNotEmpty()) show (Settings::fromString (v));
                    else hintL.setText ("Preset " + String (i + 1) + " is empty: Option-click to keep these settings in it", dontSendNotification);
                };
                addAndMakeVisible (b);
            }
            cancelB.onClick = [this] { close(); };
            applyB.setColour (TextButton::buttonColourId, P().accent); applyB.setColour (TextButton::textColourOffId, Colours::white);      // (2026-12-26, design-17: one blue)
            applyB.onClick = [this]
            {
                auto s = current();
                ::Settings::get().setValue ("batchFades.last", s.toString());
                auto& um = project.getEdit().getUndoManager();
                um.beginNewTransaction ("Batch fades");
                Array<te::AudioClipBase*> live;
                for (auto& c : clips) if (c != nullptr) live.add (c.get());
                const int n = apply (project.getEdit(), live, s);
                if (onDone) onDone (n);
                close();
            };
            addAndMakeVisible (cancelB); addAndMakeVisible (applyB);
            setSize (520, 380);
        }

        std::function<void (int)> onDone;

        Settings current() const
        {
            Settings s;
            s.inMs = jmax (0.0, inMs.getText().getDoubleValue()); s.crossMs = jmax (0.0, xMs.getText().getDoubleValue()); s.outMs = jmax (0.0, outMs.getText().getDoubleValue());
            s.inShape = jmax (0, inShape.getSelectedItemIndex()); s.outShape = jmax (0, outShape.getSelectedItemIndex());
            s.equalPower = xSlope.getSelectedItemIndex() != 1;
            for (int i = 0; i < placeB.size(); ++i) if (placeB[i]->getToggleState()) s.place = i;
            s.makeNew = makeNewT.getToggleState(); s.changeExisting = changeT.getToggleState();
            return s;
        }

        void paint (Graphics& g) override
        {
            Glass::fillBackground (g, *this, P().bg2);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (14.0f), Font::bold));
            g.drawText ("Fades for " + String (clips.size()) + " selected clip" + (clips.size() == 1 ? "" : "s"), 20, 14, getWidth() - 40, 22, Justification::centredLeft);
            // the curves as chosen
            auto s = current();
            auto curve = [&] (Rectangle<float> r, te::AudioFadeCurve::Type t, bool in, Colour col)
            {
                Path p;
                for (int i = 0; i <= 40; ++i)
                {
                    const float x = (float) i / 40.0f;
                    const float gn = te::AudioFadeCurve::alphaToGainForType (t, in ? x : 1.0f - x);
                    const float px = r.getX() + 6 + x * (r.getWidth() - 12), py = r.getBottom() - 4 - gn * (r.getHeight() - 8);
                    if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
                }
                g.setColour (col); g.strokePath (p, PathStrokeType (2.0f));
            };
            const auto acc = P().accent2, grn = UI::vivid (Colour (0xff00c878));
            for (int row = 0; row < 3; ++row)
            {
                auto r = Rectangle<float> (404.0f, 60.0f + row * 40.0f, 96.0f, 28.0f);
                g.setColour (Colours::black.withAlpha (0.3f)); g.fillRoundedRectangle (r, 6.0f);
                if (row == 0) curve (r, typeFor (s.inShape), true, acc);
                if (row == 2) curve (r, typeFor (s.outShape), false, acc);
                if (row == 1)
                {
                    const auto t = s.equalPower ? te::AudioFadeCurve::convex : te::AudioFadeCurve::linear;
                    curve (r, t, false, acc); curve (r, t, true, grn);
                }
            }
        }

        void resized() override
        {
            for (int row = 0; row < 3; ++row)
            {
                auto* l = row == 0 ? &inL : row == 1 ? &xL : &outL;
                auto* e = row == 0 ? &inMs : row == 1 ? &xMs : &outMs;
                auto* c = row == 0 ? &inShape : row == 1 ? &xSlope : &outShape;
                const int y = 60 + row * 40;
                l->setBounds (20, y, 110, 28); e->setBounds (130, y, 90, 28); c->setBounds (232, y, 160, 28);
            }
            placeL.setBounds (20, 180, 180, 26);
            int x = 200;
            for (auto* b : placeB) { const int w = 14 + b->getButtonText().length() * 7; b->setBounds (x, 180, w, 26); x += w + 6; }
            makeNewT.setBounds (16, 222, 360, 22); changeT.setBounds (16, 248, 360, 22);
            presetL.setBounds (20, 284, 60, 26);
            for (int i = 0; i < presetB.size(); ++i) presetB[i]->setBounds (80 + i * 40, 284, 34, 26);
            hintL.setBounds (205, 284, getWidth() - 215, 26);
            cancelB.setBounds (getWidth() - 220, getHeight() - 46, 96, 30);
            applyB.setBounds (getWidth() - 116, getHeight() - 46, 96, 30);
        }

    private:
        Project& project;
        Array<te::AudioClipBase::Ptr> clips;
        Label inL, xL, outL, placeL, presetL, hintL;
        TextEditor inMs, xMs, outMs;
        ComboBox inShape, xSlope, outShape;
        OwnedArray<TextButton> placeB, presetB;
        ToggleButton makeNewT, changeT;
        TextButton cancelB { "Cancel" }, applyB { "Apply" };

        void setupRow (Label& l, TextEditor& e, ComboBox& c, const String& name, double ms, const StringArray& items, int sel)
        {
            l.setText (name, dontSendNotification); addAndMakeVisible (l);
            UI::styleField (e);
            e.setText (msText (ms), false); e.setInputRestrictions (8, "0123456789. ms");
            e.onTextChange = [this] { repaint(); };
            addAndMakeVisible (e);
            c.addItemList (items, 1); c.setSelectedItemIndex (sel, dontSendNotification);
            c.onChange = [this] { repaint(); };
            addAndMakeVisible (c);
        }
        static String msText (double ms) { return UI::tempoText (ms) + " ms"; }      // (design-9: "10 ms", a typed 2.5 stays 2.5)
        void show (const Settings& s)
        {
            inMs.setText (msText (s.inMs), false); xMs.setText (msText (s.crossMs), false); outMs.setText (msText (s.outMs), false);
            inShape.setSelectedItemIndex (s.inShape, dontSendNotification); outShape.setSelectedItemIndex (s.outShape, dontSendNotification);
            xSlope.setSelectedItemIndex (s.equalPower ? 0 : 1, dontSendNotification);
            for (int i = 0; i < placeB.size(); ++i) placeB[i]->setToggleState (i == s.place, dontSendNotification);
            makeNewT.setToggleState (s.makeNew, dontSendNotification); changeT.setToggleState (s.changeExisting, dontSendNotification);
            repaint();
        }
        void close() { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); }
    };
}
