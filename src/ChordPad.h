#pragma once
// included from Main.cpp (after Panels.h)
#include "ChordAI.h"

//==============================================================================
// Chord Pad keyboard (Window > Chord Pads, Alt+K): an on-screen keyboard for a mouse, a trackpad or a touch screen.
//   Pads     : a grid, the 12 roots across and the chord types of the chosen set down (5 = major / minor,
//              7 = maj7 / m7 / 7, Sus = sus2 / sus4, Dim = dim / m7b5 / dim7, Alt = 6 / add9 / 9). The chords of
//              the song's key are lit; a pad plays its chord (voiced around the keyboard's octave), held as long as
//              it is pressed, or until the next one with Sustain on.
//   Keys     : four octaves, click or slide across; Octave - / +.
//   Strips   : Mod (CC 1, stays) and Pitch (bend, springs back), Velocity.
// Everything goes to the selected track, as if it were played on a MIDI keyboard (it records the same way).
namespace ChordPad
{
    struct Type { const char* suffix; std::vector<int> iv; };
    inline const std::vector<std::vector<Type>>& sets()
    {
        static const std::vector<std::vector<Type>> s {
            { { "", { 0, 4, 7 } }, { "m", { 0, 3, 7 } } },
            { { "maj7", { 0, 4, 7, 11 } }, { "m7", { 0, 3, 7, 10 } }, { "7", { 0, 4, 7, 10 } } },
            { { "sus2", { 0, 2, 7 } }, { "sus4", { 0, 5, 7 } } },
            { { "dim", { 0, 3, 6 } }, { "m7b5", { 0, 3, 6, 10 } }, { "dim7", { 0, 3, 6, 9 } } },
            { { "6", { 0, 4, 7, 9 } }, { "add9", { 0, 4, 7, 14 } }, { "9", { 0, 4, 7, 10, 14 } } } };
        return s;
    }
    inline const StringArray& setNames() { static const StringArray n { "5", "7", "Sus", "Dim", "Alt" }; return n; }

    // the notes of a chord, voiced in one octave from `base` (the root kept closest to base)
    inline Array<int> voice (int root, const Type& t, int base)
    {
        Array<int> out;
        int r = base + ((root - base % 12) + 12) % 12;
        if (r - base > 6) r -= 12;
        for (auto iv : t.iv) out.add (jlimit (0, 127, r + iv));
        return out;
    }

    // is a chord in the key (all its notes in the scale)?
    inline bool inKey (int root, const Type& t, int keyRoot, bool minor)
    {
        static const int major[] = { 0, 2, 4, 5, 7, 9, 11 }, nat[] = { 0, 2, 3, 5, 7, 8, 10 };
        for (auto iv : t.iv)
        {
            const int pc = ((root + iv) % 12 - keyRoot + 24) % 12;
            bool ok = false;
            for (int k = 0; k < 7; ++k) ok = ok || (minor ? nat[k] : major[k]) == pc;
            if (! ok) return false;
        }
        return true;
    }

    class Keyboard : public Component, private Timer
    {
    public:
        explicit Keyboard (Project& p) : project (p)
        {
            setWantsKeyboardFocus (true);
            setSize (1040, 470);
            startTimerHz (30);
        }
        ~Keyboard() override
        {
            allOff();
            if (! inputAsked) return;
            Project::chordPadsOpen() = false;
            if (auto* d = input(); d != nullptr && ! (project.getEditPtr() != nullptr && project.getEdit().getTransport().isRecording())) d->setEnabled (false);
        }

        // tests / hooks
        Array<int> soundingNotes() const { Array<int> a; for (int i = 0; i < 128; ++i) if (down[(size_t) i] > 0) a.add (i); return a; }
        void pressPad (int col, int row) { padDown (col, row); }
        void releasePad() { padUp(); }
        int set = jlimit (0, 4, Settings::get().getIntValue ("chordPadSet", 0));
        bool sustain = false;
        std::function<void (const MidiMessage&)> onMidi;          // tests: what is sent

    private:
        Project& project;
        int octave = Settings::get().getIntValue ("chordPadOctave", 4);    // C4 = 60 is the keyboard's middle
        float velocity = 0.75f, mod = 0.0f, bend = 0.5f;
        std::array<int, 128> down {};                 // how many things hold each note
        Array<int> padNotes; int padCol = -1, padRow = -1;
        int keyNote = -1;
        bool draggingMod = false, draggingBend = false, draggingVel = false;
        Rectangle<float> topBar, padArea, keyArea, modStrip, bendStrip, velArea, sustainB, octDown, octUp;
        std::vector<Rectangle<float>> setBs;

