#pragma once
#include "Project.h"

//==============================================================================
// (302) Window > Big Clock (design/302_big_clock.png): the playhead in large type, readable across the room -
// bars.beats.sixteenths.ticks, the time, tempo and metre; the text grows with the window. A click switches what the
// big line shows: both (bars big, time under it) / bars only / time only (remembered).
class BigClock : public Component, private Timer
{
public:
    explicit BigClock (Project& p) : project (p) { setSize (640, 300); startTimerHz (30); }

    static int mode() { return Settings::get().getIntValue ("bigClock.mode", 0); }

    // the strings drawn (tests read them)
    String barsText() const
    {
        auto& e = project.getEdit();
        auto pos = e.getTransport().getPosition();
        auto bb = e.tempoSequence.toBarsAndBeats (pos);
        const double frac = bb.getFractionalBeats().inBeats();
        const int six = (int) std::floor (frac * 4.0) + 1, ticks = (int) std::floor (std::fmod (frac * 4.0, 1.0) * 240.0) + 1;
        return String (bb.bars + 1) + ". " + String (bb.getWholeBeats() + 1) + ". " + String (six) + ". " + String (ticks);
    }
    String timeText() const
    {
        const double s = jmax (0.0, project.getEdit().getTransport().getPosition().inSeconds());
        const int h = (int) (s / 3600.0), m = (int) std::fmod (s / 60.0, 60.0);
        const double sec = std::fmod (s, 60.0);
        return (h > 0 ? String (h) + ":" + String (m).paddedLeft ('0', 2) : String (m)) + ":" + String (sec, 3).paddedLeft ('0', 6);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff161616));
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        const auto dim = Colour (0xff878787);
        const auto green = UI::vivid (Colour (0xff00c853)), red = UI::vivid (Colour (0xffff3d2e));
        const bool rec = tr.isRecording(), play = tr.isPlaying();
        const auto stCol = rec ? red : play ? green : dim;
        g.setColour (stCol); g.fillEllipse (24.0f, 26.0f, 12.0f, 12.0f);
        g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
        g.drawText (rec ? "RECORDING" : play ? "PLAYING" : "STOPPED", 44, 24, 200, 16, Justification::centredLeft);
        g.setColour (dim); g.setFont (FontOptions (UI::fs (10.5f)));
        g.drawText ("click: both / bars / time", getWidth() - 324, 24, 300, 16, Justification::centredRight);

        const int md = mode();
        const float w = (float) getWidth(), h = (float) getHeight();
        const String big = md == 2 ? timeText() : barsText();
        float size = jmin (h * 0.34f, w * 0.13f);
        g.setFont (FontOptions (size, Font::bold));
        if (GlyphArrangement::getStringWidth (FontOptions (size, Font::bold), big) > w - 40) size *= (w - 40) / jmax (1.0f, GlyphArrangement::getStringWidth (FontOptions (size, Font::bold), big));
        g.setFont (FontOptions (size, Font::bold));
        g.setColour (Colour (0xfff2f2f2));
        const float cy = md == 0 ? h * 0.47f : h * 0.55f;
        g.drawText (big, Rectangle<float> (0, cy - size * 0.6f, w, size * 1.2f), Justification::centred);
        if (md == 0)
        {
            g.setColour (dim); g.setFont (FontOptions (size * 0.36f));
            g.drawText (timeText(), Rectangle<float> (0, cy + size * 0.55f, w, size * 0.5f), Justification::centred);
        }
        auto pos = tr.getPosition();
        auto& sig = e.tempoSequence.getTimeSigAt (pos);
        g.setColour (dim); g.setFont (FontOptions (jmax (11.0f, size * 0.17f)));
        g.drawText (String (e.tempoSequence.getTempoAt (pos).getBpm(), 2) + String (CharPointer_UTF8 (" BPM   \xc2\xb7   ")) + String (sig.numerator) + "/" + String (sig.denominator),
                    Rectangle<float> (0, h - jmax (28.0f, size * 0.32f) - 8, w, jmax (20.0f, size * 0.25f)), Justification::centred);
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown()) return;
        Settings::get().setValue ("bigClock.mode", (mode() + 1) % 3);
        repaint();
    }

private:
    Project& project;
    String last;
    void timerCallback() override
    {
        // (2026-12-26, commands-31) everything that is drawn: tempo, signature and recording too
        auto& e = project.getEdit();
        auto& tr = e.getTransport();
        const auto& sig = e.tempoSequence.getTimeSigAt (tr.getPosition());
        auto now = barsText() + timeText() + String ((int) tr.isPlaying()) + String ((int) tr.isRecording()) + "|" + String (e.tempoSequence.getTempoAt (tr.getPosition()).getBpm(), 2)
                   + "|" + String (sig.numerator.get()) + "/" + String (sig.denominator.get());
        if (now != last) { last = now; repaint(); }
    }
};