        te::AudioTrack* target() const { return project.selectedAudioTrack(); }
        te::Track::Ptr playing;                       // where the notes went (the note-offs follow them)
        void send (const MidiMessage& m)
        {
            if (onMidi) onMidi (m);
            if (playing == nullptr) playing = target();
            if (auto t = dynamic_cast<te::AudioTrack*> (playing.get()))
            {
                project.getEdit().getTransport().ensureContextAllocated();
                // (2026-12-26, midi-22) through the window's own MIDI input, so it is recorded; straight to the track (as before) while
                // that input is not on this track. A note-off goes both ways: the notes held may have come by the other one
                if (throughInput) if (auto* d = input()) d->handleIncomingMidiMessage (m, d->getMPESourceID());
                if (! throughInput || m.isNoteOff()) t->injectLiveMidiMessage (m, te::MidiMessageArray::notMPE);
            }
        }
        // the window's MIDI input: made once, switched on while the window is open
        bool throughInput = false, inputAsked = false;
        int ticks = 0;
        te::MidiInputDevice* input() const
        {
            auto& dm = project.engine.getDeviceManager();
            for (int i = 0; i < dm.getNumMidiInDevices(); ++i)
                if (auto d = dm.getMidiInDevice (i); d != nullptr && d->getName() == Project::chordPadsInput()) return dynamic_cast<te::MidiInputDevice*> (&*d);
            return nullptr;
        }
        bool inputIsOn (te::AudioTrack* t) const
        {
            if (t == nullptr) return false;
            for (auto in : project.getEdit().getAllInputDevices())
                if (in->getInputDevice().getName() == Project::chordPadsInput() && in->getInputDevice().isEnabled() && te::isOnTargetTrack (*in, *t, 0)) return true;
            return false;
        }
        void followInput()
        {
            // (never under a recording: a new input makes the engine build its devices again)
            if (! isShowing() || project.getEditPtr() == nullptr || project.getEdit().getTransport().isRecording()) return;
            Project::chordPadsOpen() = true;
            auto* d = input();
            if (! inputAsked)
            {
                inputAsked = true;
                if (d == nullptr) { [[maybe_unused]] auto r = project.engine.getDeviceManager().createVirtualMidiDevice (Project::chordPadsInput()); return; }
            }
            if (d == nullptr) return;
            if (! d->isEnabled()) { d->setEnabled (true); return; }
            if (d->getMonitorMode() != te::InputDevice::MonitorMode::on) { d->setMonitorMode (te::InputDevice::MonitorMode::on); project.applyMidiRecordMode(); }
            if (auto* t = target(); t != nullptr && TrackHelpers::findInstrument (t) != nullptr && ! inputIsOn (t))
            {
                if (triedFor != t->itemID) { triedFor = t->itemID; tries = 0; }
                if (++tries <= 3) project.routeMidiTo (t);          // (a few times, not for ever: each one builds the playback again)
            }
            else tries = 0;
        }
        te::EditItemID triedFor; int tries = 0;
        // (2026-12-26, c6-12) which way the messages go; Mod and Pitch ask too (moved before the first note they were not recorded)
        void chooseWay() { if (soundingNotes().isEmpty()) throughInput = inputIsOn (dynamic_cast<te::AudioTrack*> (playing != nullptr ? playing.get() : target())); }
        void noteOn (int n)
        {
            if (! isPositiveAndBelow (n, 128)) return;
            chooseWay();
            if (down[(size_t) n]++ == 0) send (MidiMessage::noteOn (1, n, (uint8) jlimit (1, 127, roundToInt (velocity * 127.0f))));
            repaint();
        }
        void noteOff (int n)
        {
            if (! isPositiveAndBelow (n, 128) || down[(size_t) n] == 0) return;
            if (--down[(size_t) n] == 0) send (MidiMessage::noteOff (1, n));
            repaint();
        }
        void allOff()
        {
            for (int i = 0; i < 128; ++i) if (down[(size_t) i] > 0) { down[(size_t) i] = 0; send (MidiMessage::noteOff (1, i)); }
            padNotes.clear(); padCol = padRow = -1; keyNote = -1; heldKeys.clear();
        }
        // (2026-12-26, midi-39) Sustain holds the keys too, until it is switched off
        Array<int> heldKeys;
        void keyDown (int n)
        {
            if (heldKeys.contains (n)) { heldKeys.removeFirstMatchingValue (n); noteOff (n); }      // (struck again)
            keyNote = n;
            if (n >= 0) noteOn (n);
        }
        void keyUp()
        {
            if (keyNote >= 0) { if (sustain) heldKeys.addIfNotAlreadyThere (keyNote); else noteOff (keyNote); }
            keyNote = -1;
        }
        void sustainOff() { sustain = false; for (auto n : heldKeys) noteOff (n); heldKeys.clear(); padUp(); }

        String keyName() const { return GlobalLanes::keyOf (project.getEdit()); }   // (2026-12-26, ui-21: empty = none was set)
        int keyRoot() const { int r, q, b; if (ChordAI::parseChord (keyName().toStdString(), r, q, b)) return r; return -1; }
        bool keyMinor() const { return keyName().endsWith ("m"); }

        void padDown (int col, int row)
        {
            const auto& types = sets()[(size_t) jlimit (0, (int) sets().size() - 1, set)];
            if (! isPositiveAndBelow (col, 12) || ! isPositiveAndBelow (row, (int) types.size())) return;
            for (auto n : padNotes) noteOff (n);
            padNotes = voice (col, types[(size_t) row], octave * 12 + 12);
            padCol = col; padRow = row;
            for (auto n : padNotes) noteOn (n);
        }
        void padUp()
        {
            if (sustain) return;
            for (auto n : padNotes) noteOff (n);
            padNotes.clear(); padCol = padRow = -1;
            repaint();
        }

        // keyboard geometry: 4 octaves from the chosen one
        int firstNote() const { return (octave - 1) * 12 + 12; }
        static bool isBlack (int n) { const int pc = n % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
        int noteAt (Point<float> p) const
        {
            if (! keyArea.contains (p)) return -1;
            const int whites = 28;
            const float ww = keyArea.getWidth() / whites;
            // black keys first (on top)
            if (p.y < keyArea.getY() + keyArea.getHeight() * 0.6f)
                for (int n = firstNote(); n < firstNote() + 48; ++n)
                    if (isBlack (n) && blackRect (n, ww).contains (p)) return n;
            const int wi = jlimit (0, whites - 1, (int) ((p.x - keyArea.getX()) / ww));
            int count = 0;
            for (int n = firstNote(); n < firstNote() + 48; ++n) if (! isBlack (n)) { if (count == wi) return n; ++count; }
            return -1;
        }
        int whiteIndex (int n) const { int c = 0; for (int k = firstNote(); k < n; ++k) if (! isBlack (k)) ++c; return c; }
        Rectangle<float> whiteRect (int n, float ww) const { return { keyArea.getX() + whiteIndex (n) * ww, keyArea.getY(), ww, keyArea.getHeight() }; }
        Rectangle<float> blackRect (int n, float ww) const
        {
            const float x = keyArea.getX() + whiteIndex (n) * ww - ww * 0.32f;
            return { x, keyArea.getY(), ww * 0.64f, keyArea.getHeight() * 0.6f };
        }

        void resized() override
        {
            auto r = getLocalBounds().toFloat().reduced (14.0f);
            topBar = r.removeFromTop (34.0f); r.removeFromTop (10.0f);
            auto t = topBar;
            setBs.clear();
            for (int i = 0; i < setNames().size(); ++i) { setBs.push_back (t.removeFromLeft (52.0f)); t.removeFromLeft (6.0f); }
            t.removeFromLeft (14.0f);
            sustainB = t.removeFromLeft (92.0f); t.removeFromLeft (14.0f);
            octDown = t.removeFromLeft (34.0f); t.removeFromLeft (4.0f);
            t.removeFromLeft (64.0f); t.removeFromLeft (4.0f);
            octUp = t.removeFromLeft (34.0f);
            velArea = t.removeFromRight (180.0f);
            keyArea = r.removeFromBottom (r.getHeight() * 0.42f);
            r.removeFromBottom (10.0f);
            auto strips = r.removeFromLeft (76.0f); r.removeFromLeft (10.0f);
            modStrip = strips.removeFromLeft (34.0f); strips.removeFromLeft (8.0f);
            bendStrip = strips;
            padArea = r;
        }

        void paint (Graphics& g) override
        {
            auto& c = P();
            g.fillAll (c.bg1);
            auto pill = [&] (Rectangle<float> b, const String& s, bool on)
            {
                g.setColour (on ? c.neutralOn : c.bg3); g.fillRoundedRectangle (b, b.getHeight() * 0.5f);      // (2026-12-26, design-16: no blue in this window)
                g.setColour (on ? c.onNeutral() : c.text2); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
                g.drawText (s, b, Justification::centred);
            };
            for (size_t i = 0; i < setBs.size(); ++i) pill (setBs[i], setNames()[(int) i], (int) i == set);
            pill (sustainB, "Sustain", sustain);
            pill (octDown, "-", false); pill (octUp, "+", false);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
            g.drawText ("C" + String (octave - 4 + Prefs::middleC()), octDown.getRight() + 4.0f, octDown.getY(), 64.0f, octDown.getHeight(), Justification::centred);
            // velocity
            {
                auto v = velArea;
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
                g.drawText ("VELOCITY", v.removeFromLeft (64.0f), Justification::centredLeft);
                auto bar = v.withSizeKeepingCentre (v.getWidth(), 8.0f);
                g.setColour (c.bg3); g.fillRoundedRectangle (bar, 4.0f);
                g.setColour (c.neutralFill); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * velocity), 4.0f);
                g.setColour (Colours::white); g.fillEllipse (bar.getX() + bar.getWidth() * velocity - 7.0f, bar.getCentreY() - 7.0f, 14.0f, 14.0f);
            }
            // key / target
            {
                auto kr = keyRoot();
                String s = (kr >= 0 ? "Key " + keyName() : String ("No key set"))
                         + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + (target() != nullptr ? String (CharPointer_UTF8 ("\xe2\x86\x92 ")) + target()->getName() : String ("select a track"));
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (s, Rectangle<float> (octUp.getRight() + 14.0f, topBar.getY(), velArea.getX() - octUp.getRight() - 28.0f, topBar.getHeight()), Justification::centredRight, true);
            }

            // pads
            const auto& types = sets()[(size_t) jlimit (0, (int) sets().size() - 1, set)];
            const int rows = (int) types.size();
            const float pw = padArea.getWidth() / 12.0f, ph = padArea.getHeight() / rows;
            const int kr = keyRoot(); const bool km = keyMinor();
            for (int row = 0; row < rows; ++row)
                for (int col = 0; col < 12; ++col)
                {
                    auto b = Rectangle<float> (padArea.getX() + col * pw, padArea.getY() + row * ph, pw, ph).reduced (3.0f);
                    const bool lit = kr >= 0 && inKey (col, types[(size_t) row], kr, km);
                    const bool on = col == padCol && row == padRow;
                    auto base = lit ? c.bg4 : c.bg2;
                    g.setColour (on ? c.neutralFill : base); g.fillRoundedRectangle (b, 8.0f);
                    g.setColour (on || lit ? c.neutralFill : c.line); g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);
                    g.setColour (on ? Colour (0xff141414) : (lit ? c.text : c.text3));
                    g.setFont (FontOptions (UI::fs (jlimit (11.0f, 17.0f, ph * 0.26f)), Font::bold));
                    g.drawText (String (ChordAI::pcNames[col]) + types[(size_t) row].suffix, b, Justification::centred);
                }

            // strips
            auto strip = [&] (Rectangle<float> s, float v, const String& label, bool centred)
            {
                g.setColour (c.bg2); g.fillRoundedRectangle (s, 8.0f);
                auto inner = s.reduced (4.0f).withTrimmedBottom (16.0f);
                const float y = inner.getBottom() - inner.getHeight() * v;
                g.setColour (c.neutralFill.withAlpha (0.6f));
                if (centred) g.fillRect (inner.getX(), jmin (y, inner.getCentreY()), inner.getWidth(), std::abs (y - inner.getCentreY()));
                else g.fillRoundedRectangle (inner.withTop (y), 5.0f);
                g.setColour (Colours::white); g.fillRoundedRectangle (inner.getX(), y - 2.0f, inner.getWidth(), 4.0f, 2.0f);
                g.setColour (c.text3); g.setFont (FontOptions (UI::fs (9.5f), Font::bold));
                g.drawText (label, s.removeFromBottom (16.0f), Justification::centred);
            };
            strip (modStrip, mod, "MOD", false);
            strip (bendStrip, bend, "PITCH", true);

            // keys
            const float ww = keyArea.getWidth() / 28.0f;
            for (int n = firstNote(); n < firstNote() + 48; ++n)
                if (! isBlack (n))
                {
                    auto b = whiteRect (n, ww).reduced (1.0f, 0.0f);
                    g.setColour (down[(size_t) n] > 0 ? Colour (0xff8e8e8e) : Colour (0xffebebeb)); g.fillRoundedRectangle (b, 4.0f);
                    if (n % 12 == 0)
                    {
                        g.setColour (down[(size_t) n] > 0 ? Colours::white : Colour (0xff757575)); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                        g.drawText ("C" + String (n / 12 - 5 + Prefs::middleC()), b.removeFromBottom (18.0f), Justification::centred);
                    }
                }
            for (int n = firstNote(); n < firstNote() + 48; ++n)
                if (isBlack (n))
                {
                    auto b = blackRect (n, ww);
                    g.setColour (down[(size_t) n] > 0 ? Colour (0xff6e6e6e) : Colour (0xff191919)); g.fillRoundedRectangle (b, 3.0f);
                }
        }

        void mouseDown (const MouseEvent& e) override
        {
            auto p = e.position;
            for (size_t i = 0; i < setBs.size(); ++i)
                if (setBs[i].contains (p)) { allOff(); set = (int) i; Settings::get().setValue ("chordPadSet", set); repaint(); return; }
            if (sustainB.contains (p)) { if (sustain) sustainOff(); else sustain = true; repaint(); return; }
            if (octDown.contains (p) || octUp.contains (p))
            {
                allOff(); octave = jlimit (1, 6, octave + (octUp.contains (p) ? 1 : -1));
                Settings::get().setValue ("chordPadOctave", octave); repaint(); return;
            }
            if (velArea.withTrimmedLeft (64.0f).contains (p)) { draggingVel = true; mouseDrag (e); return; }
            if (modStrip.contains (p)) { draggingMod = true; chooseWay(); mouseDrag (e); return; }
            if (bendStrip.contains (p)) { draggingBend = true; chooseWay(); mouseDrag (e); return; }
            if (padArea.contains (p))
            {
                const int rows = (int) sets()[(size_t) jlimit (0, (int) sets().size() - 1, set)].size();
                padDown ((int) ((p.x - padArea.getX()) / (padArea.getWidth() / 12.0f)), (int) ((p.y - padArea.getY()) / (padArea.getHeight() / rows)));
                return;
            }
            if (auto n = noteAt (p); n >= 0) keyDown (n);
        }
        void mouseDrag (const MouseEvent& e) override
        {
            auto p = e.position;
            auto valOf = [&] (Rectangle<float> s) { auto in = s.reduced (4.0f).withTrimmedBottom (16.0f); return jlimit (0.0f, 1.0f, (in.getBottom() - p.y) / in.getHeight()); };
            if (draggingVel) { auto bar = velArea.withTrimmedLeft (64.0f); velocity = jlimit (0.05f, 1.0f, (p.x - bar.getX()) / bar.getWidth()); repaint(); return; }
            if (draggingMod) { mod = valOf (modStrip); send (MidiMessage::controllerEvent (1, 1, roundToInt (mod * 127.0f))); repaint(); return; }
            if (draggingBend) { bend = valOf (bendStrip); send (MidiMessage::pitchWheel (1, jlimit (0, 16383, roundToInt (bend * 16383.0f)))); repaint(); return; }
            if (keyNote >= 0)
            {
                auto n = noteAt (p);
                if (n != keyNote) { keyUp(); keyDown (n); }
            }
        }
        void mouseUp (const MouseEvent&) override
        {
            if (draggingBend) { bend = 0.5f; send (MidiMessage::pitchWheel (1, 8192)); }
            draggingMod = draggingBend = draggingVel = false;
            keyUp();
            if (padCol >= 0) padUp();
            repaint();
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::escapeKey) { sustain = false; allOff(); repaint(); return true; }
            return false;
        }
        void timerCallback() override
        {
            // the selected track can change while the window is open
            if (target() != playing.get()) { allOff(); playing = target(); repaint(); }
            if (++ticks % 10 == 0 && soundingNotes().isEmpty()) followInput();
        }
    };
}
