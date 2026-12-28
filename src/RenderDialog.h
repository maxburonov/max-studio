#pragma once
// included from Main.cpp
#include "Resample.h"

//==============================================================================
// Render window (File > Render, ⇧⌘R).
//  Source : master mix / stems of every track / stems of the selected tracks /
//           the selected tracks as one mix
//  Range  : whole song / cycle / time selection / each marker region / each selected clip
//  Format : WAV · AIFF · FLAC · OGG · MP3 (LAME) · M4A-AAC (macOS); 16 / 24 / 32-bit float;
//           44.1 / 48 / 88.2 / 96 kHz; stereo or mono; dither
//  Level  : off, peak -0.1 / -1 dB, loudness -14 / -16 / -9 / -23 LUFS (true peak -1 dB)
//  Extras : master FX on/off, tail (reverb / delay), tail wrapped to the start (seamless loop),
//           file name with $project $track $region $bpm $key $date, folder, add the
//           result to the project, reveal when done. Settings are remembered.
//==============================================================================
// Rendering with a live waveform (like Reaper): the mix is drawn as it is written,
// with progress, speed (x realtime) and time left. Errors are shown, never swallowed,
// and every render is written to render.log in the app-data folder.
namespace RenderView
{
    // (2026-11-14, review W1 / C3) a render is running: the project must not change under the render thread. The other
    // windows are disabled for that time and commands, New / Open / Quit ask the user to wait.
    inline std::atomic<int>& busyCount() { static std::atomic<int> n { 0 }; return n; }
    inline bool busy() { return busyCount().load() > 0; }

    struct ScopedBusy
    {
        Array<Component::SafePointer<Component>> disabled;
        explicit ScopedBusy (Component* keep)
        {
            ++busyCount();
            for (int i = 0; i < TopLevelWindow::getNumTopLevelWindows(); ++i)
                if (auto* w = TopLevelWindow::getTopLevelWindow (i); w != nullptr && w != keep && w->isEnabled())
                { w->setEnabled (false); disabled.add (w); }
        }
        ~ScopedBusy()
        {
            for (auto& w : disabled) if (w != nullptr) w->setEnabled (true);
            --busyCount();
        }
    };

    // (2026-12-24) the long steps after a render (sample rate, level, checking, encoding) on a thread of their own: the window
    // stood still meanwhile
    inline void offWindow (const std::function<void()>& work)
    {
       #if JUCE_MODAL_LOOPS_PERMITTED
        if (MessageManager::getInstance()->isThisTheMessageThread())
        {
            ScopedBusy busyNow (nullptr);
            std::atomic<bool> over { false };
            std::thread t ([&] { work(); over = true; });
            while (! over.load()) MessageManager::getInstance()->runDispatchLoopUntil (20);
            t.join();
            return;
        }
       #endif
        work();
    }

    inline void log (const String& line)
    {
        auto f = Settings::appDataDir().getChildFile ("render.log");
        if (f.getSize() > 512 * 1024) f.deleteFile();
        f.appendText (Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + line + "\n");
    }

    // receives every block the renderer writes and keeps min / max per column
    struct Wave : public AudioFormatWriter::ThreadedWriter::IncomingDataReceiver
    {
        static constexpr int bins = 4096;                     // fine enough for a Retina-wide window
        std::atomic<float> lo[2][bins], hi[2][bins];          // per channel (left / right; mono uses 0)
        std::atomic<float> now[2];                            // the level of the last block (the meters)
        std::atomic<int> channels { 2 };
        std::atomic<bool> mono { false };                     // both channels the same = a mono signal
        std::atomic<int64> total { 0 }, written { 0 }, differing { 0 };
        std::atomic<double> rate { 44100.0 };
        std::atomic<float> peak { 0.0f };
        std::atomic<double> sumSq { 0.0 };                    // for the RMS read-out
        std::atomic<int64> counted { 0 };

        Wave() { clear(); }
        void clear() { for (int c = 0; c < 2; ++c) { now[c] = 0.0f; for (int i = 0; i < bins; ++i) { lo[c][i] = 0.0f; hi[c][i] = 0.0f; } }
                       written = 0; differing = 0; peak = 0.0f; sumSq = 0.0; counted = 0; }

        void reset (int numChannels, double sampleRate, int64 totalSamples) override
        {
            clear();
            channels = jlimit (1, 2, numChannels);
            rate = sampleRate;
            total = jmax ((int64) 1, totalSamples);
        }

        void addBlock (int64 start, const AudioBuffer<float>& b, int off, int num) override
        {
            auto tot = total.load();
            auto nch = jmin (2, b.getNumChannels());
            float blockPeak[2] = { 0.0f, 0.0f };
            for (int i = 0; i < num; ++i)
            {
                auto bin = (int) jlimit ((int64) 0, (int64) bins - 1, (start + i) * bins / tot);
                for (int ch = 0; ch < nch; ++ch)
                {
                    auto v = b.getSample (ch, off + i);
                    if (v < lo[ch][bin]) lo[ch][bin] = v;
                    if (v > hi[ch][bin]) hi[ch][bin] = v;
                    if (std::abs (v) > peak) peak = std::abs (v);
                    blockPeak[ch] = jmax (blockPeak[ch], std::abs (v));
                }
                if (nch == 2 && std::abs (b.getSample (0, off + i) - b.getSample (1, off + i)) > 1.0e-4f) ++differing;
            }
            double sq = 0;
            for (int ch = 0; ch < nch; ++ch) { auto* d = b.getReadPointer (ch, off); for (int i = 0; i < num; ++i) sq += (double) d[i] * d[i]; }
            sumSq = sumSq.load() + sq;
            counted = counted.load() + (int64) num * nch;
            mono = nch < 2 || differing.load() == 0;
            for (int ch = 0; ch < nch; ++ch) now[ch] = blockPeak[ch];
            if (nch == 1) now[1] = blockPeak[0];
            written = start + num;
        }
    };

    // The render window: big, calm and exact - a time ruler, the mix as it is written (L / R, or one lane for
    // mono), a thin progress bar and read-outs in tiles (elapsed, left, speed, peak, RMS); Cancel at the bottom
    class View : public Component, private Timer
    {
    public:
        std::function<void()> onCancel;

        View (Wave& w, const String& name, const String& details) : wave (w), fileName (name), detail (details)
        {
            setSize (1240, 640);
            addAndMakeVisible (cancelB);
            cancelB.onClick = [this] { if (onCancel) onCancel(); };
            startTimerHz (30);
            start = Time::getMillisecondCounterHiRes();
        }


        void paint (Graphics& g) override
        {
            // a calm, neutral studio look whatever the theme: charcoal, one accent, monospaced numbers
            const Colour bg (0xff131313), panel (0xff0c0c0c), line (0xff2a2a2a), grid (0xff1d1d1d), txt (0xffececec),
                         txt2 (0xffa0a0a0), txt3 (0xff919191), acc (0xff5aa8ff), ok (0xff34c76f), warn (0xffff7a1a), clip (0xffe5484d);
            g.fillAll (bg);
            const auto mono = Font (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (15.0f), Font::plain));
            auto r = getLocalBounds().reduced (28, 22).toFloat();
            const auto tot = (double) wave.total.load(), wr = (double) wave.written.load();
            const auto frac = tot > 0 ? jlimit (0.0, 1.0, wr / tot) : 0.0;
            const auto rate = jmax (1.0, wave.rate.load());
            const auto totalSec = tot / rate, renderedSec = wr / rate;
            auto mmss = [] (double sec) { return String::formatted ("%d:%04.1f", (int) sec / 60, std::fmod (sec, 60.0)); };

            // header
            auto head = r.removeFromTop (58.0f);
            g.setColour (txt); g.setFont (FontOptions (UI::fs (22.0f), Font::bold));
            g.drawText ("Rendering", head.removeFromTop (30.0f), Justification::centredLeft);
            g.setColour (txt2); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText (fileName + (detail.isNotEmpty() ? String (juce::CharPointer_UTF8 ("   \xc2\xb7   ")) + detail : String()), head, Justification::centredLeft, true);
            {
                auto pct = Rectangle<float> (r.getRight() - 220.0f, r.getY() - 58.0f, 220.0f, 58.0f);
                g.setColour (txt); g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (34.0f), Font::bold));
                g.drawText (String (frac * 100.0, 1) + "%", pct, Justification::centredRight);
            }
            r.removeFromTop (14.0f);

            // the waveform panel + the meters on the right
            auto area = r.removeFromTop (r.getHeight() - 190.0f);
            auto meters = area.removeFromRight (86.0f);
            area.removeFromRight (14.0f);
            g.setColour (panel); g.fillRoundedRectangle (area, 12.0f);
            g.setColour (line); g.drawRoundedRectangle (area.reduced (0.5f), 12.0f, 1.0f);
            auto inner = area.reduced (0.0f, 8.0f);
            auto scale = inner.removeFromLeft (46.0f);
            auto ruler = inner.removeFromTop (22.0f);
            inner.removeFromRight (12.0f);

            // time ruler
            {
                const double steps[] = { 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600 };
                double step = 600;
                for (auto st : steps) if (totalSec / st <= 16.0) { step = st; break; }
                g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (10.5f), Font::plain));
                for (double t = 0; t <= totalSec + 1.0e-6; t += step)
                {
                    auto x = inner.getX() + (float) (t / jmax (1.0e-6, totalSec)) * inner.getWidth();
                    g.setColour (grid); g.fillRect (x, inner.getY(), 1.0f, inner.getHeight());
                    g.setColour (txt3); g.fillRect (x, ruler.getBottom() - 6.0f, 1.0f, 6.0f);
                    // (2026-12-26, design-25) half seconds say so ("0:00 0:00 0:01 0:01"); the last label does not leave the panel
                    if (x + 40.0f <= inner.getRight())
                        g.drawText (step < 1.0 ? String::formatted ("%d:%04.1f", (int) t / 60, std::fmod (t, 60.0)) : String::formatted ("%d:%02d", (int) t / 60, (int) t % 60),
                                    Rectangle<float> (x + 4.0f, ruler.getY(), 50.0f, 14.0f), Justification::centredLeft);
                }
            }

            const bool stereo = ! wave.mono.load();
            const int doneBins = jlimit (0, Wave::bins, (int) std::floor (frac * Wave::bins));
            auto drawLane = [&] (int ch, Rectangle<float> lane, const String& tag)
            {
                const auto mid = lane.getCentreY(), h = lane.getHeight() * 0.5f - 3.0f;
                // dB grid: 0, -6, -12, -18 (as amplitude), labelled on the left
                g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (9.5f), Font::plain));
                for (float db : { 0.0f, -6.0f, -12.0f, -18.0f })
                {
                    auto a = Decibels::decibelsToGain (db) * h;
                    for (float y : { mid - a, mid + a })
                    {
                        g.setColour (db == 0.0f ? line : grid); g.fillRect (lane.getX(), y, lane.getWidth(), 1.0f);
                    }
                    if (db < -12.0f) continue;                       // (the grid line only: labels near the centre would crowd)
                    g.setColour (txt3);
                    for (float y : { mid - a, mid + a })
                        g.drawText (db == 0.0f ? String ("0") : String ((int) db), Rectangle<float> (scale.getX(), y - 6.0f, scale.getWidth() - 8.0f, 12.0f), Justification::centredRight);
                }
                // the mix drawn as every waveform in Max Studio: per screen pixel a min / max joined into one smooth
                // outline (the peaks, softer) with the RMS inside it (full colour); clipping marked red at the top
                {
                    Graphics::ScopedSaveState ss (g);
                    const float px = jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
                    auto la = lane.withTrimmedTop (3.0f).withTrimmedBottom (3.0f);
                    if (px > 1.01f) { g.addTransform (AffineTransform::scale (1.0f / px)); la = la * px; }
                    const int x0 = (int) std::floor (la.getX());
                    const int xDone = (int) std::floor (la.getX() + la.getWidth() * (float) doneBins / (float) Wave::bins);
                    const int cols = xDone - x0;
                    if (cols > 0)
                    {
                        std::vector<float> lo ((size_t) cols), hi ((size_t) cols);
                        std::vector<bool> clipped ((size_t) cols);
                        const double binsPerCol = (double) Wave::bins / (double) la.getWidth();
                        for (int c = 0; c < cols; ++c)
                        {
                            const int b0 = jlimit (0, Wave::bins - 1, (int) std::floor (c * binsPerCol));
                            const int b1 = jlimit (b0, Wave::bins - 1, (int) std::ceil ((c + 1) * binsPerCol) - 1);
                            float mn = 0, mx = 0;
                            for (int bi = b0; bi <= b1; ++bi)
                            { mn = jmin (mn, wave.lo[ch][bi].load()); mx = jmax (mx, wave.hi[ch][bi].load()); }
                            lo[(size_t) c] = mn; hi[(size_t) c] = mx;
                            clipped[(size_t) c] = mx > 0.999f || mn < -0.999f;
                        }
                        // like a region in the arrange: the written part is a violet region, the wave in light lavender on it
                        const auto regionCol = Colour (0xff3f46c6), waveCol = Colour (0xffc4c6f7);
                        auto body = Rectangle<float> ((float) x0, lane.getY() * (px > 1.01f ? px : 1.0f),
                                                      (float) cols, lane.getHeight() * (px > 1.01f ? px : 1.0f));
                        g.setColour (regionCol); g.fillRoundedRectangle (body, 5.0f * px);
                        g.setColour (Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (body.reduced (0.5f * px), 5.0f * px, 1.0f * px);
                        {   // the dB lines stay faintly visible over the written part
                            const float sc = px > 1.01f ? px : 1.0f;
                            g.setColour (Colours::white.withAlpha (0.10f));
                            for (float db : { -6.0f, -12.0f, -18.0f })
                            {
                                auto a = Decibels::decibelsToGain (db) * h;
                                for (float y : { mid - a, mid + a }) g.fillRect (body.getX(), y * sc, body.getWidth(), sc);
                            }
                        }
                        g.setColour (waveCol);
                        fillWaveOutline (g, la, lo, hi, x0, xDone, 1.0f);
                        g.setColour (waveCol.withAlpha (0.55f)); g.fillRect (body.getX(), la.getCentreY() - 0.5f * px, body.getWidth(), 1.0f * px);
                        g.setColour (clip);
                        for (int c = 0; c < cols; ++c) if (clipped[(size_t) c]) g.fillRect ((float) (x0 + c), la.getY(), 1.0f, 4.0f * px);
                    }
                }
                if (tag.isNotEmpty())
                {
                    g.setColour (txt2); g.setFont (FontOptions (UI::fs (11.0f), Font::bold));
                    g.drawText (tag, Rectangle<float> (lane.getX() + 8.0f, lane.getY() + 4.0f, 20.0f, 14.0f), Justification::centredLeft);
                }
            };
            if (stereo)
            {
                drawLane (0, inner.withHeight (inner.getHeight() * 0.5f - 4.0f), "L");
                g.setColour (line); g.fillRect (inner.getX(), inner.getCentreY(), inner.getWidth(), 1.0f);
                drawLane (1, inner.withTrimmedTop (inner.getHeight() * 0.5f + 4.0f), "R");
            }
            else drawLane (0, inner, "M");
            // the write head with its time
            {
                auto x = inner.getX() + inner.getWidth() * (float) frac;
                g.setColour (txt); g.fillRect (x - 0.5f, ruler.getY(), 1.0f, inner.getBottom() - ruler.getY());
                auto tag = Rectangle<float> (x + 4.0f, ruler.getY() - 1.0f, 64.0f, 16.0f);
                if (tag.getRight() > inner.getRight()) tag.setX (x - 68.0f);
                g.setColour (txt); g.fillRoundedRectangle (tag, 3.0f);
                g.setColour (panel); g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (10.5f), Font::bold));
                g.drawText (mmss (renderedSec), tag, Justification::centred);
            }

            // stereo meters (peak of the last block) with a dB scale
            {
                g.setColour (panel); g.fillRoundedRectangle (meters, 12.0f);
                g.setColour (line); g.drawRoundedRectangle (meters.reduced (0.5f), 12.0f, 1.0f);
                auto m = meters.reduced (12.0f, 14.0f).withTrimmedBottom (18.0f);
                auto toY = [&m] (float db) { return m.getBottom() - m.getHeight() * jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f); };
                const float barW = 14.0f;
                for (int ch = 0; ch < 2; ++ch)
                {
                    auto bar = Rectangle<float> (m.getX() + (float) ch * (barW + 6.0f), m.getY(), barW, m.getHeight());
                    g.setColour (Colour (0xff0e0e0e)); g.fillRect (bar);
                    auto lv = Decibels::gainToDecibels (wave.now[ch].load(), -100.0f);
                    if (lv > -48.0f)
                    {
                        auto y = toY (lv);
                        g.setColour (ok); g.fillRect (bar.withTop (jmax (y, toY (-12.0f))));
                        if (lv > -12.0f) { g.setColour (warn); g.fillRect (bar.withTop (jmax (y, toY (-3.0f))).withBottom (toY (-12.0f))); }
                        if (lv > -3.0f)  { g.setColour (clip); g.fillRect (bar.withTop (y).withBottom (toY (-3.0f))); }
                    }
                    g.setColour (txt3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                    g.drawText (ch == 0 ? "L" : "R", Rectangle<float> (bar.getX(), m.getBottom() + 4.0f, barW, 12.0f), Justification::centred);
                }
                g.setFont (FontOptions (Font::getDefaultMonospacedFontName(), UI::fs (9.0f), Font::plain));
                for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
                {
                    g.setColour (txt3);
                    g.drawText (String ((int) db), Rectangle<float> (m.getX() + 2.0f * (barW + 6.0f) - 4.0f, toY (db) - 6.0f, 30.0f, 12.0f), Justification::centredLeft);
                }
            }

            // progress
            r.removeFromTop (16.0f);
            auto bar = r.removeFromTop (6.0f);
            g.setColour (Colour (0xff2d2d2d)); g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (acc); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) frac), 3.0f);
            r.removeFromTop (18.0f);

            // read-outs
            auto elapsed = (Time::getMillisecondCounterHiRes() - start) / 1000.0;
            auto speed = elapsed > 0.05 ? renderedSec / elapsed : 0.0;
            auto left = speed > 0.01 ? (totalSec - renderedSec) / speed : 0.0;
            auto mmssShort = [] (double sec) { return String::formatted ("%d:%02d", (int) sec / 60, (int) sec % 60); };
            auto pk = Decibels::gainToDecibels (wave.peak.load(), -100.0f);
            auto n = wave.counted.load();
            auto rms = n > 0 ? Decibels::gainToDecibels ((float) std::sqrt (wave.sumSq.load() / (double) n), -100.0f) : -100.0f;
            struct Tile { String label, value; Colour col; };
            const Tile tiles[] = {
                { "POSITION", mmssShort (renderedSec) + " / " + mmssShort (totalSec), txt },
                { "ELAPSED", mmssShort (elapsed), txt },
                { "REMAINING", speed > 0.01 ? mmssShort (left) : String ("--:--"), txt },
                { "SPEED", String (speed, 1) + "x", txt },
                { "PEAK", pk > -99.0f ? String (pk, 1) + " dBFS" : String (juce::CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e")), pk > -0.01f ? clip : (pk > -1.0f ? warn : txt) },
                { "RMS", rms > -99.0f ? String (rms, 1) + " dBFS" : String (juce::CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e")), txt } };
            auto row = r.removeFromTop (64.0f);
            const float tw = (row.getWidth() - 5 * 12.0f) / 6.0f;
            for (int i = 0; i < 6; ++i)
            {
                auto t = Rectangle<float> (row.getX() + (float) i * (tw + 12.0f), row.getY(), tw, row.getHeight());
                g.setColour (panel); g.fillRoundedRectangle (t, 12.0f);
                g.setColour (line); g.drawRoundedRectangle (t.reduced (0.5f), 12.0f, 1.0f);
                g.setColour (txt3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
                g.drawText (tiles[i].label, t.reduced (14.0f, 10.0f).removeFromTop (13.0f), Justification::centredLeft);
                g.setColour (tiles[i].col); g.setFont (mono.withHeight (jlimit (12.0f, 19.0f, tw * 0.12f)).boldened());
                g.drawText (tiles[i].value, t.reduced (14.0f, 9.0f).withTrimmedTop (17.0f), Justification::centredLeft, true);
            }
            if (pk > -0.01f)
            {
                g.setColour (clip); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
                g.drawText (String (juce::CharPointer_UTF8 ("\xe2\x9a\xa0  The mix clips: lower the master or use a limiter")), r.removeFromTop (26.0f).withTrimmedTop (8.0f), Justification::centredLeft);
            }
        }

        void resized() override
        {
            cancelB.setBounds (getWidth() - 28 - 130, getHeight() - 18 - 32, 130, 32);
        }

    private:
        Wave& wave;
        String fileName, detail;
        double start = 0;
        TextButton cancelB { "Cancel" };
        void timerCallback() override { repaint(); }
    };

    // the window runs the render on its own thread and waits (modal) until it ends or Cancel is pressed
    class Window : private Thread
    {
    public:
        Window (te::Renderer::RenderTask& t, std::shared_ptr<Wave> w, const String& name, const String& details)
            : Thread ("Max Studio render"), task (t), wave (std::move (w)), view (*wave, name, details)
        {
            view.onCancel = [this] { signalThreadShouldExit(); };
        }

        struct Frame : public DocumentWindow
        {
            Frame() : DocumentWindow ("Render", Colour (0xff131313), DocumentWindow::closeButton, true) {}
            // (2026-12-26, render-settings-29) while the render runs the red button and Esc cancel it
            void closeButtonPressed() override { if (onCancel) onCancel(); }
            bool keyPressed (const KeyPress& k) override { if (k != KeyPress::escapeKey) return DocumentWindow::keyPressed (k); closeButtonPressed(); return true; }
            std::function<void()> onCancel;
        };

        void runThread()
        {
            Frame win;
            win.setUsingNativeTitleBar (true);
            win.setContentNonOwned (&view, true);
            win.setResizable (true, false);
            win.setResizeLimits (760, 440, 4000, 3000);
            // about half of the screen it is on, in its middle
            if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
                win.centreWithSize (jlimit (760, 1300, (int) (d->userBounds.getWidth() * 0.58f)), jlimit (440, 740, (int) (d->userBounds.getHeight() * 0.50f)));
            else win.centreWithSize (view.getWidth(), view.getHeight());
            win.setAlwaysOnTop (true);
            win.onCancel = [this] { signalThreadShouldExit(); };
            win.setWantsKeyboardFocus (true);
            win.setVisible (true);
            win.grabKeyboardFocus();
            {
                ScopedBusy busyNow (&win);
                startThread (Priority::high);
               #if JUCE_MODAL_LOOPS_PERMITTED
                while (isThreadRunning())
                    MessageManager::getInstance()->runDispatchLoopUntil (20);
               #else
                waitForThreadToExit (-1);
               #endif
            }
            win.setContentNonOwned (nullptr, false);
        }
        bool cancelled = false;

    private:
        te::Renderer::RenderTask& task;
        std::shared_ptr<Wave> wave;
        View view;
        void run() override
        {
            static const bool slow = SystemStats::getEnvironmentVariable ("MAXSTUDIO_SLOW_RENDER", {}).isNotEmpty();   // (screenshots)
            while (! threadShouldExit())
            {
                if (task.runJob() != ThreadPoolJob::jobNeedsRunningAgain) return;
                if (slow) Thread::sleep (6);
            }
            task.signalJobShouldExit();
            cancelled = true;
        }
    };

    // (2026-12-26, app5-1) the clips that make their own file (reversed) and have none: it is made now, or the render would wait for it for ever.
    // Returns the name of a clip that did not get ready
    inline String waitForClips (te::Edit& e)
    {
        std::unique_ptr<ScopedBusy> hold;           // (2026-12-26, the monkey test: commands ran while it waited and took the clips away)
        std::set<te::EditItemID> asked;
        for (const auto until = Time::getMillisecondCounter() + 60000;;)
        {
            String open;
            for (auto* t : te::getClipTracks (e))
                for (auto* c : t->getClips())
                    if (auto* a = dynamic_cast<te::AudioClipBase*> (c); a != nullptr && a->needsRender() && ! a->getAudioFile().isValid())
                    {
                        if (asked.insert (a->itemID).second) a->sourceMediaChanged();
                        if (a->isGeneratingPlaybackFile() && a->getOriginalFile().existsAsFile()) open = a->getName();
                    }
            if (open.isEmpty() || Time::getMillisecondCounter() > until) return open;
           #if JUCE_MODAL_LOOPS_PERMITTED
            if (hold == nullptr) hold = std::make_unique<ScopedBusy> (nullptr);
            MessageManager::getInstance()->runDispatchLoopUntil (20);
           #else
            return open;
           #endif
        }
    }

    // renders like te::Renderer::renderToFile, but with the waveform window; the reason is put into `error` when no file comes out
    inline File render (const te::Renderer::Parameters& target, String& error)
    {
        // written to a temporary file next to the target first: a cancelled or failed render never deletes a file
        // that was there before (choosing an existing name used to lose it on Cancel)
        auto r = target;
        r.destFile = target.destFile.getSiblingFile ("." + target.destFile.getFileNameWithoutExtension() + ".rendering" + target.destFile.getFileExtension());
        r.destFile.deleteFile();
        error.clear();
        log ("start  " + r.destFile.getFullPathName() + "  " + String (r.time.getStart().inSeconds(), 2) + "-" + String (r.time.getEnd().inSeconds(), 2) + " s  "
             + String (r.sampleRateForAudio) + " Hz  " + String (r.bitDepth) + " bit  tracks " + String (r.tracksToDo.countNumberOfSetBits()));
        if (r.time.getLength().inSeconds() <= 0.001) { error = "The range to render is empty (is there anything in the song / cycle?)"; log ("fail   " + error); return {}; }
        if (r.tracksToDo.countNumberOfSetBits() == 0) { error = "No tracks to render"; log ("fail   " + error); return {}; }
        auto dir = r.destFile.getParentDirectory();
        if (! dir.createDirectory() || ! dir.hasWriteAccess()) { error = "Can't write into the folder " + dir.getFullPathName(); log ("fail   " + error); return {}; }

        if (const auto late = waitForClips (*r.edit); late.isNotEmpty()) { error = "The clip " + late + " is not ready: its reversed file could not be made"; log ("fail   " + error); return {}; }
        const te::Edit::ScopedRenderStatus srs (*r.edit, true);
        te::TransportControl::stopAllTransports (*r.engine, false, true);
        auto wave = std::make_shared<Wave>();
        auto task = te::render_utils::createRenderTask (r, "Rendering", nullptr, wave.get());
        if (task == nullptr) { error = "Couldn't start the render (the selected range was empty)"; log ("fail   " + error); return {}; }
        bool cancelled = false;
        {
            auto details = String (r.sampleRateForAudio / 1000.0, 1) + " kHz  " + String (r.bitDepth) + "-bit  "
                         + String::formatted ("%d:%02d", (int) r.time.getLength().inSeconds() / 60, (int) r.time.getLength().inSeconds() % 60);
            Window w (*task, wave, target.destFile.getFileName(), details);

           #if JUCE_MODAL_LOOPS_PERMITTED
            w.runThread();
           #else
            while (task->runJob() == ThreadPoolJob::jobNeedsRunningAgain) {}
           #endif
            cancelled = w.cancelled;
        }
        if (cancelled) { r.destFile.deleteFile(); error = "Render cancelled"; log ("cancel"); return {}; }
        if (task->errorMessage.isNotEmpty())
        {
            r.destFile.deleteFile();
            error = task->errorMessage;
            log ("fail   " + error);
            return {};
        }
        if (! r.destFile.existsAsFile() || r.destFile.getSize() == 0)
        {
            error = "The render finished but no file was written to " + r.destFile.getFullPathName();
            log ("fail   " + error);
            return {};
        }
        // (app5-2) as long as it was asked for? (a full drive)
        if (! r.trimSilenceAtEnds && ! r.wrapRemainder && ! r.createMidiFile)
            if (const te::AudioFile made (*r.engine, r.destFile); made.isValid() && made.getLength() < r.time.getLength().inSeconds() - 0.1)
            {
                error = "Only " + String (made.getLength(), 1) + " of " + String (r.time.getLength().inSeconds(), 1) + " s could be written. Is the drive full?";
                r.destFile.deleteFile(); log ("fail   " + error); return {};
            }
        if (target.destFile.existsAsFile() && ! target.destFile.deleteFile()) { r.destFile.deleteFile(); error = "Can't replace " + target.destFile.getFullPathName(); log ("fail   " + error); return {}; }
        if (! r.destFile.moveFileTo (target.destFile)) { error = "Can't write " + target.destFile.getFullPathName(); log ("fail   " + error); return {}; }
        log ("done   " + String (target.destFile.getSize() / 1024) + " KB");
        return target.destFile;
    }
}

#if MAXSTUDIO_LAME
 #include <lame.h>
#endif

// MP3 with the LAME encoder built into Max Studio (libmp3lame 4.0, LGPL): a WAV in, an MP3 out (CBR, joint stereo,
// the LAME / Info tag written at the start so players know the length). Fills `error` when it fails.
inline bool encodeMp3 (const File& wavIn, const File& mp3Out, int kbps, String& error, const String& title = {}, const String& bpm = {})
{
   #if MAXSTUDIO_LAME
    AudioFormatManager fm; fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (wavIn));
    if (reader == nullptr) { error = "Can't read the render " + wavIn.getFullPathName(); return false; }
    const int ch = jlimit (1, 2, (int) reader->numChannels);
    lame_global_flags* gf = lame_init();
    if (gf == nullptr) { error = "The MP3 encoder could not start"; return false; }
    lame_set_in_samplerate (gf, (int) reader->sampleRate);
    lame_set_num_channels (gf, ch);
    lame_set_mode (gf, ch == 1 ? MONO : JOINT_STEREO);
    lame_set_VBR (gf, vbr_off);
    lame_set_brate (gf, kbps);
    lame_set_quality (gf, 2);                                        // (0 best .. 9 fastest; 2 = "high quality")
    lame_set_bWriteVbrTag (gf, 1);
    // (2026-12-26, app5-10) title and tempo; written here, in front, so the Info tag's place is known
    if (title.isNotEmpty() || bpm.isNotEmpty())
    {
        id3tag_init (gf); id3tag_v2_only (gf);
        if (title.isNotEmpty()) id3tag_set_textinfo_utf16 (gf, "TIT2", (const unsigned short*) (String::charToString ((juce_wchar) 0xfeff) + title).toUTF16().getAddress());
        if (bpm.isNotEmpty()) id3tag_set_textinfo_latin1 (gf, "TBPM", String (roundToInt (bpm.getDoubleValue())).toRawUTF8());
    }
    lame_set_write_id3tag_automatic (gf, 0);
    if (lame_init_params (gf) < 0) { lame_close (gf); error = "The MP3 encoder refused these settings (" + String (reader->sampleRate) + " Hz, " + String (kbps) + " kbps)"; return false; }
    mp3Out.deleteFile();
    std::unique_ptr<FileOutputStream> out (mp3Out.createOutputStream());
    if (out == nullptr || out->failedToOpen()) { lame_close (gf); error = "Can't write " + mp3Out.getFullPathName(); return false; }
    const int block = 8192;
    AudioBuffer<float> buf (ch, block);
    std::vector<unsigned char> mp3 ((size_t) (block * 5 / 4 + 7200));
    bool ok = true;
    size_t tagSize = lame_get_id3v2_tag (gf, nullptr, 0);
    if (tagSize > 0)
    {
        std::vector<unsigned char> id3 (tagSize);
        tagSize = lame_get_id3v2_tag (gf, id3.data(), id3.size());
        ok = tagSize <= id3.size() && out->write (id3.data(), tagSize);
    }
    for (int64 pos = 0; pos < reader->lengthInSamples && ok; pos += block)
    {
        const int n = (int) std::min<int64> (block, reader->lengthInSamples - pos);
        reader->read (&buf, 0, n, pos, true, ch > 1);
        const int bytes = lame_encode_buffer_ieee_float (gf, buf.getReadPointer (0), buf.getReadPointer (ch > 1 ? 1 : 0), n, mp3.data(), (int) mp3.size());
        if (bytes < 0) { error = "MP3 encoding failed (LAME error " + String (bytes) + ")"; ok = false; break; }
        ok = out->write (mp3.data(), (size_t) bytes);
    }
    if (ok)
    {
        const int bytes = lame_encode_flush (gf, mp3.data(), (int) mp3.size());
        ok = bytes >= 0 && out->write (mp3.data(), (size_t) bytes);
        // the Info tag (length, encoder delay) goes into the first frame, which LAME left free for it
        std::vector<unsigned char> tag (8192);
        const size_t t = lame_get_lametag_frame (gf, tag.data(), tag.size());
        if (ok && t > 0 && t <= tag.size()) { out->flush(); ok = out->setPosition ((int64) tagSize) && out->write (tag.data(), t); }
    }
    lame_close (gf);
    out->flush();
    if (! ok && error.isEmpty()) error = "Can't write " + mp3Out.getFullPathName();
    out.reset();
    if (! ok) mp3Out.deleteFile();
    return ok;
   #else
    (void) wavIn; (void) mp3Out; (void) kbps;
    error = "This build has no MP3 encoder";
    return false;
   #endif
}

// A row of choices drawn as segments (or as chips that wrap), standing for a ComboBox: a click selects that item of
// the box (its own onChange saves the setting and updates the summary). The box itself stays hidden.
struct RenderChoice : public Component, public SettableTooltipClient
{
    RenderChoice (ComboBox& b, StringArray l, bool chipsStyle = false, std::vector<int> itemsShown = {}) : box (b), labels (std::move (l)), chips (chipsStyle), shown (std::move (itemsShown)) {}
    ComboBox& box;
    StringArray labels;
    bool chips = false;
    std::vector<int> shown;       // (which items of the box have a segment; the last segment then opens a menu with the others)
    int hover = -1;
    std::vector<Rectangle<float>> cells;

    int chosenCell() const
    {
        const int sel = box.getSelectedItemIndex();
        if (shown.empty()) return sel;
        for (size_t i = 0; i < shown.size(); ++i) if (shown[i] == sel) return (int) i;
        return labels.size() - 1;
    }
    String textOf (int i) const
    {
        if (shown.empty() || i < labels.size() - 1) return labels[i];
        return (chosenCell() == i ? box.getText().replace ("Loudness ", "").upToFirstOccurrenceOf (" (", false, false).replace ("-", String (CharPointer_UTF8 ("\xe2\x88\x92"))) : labels[i]) + String (CharPointer_UTF8 ("  \xe2\x96\xbe"));
    }
    static FontOptions font() { return FontOptions (UI::fs (12.0f), Font::bold); }
    int preferredWidth() const
    {
        int w = 4;
        for (auto& l : labels) w += GlyphArrangement::getStringWidthInt (font(), l) + (chips ? 22 : 20) + (chips ? 6 : 2);
        return w;
    }
    // chips wrap: the height they need at this width
    int heightFor (int width) const
    {
        if (! chips) return 28;
        int x = 0, rows = 1;
        for (auto& l : labels)
        {
            const int cw = GlyphArrangement::getStringWidthInt (font(), l) + 22;
            if (x > 0 && x + cw > width) { ++rows; x = 0; }
            x += cw + 6;
        }
        return rows * 28 + (rows - 1) * 6;
    }
    void layout()
    {
        cells.clear();
        auto r = getLocalBounds().toFloat();
        if (chips)
        {
            float x = 0, y = 0;
            for (auto& l : labels)
            {
                const float cw = (float) GlyphArrangement::getStringWidthInt (font(), l) + 22.0f;
                if (x > 0 && x + cw > r.getWidth()) { x = 0; y += 34.0f; }
                cells.push_back ({ x, y, cw, 28.0f });
                x += cw + 6.0f;
            }
            return;
        }
        auto inner = r.reduced (2.0f);
        float total = 0; std::vector<float> ws;
        for (auto& l : labels) { ws.push_back ((float) GlyphArrangement::getStringWidthInt (font(), l) + 18.0f); total += ws.back(); }
        const float extra = jmax (0.0f, (inner.getWidth() - total - 2.0f * (float) (labels.size() - 1)) / (float) jmax (1, labels.size()));
        float x = inner.getX();
        for (auto w : ws) { cells.push_back ({ x, inner.getY(), w + extra, inner.getHeight() }); x += w + extra + 2.0f; }
    }
    void resized() override { layout(); }
    void paint (Graphics& g) override
    {
        auto& c = P();
        if (cells.size() != (size_t) labels.size()) layout();
        const int sel = chosenCell();
        if (! chips)
        {
            g.setColour (c.bg1); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
            g.setColour (c.line); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.0f);
        }
        g.setFont (font());
        for (int i = 0; i < labels.size(); ++i)
        {
            auto cr = cells[(size_t) i];
            const bool on = i == sel;
            if (chips)
            {
                g.setColour (on ? P().neutralOn.withAlpha (0.45f) : (i == hover        // (2026-12-26, design-16: the choices grey, only "Render" is blue)
 ? c.text.withAlpha (0.05f) : Colours::transparentBlack));
                g.fillRoundedRectangle (cr, 14.0f);
                g.setColour (on ? P().neutralFill : c.line.brighter (0.15f));
                g.drawRoundedRectangle (cr.reduced (0.5f), 14.0f, 1.0f);
                g.setColour (on ? c.text : c.text2);
            }
            else
            {
                if (on) { g.setColour (P().neutralOn); g.fillRoundedRectangle (cr, 6.0f); }
                else if (i == hover) { g.setColour (c.text.withAlpha (0.06f)); g.fillRoundedRectangle (cr, 6.0f); }
                g.setColour (on ? P().onNeutral() : c.text2);
            }
            g.drawText (textOf (i), cr, Justification::centred, ! shown.empty());
        }
    }
    int cellAt (Point<float> p) const { for (size_t i = 0; i < cells.size(); ++i) if (cells[i].contains (p)) return (int) i; return -1; }
    void mouseMove (const MouseEvent& e) override { auto h = cellAt (e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        auto i = cellAt (e.position);
        if (! shown.empty() && i == labels.size() - 1)
        {
            PopupMenu m;
            for (int k = 0; k < box.getNumItems(); ++k)
                if (std::find (shown.begin(), shown.end(), k) == shown.end())
                    m.addItem (box.getItemText (k), true, k == box.getSelectedItemIndex(), [sp = SafePointer<RenderChoice> (this), k] { if (sp != nullptr) { sp->box.setSelectedItemIndex (k, sendNotification); sp->repaint(); } });
            m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (cells[(size_t) i].toNearestInt())));
            return;
        }
        if (! shown.empty() && i >= 0) i = shown[(size_t) i];
        if (i >= 0 && i != box.getSelectedItemIndex()) box.setSelectedItemIndex (i, sendNotification);
        repaint();
    }
};

class RenderQueue;
// A row of round buttons (presets, the folders used last): one click each; what does not fit goes into a menu behind the last one
struct RenderPills : public Component, public SettableTooltipClient
{
    StringArray items;
    int selected = -1, hover = -1;
    bool small = false;
    std::function<void (int)> onClick, onMenu;
    std::vector<Rectangle<float>> cells;

    FontOptions font (bool bold) const { return FontOptions (UI::fs (small ? 11.5f : 12.5f), bold ? Font::bold : Font::plain); }
    void set (StringArray s, int sel) { if (s != items || sel != selected) { items = std::move (s); selected = sel; layout(); repaint(); } }
    void layout()
    {
        cells.clear();
        const float w = (float) getWidth(), h = (float) getHeight(), pad = small ? 20.0f : 26.0f;
        float x = 0;
        for (auto& s : items)
        {
            const float cw = jmin (small ? 170.0f : 210.0f, (float) GlyphArrangement::getStringWidthInt (font (true), s) + pad);
            if (x + cw > w - (&s == &items.getReference (items.size() - 1) ? 0.0f : 40.0f)) break;
            cells.push_back ({ x, 0, cw, h }); x += cw + (small ? 6.0f : 8.0f);
        }
        if ((int) cells.size() < items.size()) more = { x, 0, 34.0f, h }; else more = {};
    }
    void resized() override { layout(); }
    void paint (Graphics& g) override
    {
        auto& c = P();
        auto pill = [&] (Rectangle<float> r, const String& t, bool on, bool over)
        {
            const float rad = r.getHeight() * 0.5f;
            if (on) { g.setColour (c.neutralOn); g.fillRoundedRectangle (r, rad); }
            else
            {
                if (over) { g.setColour (c.text.withAlpha (0.07f)); g.fillRoundedRectangle (r, rad); }
                g.setColour (c.line.brighter (0.15f)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
            }
            g.setColour (on ? c.onNeutral() : c.text2); g.setFont (font (on));
            g.drawText (t, r.reduced (small ? 8.0f : 10.0f, 0), Justification::centred, true);
        };
        for (int i = 0; i < (int) cells.size(); ++i) pill (cells[(size_t) i], items[i], i == selected, i == hover);
        if (! more.isEmpty()) pill (more, String (CharPointer_UTF8 ("\xe2\x80\xa6")), selected >= (int) cells.size(), hover == 1000);
    }
    int cellAt (Point<float> p) const { for (size_t i = 0; i < cells.size(); ++i) if (cells[i].contains (p)) return (int) i; return more.contains (p) ? 1000 : -1; }
    void mouseMove (const MouseEvent& e) override { auto h = cellAt (e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) { menued = true; const int i = cellAt (e.position); if (i >= 0 && i < 1000 && onMenu) onMenu (i); } else menued = false; }
    void mouseUp (const MouseEvent& e) override
    {
        const int i = cellAt (e.position);
        if (menued || i < 0) return;
        if (i < 1000) { if (onClick) onClick (i); return; }
        PopupMenu m;
        for (int k = (int) cells.size(); k < items.size(); ++k) m.addItem (items[k], true, k == selected, [sp = SafePointer<RenderPills> (this), k] { if (sp != nullptr && sp->onClick) sp->onClick (k); });
        m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (more.toNearestInt())));
    }
private:
    Rectangle<float> more;
    bool menued = false;
};

// The render window (user 2026-12-26 22:05 / 23:07, design/render_v3.png): presets; what (mix, instrumental, a cappella, stems: any of them
// at once), range, loudness; format and a second one, name and folder, and the list of the files before they are made
class RenderDialog : public Component, private Timer
{
    friend class RenderQueue;           // (it renders its pieces with renderPiece)
public:
    // the render queue is reached through these (Main wires them; empty in the tests): add one piece, how many pieces wait, open the queue window
    struct QueueHooks
    {
        std::function<void (const File& project, const String& label, double start, double end, const File& output, const String& options)> add;
        std::function<int()> count;
        std::function<void()> open;
    };
    enum Parts { partMix = 1, partInstrumental = 2, partACappella = 4, partStems = 8 };

    RenderDialog (Project& p, std::function<void (const String&)> statusFn, QueueHooks queueFn)
        : project (p), status (std::move (statusFn)), queue (std::move (queueFn))
    {
        // (what was one list "Source" is now any of four at once; the old choice is taken over)
        if (Settings::get().getValue ("render.parts").isEmpty())
        {
            const int old = jlimit (0, 3, Settings::get().getIntValue ("render.source", 0));
            Settings::get().setValue ("render.parts", old == 0 ? (int) partMix : (int) partStems);
            Settings::get().setValue ("render.stems", jmax (0, old - 1));
            if (Settings::get().getBoolValue ("render.alsoMp3", false)) Settings::get().setValue ("render.second", 1);
        }
        auto combo = [this] (ComboBox& c, const StringArray& items, const String& key, int def)
        {
            c.addItemList (items, 1);
            c.setSelectedItemIndex (jlimit (0, items.size() - 1, Settings::get().getIntValue ("render." + key, def)), dontSendNotification);
            c.onChange = [this, &c, key] { Settings::get().setValue ("render." + key, c.getSelectedItemIndex()); updateSummary(); };
            addAndMakeVisible (c);
            combos.push_back ({ key, &c, def });
        };
        combo (stemsBox, { "Every track", "Selected tracks", "Selected tracks as one file" }, "stems", 0);
        combo (rangeBox, { "Whole song", "Cycle range", "Time selection", "Each marker region", "Each selected clip" }, "range", 0);
        combo (formatBox, formatNames(), "format", 0);
        combo (bitsBox, { "16-bit", "24-bit", "32-bit float" }, "bits", 1);
        combo (rateBox, { String (jmax (44100.0, p.engine.getDeviceManager().getSampleRate()) / 1000.0, 1) + " kHz (project)", "44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz" }, "rate", 0);
        combo (chanBox, { "Stereo", "Mono" }, "channels", 0);
        combo (levelBox, { "No normalising", "Peak -0.1 dB", "Peak -1 dB", "Loudness -14 LUFS (streaming, gain only)", "Loudness -16 LUFS (Apple, gain only)",
                           "Loudness -9 LUFS (club, gain only)", "Loudness -23 LUFS (broadcast, gain only)" }, "level", 0);
        combo (tailBox, { "No tail", "1 s", "2 s", "4 s", "8 s" }, "tail", 0);
        combo (qualityBox, { "320 kbps", "256 kbps", "192 kbps", "128 kbps" }, "quality", 0);
        combo (secondBox, { "+ Second Format", "MP3", "M4A (AAC)" }, "second", 0);
        combo (secondQBox, { "320 kbps", "256 kbps", "192 kbps", "128 kbps" }, "secondQuality", 0);

        auto toggle = [this] (ToggleButton& t, const String& text, const String& key, bool def)
        {
            t.setButtonText (text);
            t.setToggleState (Settings::get().getBoolValue ("render." + key, def), dontSendNotification);
            t.onClick = [this, &t, key] { Settings::get().setValue ("render." + key, t.getToggleState()); updateSummary(); };
            addAndMakeVisible (t);
            toggles.push_back ({ key, &t, def });
        };
        toggle (masterFxT, "Master effects", "masterFx", true);
        toggle (ditherT, "Dither", "dither", true);
        toggle (wrapT, "Seamless loop", "wrap", false);
        toggle (trimT, "Trim silence", "trim", false);
        // (user 2026-11-13 23:14) as it plays: every block at real speed, the plug-ins in real-time mode exactly as in
        // playback - for plug-ins that misbehave when rendered faster than real time (Instinct crackled and came late)
        toggle (realT, "Real time (for plug-ins that glitch)", "realTime", false);
        wrapT.setTooltip ("The tail is added to the start, so the file loops without a gap");
        realT.setTooltip ("Rendered as it plays, at real speed");
        const int parts = Settings::get().getIntValue ("render.parts", partMix);
        for (auto [t, text, bit] : { std::tuple<ToggleButton*, const char*, int> { &mixT, "Mix", partMix }, { &instT, "Instrumental", partInstrumental },
                                     { &acapT, "A cappella", partACappella }, { &stemsT, "Stems", partStems } })
        {
            t->setButtonText (text);
            t->setToggleState ((parts & bit) != 0, dontSendNotification);
            t->onClick = [this] { Settings::get().setValue ("render.parts", parts_()); updateSummary(); };
            addAndMakeVisible (*t);
        }
        addAndMakeVisible (vocalB);
        vocalB.onClick = [this] { chooseVocal(); };

        presetPills.onClick = [this] (int i) { if (i == presetNames.size()) savePreset(); else applyPreset (presetTexts[i]); };
        presetPills.onMenu = [this] (int i) { presetMenu (i); };
        presetPills.setTooltip ("One click sets everything; right-click one of your own to change or delete it");
        addAndMakeVisible (presetPills);

        auto pattern = Settings::get().getValue ("render.pattern", "$project $part $region");
        if (pattern.trim().isEmpty() || pattern == "$project $region") pattern = "$project $part $region";
        nameF.ed.setText (pattern, dontSendNotification);
        nameF.onChange = [this] { Settings::get().setValue ("render.pattern", nameF.ed.getText()); updateSummary(); };
        nameF.onReturn = [this] { renderB.triggerClick(); };
        addAndMakeVisible (nameF);
        folder = File (Settings::get().getValue ("render.folder"));
        if (! folder.isDirectory()) folder = Settings::userDir().getChildFile ("Renders");
        intoProject = Settings::get().getBoolValue ("render.intoProject", false);
        addAndMakeVisible (folderB);
        folderB.onClick = [this] { chooseFolder(); };
        recentPills.small = true;
        recentPills.onClick = [this] (int i) { if (isPositiveAndBelow (i, recentShown.size())) useFolder (File (recentShown[i])); };
        addAndMakeVisible (recentPills);
        filesPort.setViewedComponent (&filesList, false);
        filesPort.setScrollBarsShown (true, false);
        addAndMakeVisible (filesPort);

        addAndMakeVisible (renderB); addAndMakeVisible (queueB); addAndMakeVisible (cancelB); addAndMakeVisible (thenB);
        thenB.onClick = [this] { thenMenu(); };
        renderB.onClick = [this] { run(); };
        queueB.onClick = [this]
        {
            PopupMenu m;
            const int n = queue.count ? queue.count() : 0;
            m.addItem ("Add to Queue", queue.add != nullptr, false, [this] { addPiecesToQueue(); });
            m.addItem ("Add to Queue and Close Window", queue.add != nullptr, false, [this] { if (addPiecesToQueue()) close(); });
            m.addSeparator();
            m.addItem (String (CharPointer_UTF8 ("Open Queue\xe2\x80\xa6")) + (n > 0 ? "  (" + String (n) + ")" : String()), queue.open != nullptr, false, [this] { if (queue.open) queue.open(); });
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&queueB).withMinimumWidth (240));
        };
        startTimerHz (4);        // (the window stays open while the song is edited: the range follows the cycle / selection / clips)
        cancelB.onClick = [this] { close(); };
        queueB.setButtonText (String (CharPointer_UTF8 ("Queue\xe2\x80\xa6")));
        renderB.main = true;
        addAndMakeVisible (secondX);
        secondX.setTooltip ("No second format");
        secondX.onClick = [this] { secondBox.setSelectedItemIndex (0, sendNotificationSync); };
        queueB.setEnabled (queue.add != nullptr);
        // the choices with few items are one click each (the boxes behind them stay hidden)
        rangeBox.setVisible (false); levelBox.setVisible (false);
        addAndMakeVisible (rangeSeg); addAndMakeVisible (levelSeg);
        updateSummary();
        setWantsKeyboardFocus (true);
        setSize (1040, 690);
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        g.setColour (c.line); g.fillRect (0, presetLine, getWidth(), 1);
        // the cards and their headings
        for (auto& cd : cards)
        {
            auto r = cd.area.toFloat();
            g.setColour (c.bg2); g.fillRoundedRectangle (r, 12.0f);
            g.setColour (c.line); g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
            auto h = cd.area.reduced (14, 0).withHeight (34).withTrimmedTop (4);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText (cd.title, h, Justification::centredLeft);
            if (cd.note.isNotEmpty()) { g.setFont (FontOptions (UI::fs (11.5f))); g.drawText (cd.note, h.withTrimmedLeft (90), Justification::centredRight, true); }
        }
        g.setFont (FontOptions (UI::fs (12.5f)));
        for (auto& l : labels) { g.setColour (l.right ? c.text3 : c.text2); g.drawText (l.text, l.area, l.right ? Justification::centredRight : Justification::centredLeft, true); }
        // the song as it is arranged (how much plays at each place), what will be rendered in it bright
        if (! rangeStrip.isEmpty())
        {
            auto r = rangeStrip.toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (c.line); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
            const auto in = r.reduced (4.0f, 5.0f);
            const double len = jmax (1.0, songSeconds);
            auto xOf = [&] (double t) { return in.getX() + (float) (t / len) * in.getWidth(); };
            const int n = (int) density.size();
            for (int i = 0; i < n; ++i)
            {
                const double t = (i + 0.5) * len / n;
                bool inside = false;
                for (auto& rg : rangesShown) inside = inside || (t >= rg.getStart() && t < rg.getEnd());
                const float h = jmax (1.5f, density[(size_t) i] * in.getHeight()), w = in.getWidth() / (float) n;
                g.setColour (c.neutralFill.withAlpha (inside ? 0.62f : 0.18f));
                g.fillRoundedRectangle (in.getX() + (float) i * w + 0.5f, in.getCentreY() - h * 0.5f, jmax (1.0f, w - 1.5f), h, 1.0f);
            }
            for (auto& rg : rangesShown)
                if (rg.getStart() > 0.01 || rg.getEnd() < len - 0.01)
                    for (double t : { rg.getStart(), rg.getEnd() })
                    { g.setColour (c.neutralFill); g.fillRect (jlimit (in.getX(), in.getRight() - 1.5f, xOf (t)), r.getY() + 3.0f, 1.5f, r.getHeight() - 6.0f); }
        }
        // the footer
        g.setColour (c.bg2.darker (0.15f)); g.fillRect (footer);
        g.setColour (c.line); g.fillRect (footer.withHeight (1));
        auto sr = summaryArea;
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
        g.drawText (summaryTitle, sr.removeFromTop (18), Justification::centredLeft, true);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (queueMsg.isNotEmpty() ? queueMsg : summary, sr.withTrimmedLeft (thenB.getWidth() + 10), Justification::centredLeft, true);
    }

    void resized() override
    {
        labels.clear(); cards.clear();
        auto all = getLocalBounds();
        auto left = [this] (const String& t, Rectangle<int> a) { labels.push_back ({ t, a, false }); };
        auto right = [this] (const String& t, Rectangle<int> a) { labels.push_back ({ t, a, true }); };
        {
            auto pr = all.removeFromTop (50).reduced (16, 11);
            left ("Presets", pr.removeFromLeft (62));
            presetPills.setBounds (pr);
            presetLine = 50;
        }
        footer = all.removeFromBottom (62);
        {
            auto f = footer.reduced (16, 14);
            renderB.setBounds (f.removeFromRight (104)); f.removeFromRight (8);        // (2026-12-26, design-26)
            cancelB.setBounds (f.removeFromRight (90)); f.removeFromRight (8);
            queueB.setBounds (f.removeFromRight (104)); f.removeFromRight (12);
            summaryArea = f.expanded (0, 3);
            thenB.setBounds (summaryArea.withTrimmedTop (18).withWidth (thenB.wanted()));
        }
        auto r = all.reduced (16, 12);
        auto card = [&] (Rectangle<int> area, const String& title, const String& note = {}) { cards.push_back ({ area, title, note }); return area.reduced (14, 0).withTrimmedTop (36).withTrimmedBottom (10); };
        auto a = r.removeFromLeft ((r.getWidth() - 12) / 2); r.removeFromLeft (12);
        auto b = r;
        const int src = parts_();

        // WHAT
        {
            auto w = card (a.removeFromTop (170), "WHAT", "tick as many as you want"); a.removeFromTop (12);
            const int rowH = 30, field = 226;
            auto line = [&] (ToggleButton& t) { auto rr = w.removeFromTop (rowH); t.setBounds (rr.removeFromLeft (150).withSizeKeepingCentre (150, 26)); return rr; };
            right ("everything that plays", line (mixT));
            vocalB.setBounds (line (instT).removeFromRight (field).withSizeKeepingCentre (field, 26));
            right (vocalText (true), line (acapT));
            stemsBox.setBounds (line (stemsT).removeFromRight (field).withSizeKeepingCentre (field, 26));
        }
        // RANGE
        {
            auto w = card (a.removeFromTop (176), "RANGE", rangeText); a.removeFromTop (12);
            rangeSeg.setBounds (w.removeFromTop (30)); w.removeFromTop (8);
            rangeStrip = w.removeFromTop (48); w.removeFromTop (12);
            auto rr = w.removeFromTop (28);
            left ("Tail", rr.removeFromLeft (34));
            tailBox.setBounds (rr.removeFromLeft (96).withSizeKeepingCentre (96, 26)); rr.removeFromLeft (16);
            trimT.setBounds (rr.removeFromLeft (124)); wrapT.setBounds (rr.removeFromLeft (150));
        }
        // LOUDNESS
        {
            const bool several = (src & (partMix | partInstrumental | partACappella)) != 0 && ! isPowerOfTwo (src & 7);
            auto w = card (a, "LOUDNESS", onlyStems() ? "stems keep their level, so they add up" : several ? "one gain for all, the balance stays" : String());
            levelSeg.setBounds (w.removeFromTop (30)); w.removeFromTop (8);
            auto rr = w.removeFromTop (26);
            masterFxT.setBounds (rr.removeFromLeft (142));
            ditherT.setVisible (! formatIsLossy() && bitsBox.getSelectedItemIndex() == 0);
            realT.setBounds (rr.removeFromLeft (252)); ditherT.setBounds (rr);
        }
        // FORMAT
        {
            auto w = card (b.removeFromTop (112), "FORMAT"); b.removeFromTop (12);
            const bool lossy = formatIsLossy();
            bitsBox.setVisible (! lossy && fmt() != ogg); qualityBox.setVisible (lossy && fmt() != ogg);
            auto r1 = w.removeFromTop (28); w.removeFromTop (8);
            formatBox.setBounds (r1.removeFromLeft (104)); r1.removeFromLeft (8);
            if (fmt() != ogg) { (lossy ? qualityBox : bitsBox).setBounds (r1.removeFromLeft (108)); r1.removeFromLeft (8); }
            chanBox.setBounds (r1.removeFromRight (92)); r1.removeFromRight (8);
            rateBox.setBounds (r1);
            auto r2 = w.removeFromTop (28);
            const bool two = secondBox.getSelectedItemIndex() > 0;
            secondBox.setVisible (! lossy); secondQBox.setVisible (! lossy && two); secondX.setVisible (! lossy && two);
            if (! lossy)
            {
                secondBox.setBounds (r2.removeFromLeft (two ? 104 : 160)); r2.removeFromLeft (8);
                if (two)
                {
                    secondQBox.setBounds (r2.removeFromLeft (108)); r2.removeFromLeft (10);
                    secondX.setBounds (r2.removeFromRight (28));
                    left ("from the same render", r2);
                }
            }
            else left ("A second format goes with WAV, AIFF or FLAC", r2);
        }
        // WHERE
        {
            auto w = card (b.removeFromTop (recentShown.isEmpty() ? 116 : 148), "WHERE"); b.removeFromTop (12);
            nameF.setBounds (w.removeFromTop (30)); w.removeFromTop (8);
            folderB.setBounds (w.removeFromTop (30)); w.removeFromTop (8);
            recentPills.setVisible (! recentShown.isEmpty());
            if (! recentShown.isEmpty()) { auto rr = w.removeFromTop (24); left ("Last used", rr.removeFromLeft (70)); recentPills.setBounds (rr); }
        }
        // FILES
        {
            auto w = card (b, "FILES", filesList.rows.empty() ? String() : "made when you press Render");
            filesPort.setBounds (w);
            filesList.setSize (w.getWidth() - (filesList.wantedHeight() > w.getHeight() ? filesPort.getScrollBarThickness() + 2 : 0), jmax (w.getHeight(), filesList.wantedHeight()));
        }
    }

    // UI test: name + render
    void debugRun (const String& name)
    {
        // (test hook) the source and the format can be chosen by environment: MAXSTUDIO_RENDER_SRC / _FMT = item index
        auto env = [] (const char* n) { return SystemStats::getEnvironmentVariable (n, {}); };
        auto pick = [&] (ComboBox& b, const char* n) { auto v = env (n); if (v.isNotEmpty()) b.setSelectedItemIndex (v.getIntValue(), sendNotificationSync); };
        if (auto v = env ("MAXSTUDIO_RENDER_SRC"); v.isNotEmpty()) { const int s = v.getIntValue(); setParts (s == 0 ? partMix : partStems); if (s > 0) stemsBox.setSelectedItemIndex (s - 1, sendNotificationSync); }
        if (auto v = env ("MAXSTUDIO_RENDER_PARTS"); v.isNotEmpty()) setParts (v.getIntValue());
        if (auto v = env ("MAXSTUDIO_RENDER_VOCAL"); v.isNotEmpty())
        {
            StringArray ids;
            for (auto* t : te::getAllTracks (project.getEdit())) if (StringArray::fromTokens (v, ",", {}).contains (t->getName())) ids.add (t->itemID.toString());
            setVocal (ids);
        }
        if (auto v = env ("MAXSTUDIO_RENDER_MASTERFX"); v.isNotEmpty()) masterFxT.setToggleState (v == "1", sendNotificationSync);
        pick (formatBox, "MAXSTUDIO_RENDER_FMT"); pick (chanBox, "MAXSTUDIO_RENDER_CH"); pick (levelBox, "MAXSTUDIO_RENDER_LEVEL"); pick (rateBox, "MAXSTUDIO_RENDER_RATE");
        pick (bitsBox, "MAXSTUDIO_RENDER_BITS"); pick (secondBox, "MAXSTUDIO_RENDER_SECOND");
        nameF.ed.setText (name, true);
        updateSummary();
        for (auto& f : filesList.rows) std::cout << "RENDERLIST " << f.name << " | " << f.kind << " | " << f.size << std::endl;
        if (env ("MAXSTUDIO_RENDER_QUEUE").isNotEmpty()) { addPiecesToQueue(); std::cout << "RENDERQUEUE " << queueMsg << std::endl; return; }
        renderB.triggerClick();
    }

    // (2026-12-26, render-settings-42) Return renders
    bool keyPressed (const KeyPress& k) override { if (k != KeyPress::returnKey || busy) return false; renderB.triggerClick(); return true; }

    // opened from a clip's menu: the range is "each selected clip" for this time only (not remembered as the default)
    void showEachSelectedClip()
    {
        rangeBox.setSelectedItemIndex (4, dontSendNotification);
        rangeSeg.repaint();
        updateSummary();
    }

private:
    Project& project;
    std::function<void (const String&)> status;
    QueueHooks queue;
    bool busy = false;
    String rangeKey;
    String queueMsg;               // shown in the footer in place of the usual hint (queue answers); cleared when a setting changes
    ComboBox stemsBox, rangeBox, formatBox, bitsBox, rateBox, chanBox, levelBox, tailBox, qualityBox, secondBox, secondQBox;
    ToggleButton mixT, instT, acapT, stemsT, masterFxT, ditherT, wrapT, trimT, realT;
    struct Bound { String key; ComboBox* box; int def; };
    struct BoundT { String key; ToggleButton* t; bool def; };
    std::vector<Bound> combos; std::vector<BoundT> toggles;       // (what a preset holds)

    // a field that opens a menu: a dim word, the value, the two small arrows of the boxes
    struct Field : public UI::FlatButton
    {
        Field (const String& labelText) : UI::FlatButton (""), label (labelText) {}
        String label;
        void paintButton (Graphics& g, bool over, bool) override
        {
            const float a = isEnabled() ? 1.0f : 0.45f;
            g.setColour (P().bg3.brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 7.0f);
            if (UI::TabFocus::has (*this)) { g.setColour (P().accent2); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 7.0f, 1.5f); }
            auto r = getLocalBounds().reduced (10, 0);
            const auto c = Point<float> ((float) getWidth() - 11.0f, (float) getHeight() * 0.5f);
            Path ch; ch.startNewSubPath (c.x - 3.0f, c.y - 2.0f); ch.lineTo (c.x, c.y - 5.0f); ch.lineTo (c.x + 3.0f, c.y - 2.0f);
            ch.startNewSubPath (c.x - 3.0f, c.y + 2.0f); ch.lineTo (c.x, c.y + 5.0f); ch.lineTo (c.x + 3.0f, c.y + 2.0f);
            g.setColour (P().text2.withMultipliedAlpha (a)); g.strokePath (ch, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
            r.removeFromRight (14);
            const FontOptions f (UI::fs (12.5f)); g.setFont (f);
            g.setColour (P().text3.withMultipliedAlpha (a));
            g.drawText (label, r.removeFromLeft (GlyphArrangement::getStringWidthInt (f, label) + 8), Justification::centredLeft);
            g.setColour (P().text.withMultipliedAlpha (a)); g.drawFittedText (getButtonText(), r, Justification::centredLeft, 1, 0.8f);
        }
    };
    Field vocalB { "without" }, folderB { "Folder" };

    // the file name: its parts as small plates; a click makes it a line of text, "+" adds a part
    struct NameField : public Component, public SettableTooltipClient
    {
        TextEditor ed;
        std::function<void()> onChange, onReturn;
        struct Token { const char* code; const char* name; };
        static const std::vector<Token>& tokens()
        {
            static const std::vector<Token> t { { "$project", "Song name" }, { "$part", "Part" }, { "$region", "Marker / clip" }, { "$track", "Track" }, { "$bpm", "Tempo" }, { "$key", "Key" }, { "$date", "Date" } };
            return t;
        }
        NameField()
        {
            addChildComponent (ed);
            UI::styleField (ed);
            ed.onTextChange = [this] { if (onChange) onChange(); repaint(); };
            ed.onReturnKey = [this] { finish(); if (onReturn) onReturn(); };
            ed.onEscapeKey = [this] { finish(); };
            ed.onFocusLost = [this] { finish(); };
            setTooltip ("Click to type; + adds the song name, the part, the tempo, the date ...");
            setWantsKeyboardFocus (true);
        }
        void finish() { ed.setVisible (false); repaint(); }
        void edit() { ed.setVisible (true); ed.grabKeyboardFocus(); ed.setCaretPosition (ed.getText().length()); }
        void focusGained (FocusChangeType t) override { if (t == focusChangedByTabKey) edit(); }
        void resized() override { ed.setBounds (getLocalBounds().withTrimmedRight (32)); }
        void paint (Graphics& g) override
        {
            auto& c = P();
            auto r = getLocalBounds().toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (r, 6.0f);
            g.setColour (c.line.brighter (0.1f)); g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (16.0f))); g.drawText ("+", getLocalBounds().removeFromRight (32), Justification::centred);
            if (ed.isVisible()) return;
            const FontOptions f (UI::fs (12.5f)); g.setFont (f);
            float x = 7.0f; const float end = r.getRight() - 34.0f;
            auto rest = ed.getText();
            while (rest.isNotEmpty() && x < end)
            {
                int at = rest.length(); const Token* tok = nullptr;
                for (auto& t : tokens()) if (const int i = rest.indexOf (t.code); i >= 0 && i < at) { at = i; tok = &t; }
                if (const auto plain = rest.substring (0, at); plain.trim().isNotEmpty())
                {
                    const float w = (float) GlyphArrangement::getStringWidthInt (f, plain.trim()) + 4.0f;
                    g.setColour (c.text); g.drawText (plain.trim(), Rectangle<float> (x, 0, jmin (w, end - x), r.getHeight()), Justification::centredLeft, true);
                    x += w + 4.0f;
                }
                if (tok == nullptr) break;
                const float w = (float) GlyphArrangement::getStringWidthInt (f, tok->name) + 16.0f;
                if (x + w > end) break;
                Rectangle<float> pr (x, 5.0f, w, r.getHeight() - 10.0f);
                g.setColour (c.bg3.brighter (0.06f)); g.fillRoundedRectangle (pr, 4.0f);
                g.setColour (c.text); g.drawText (tok->name, pr, Justification::centred);
                x += w + 6.0f;
                rest = rest.substring (at + String (tok->code).length());
            }
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (e.x < getWidth() - 32) { edit(); return; }
            PopupMenu m;
            for (auto& t : tokens())
                m.addItem (t.name, ! ed.getText().contains (t.code), false, [sp = SafePointer<NameField> (this), code = String (t.code)] { if (sp != nullptr) sp->ed.setText ((sp->ed.getText().trimEnd() + " " + code).trim(), true); });
            m.addSeparator();
            m.addItem ("Back to the Usual Name", [sp = SafePointer<NameField> (this)] { if (sp != nullptr) sp->ed.setText ("$project $part $region", true); });
            m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (getLocalBounds().removeFromRight (32))));
        }
    } nameF;

    // the files that Render will make
    struct FilesList : public Component
    {
        struct Row { String name, kind, size; bool replaces = false; };
        std::vector<Row> rows; String empty;
        static constexpr int rowH = 26;
        int wantedHeight() const { return (int) rows.size() * rowH; }
        void paint (Graphics& g) override
        {
            auto& c = P();
            const FontOptions f (UI::fs (12.5f)), s (UI::fs (11.5f));
            if (rows.empty()) { g.setColour (c.text3); g.setFont (f); g.drawFittedText (empty, getLocalBounds().withHeight (44), Justification::topLeft, 2); return; }
            auto clip = g.getClipBounds();
            for (int i = jmax (0, clip.getY() / rowH); i < (int) rows.size() && i * rowH < clip.getBottom(); ++i)
            {
                auto& w = rows[(size_t) i];
                Rectangle<int> r (0, i * rowH, getWidth(), rowH);
                if (i > 0) { g.setColour (c.line); g.fillRect (r.withHeight (1)); }
                g.setFont (s); g.setColour (c.text3);
                g.drawText (w.size, r.removeFromRight (62), Justification::centredRight);
                g.drawText (w.kind, r.removeFromRight (48), Justification::centredRight);
                if (w.replaces) { g.setColour (c.text2); g.drawText ("replaces", r.removeFromRight (62), Justification::centredRight); }
                g.setFont (f); g.setColour (c.text);
                g.drawText (w.name, r, Justification::centredLeft, true);
            }
        }
    } filesList;
    Viewport filesPort;

    // "Then: show in Finder": what happens after the render
    struct ThenButton : public UI::FlatButton
    {
        using UI::FlatButton::FlatButton;
        int wanted() const { return GlyphArrangement::getStringWidthInt (FontOptions (UI::fs (11.5f)), getButtonText()) + 16; }
        void paintButton (Graphics& g, bool over, bool) override
        {
            g.setColour (over || UI::TabFocus::has (*this) ? P().text : P().text2); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (getButtonText(), getLocalBounds(), Justification::centredLeft, true);
            const float x = (float) getWidth() - 8.0f, y = (float) getHeight() * 0.5f;
            Path p; p.startNewSubPath (x - 3.0f, y - 1.5f); p.lineTo (x, y + 1.5f); p.lineTo (x + 3.0f, y - 1.5f);
            g.strokePath (p, PathStrokeType (1.3f, PathStrokeType::curved, PathStrokeType::rounded));
        }
    } thenB { "" };
    struct CrossButton : public UI::FlatButton
    {
        using UI::FlatButton::FlatButton;
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre (8.0f, 8.0f);
            g.setColour (over ? P().text : P().text2);
            g.drawLine ({ r.getTopLeft(), r.getBottomRight() }, 1.4f); g.drawLine ({ r.getTopRight(), r.getBottomLeft() }, 1.4f);
        }
    } secondX { "" };

    UI::FlatButton renderB { "Render" }, queueB { "Add to Render Queue" }, cancelB { "Cancel" };
    RenderPills presetPills, recentPills;
    StringArray presetNames, presetTexts, recentShown;
    File folder; bool intoProject = false;
    String summary, summaryTitle, rangeText;
    Rectangle<int> summaryArea, footer, rangeStrip;
    int presetLine = 50;
    struct Label { String text; Rectangle<int> area; bool right; };
    std::vector<Label> labels;
    struct Card { Rectangle<int> area; String title, note; };
    std::vector<Card> cards;
    std::vector<Range<double>> rangesShown;
    std::vector<float> density;
    double songSeconds = 0;
    RenderChoice rangeSeg { rangeBox, { "Song", "Cycle", "Selection", "Markers", "Clips" } };
    RenderChoice levelSeg { levelBox, { "As it is", String (CharPointer_UTF8 ("Peak \xe2\x88\x92" "1 dB")), String (CharPointer_UTF8 ("\xe2\x88\x92" "14 LUFS")),
                                        String (CharPointer_UTF8 ("\xe2\x88\x92" "9 LUFS")), "More" }, false, { 0, 2, 3, 5 } };
    std::unique_ptr<FileChooser> chooser;
    String lastError;
    StringArray notes;             // what the read-back of the rendered files found (clipping, loudness not reached)

    //============================================================================== what is ticked, and the vocal
    int parts_() const { return (mixT.getToggleState() ? partMix : 0) | (instT.getToggleState() ? partInstrumental : 0) | (acapT.getToggleState() ? partACappella : 0) | (stemsT.getToggleState() ? partStems : 0); }
    void setParts (int p)
    {
        mixT.setToggleState ((p & partMix) != 0, dontSendNotification); instT.setToggleState ((p & partInstrumental) != 0, dontSendNotification);
        acapT.setToggleState ((p & partACappella) != 0, dontSendNotification); stemsT.setToggleState ((p & partStems) != 0, dontSendNotification);
        Settings::get().setValue ("render.parts", parts_());
    }
    int stemsMode() const { return stemsT.getToggleState() ? stemsBox.getSelectedItemIndex() + 1 : 0; }     // (0 none, 1 every track, 2 selected, 3 selected as one file)
    bool onlyStems() const { return parts_() == partStems && stemsMode() != 3; }

    static bool hasReturn (te::Track& t) { for (auto* p : t.pluginList) if (dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr) return true; return false; }
    static bool looksSung (te::Track& t)
    {
        const auto icon = t.state.getProperty (IDs::trackIcon).toString();
        if (icon == "vocal" || icon == "choir") return true;
        if (icon == "sax" || icon == "trumpet") return false;
        return StretchModes::isVoiceTrack (&t) || t.getName().containsIgnoreCase ("vokal");
    }
    // the vocal of the song: chosen by hand (kept in the project), otherwise found by names and icons - a vocal folder before the tracks in it
    StringArray vocalIds()
    {
        auto& edit = project.getEdit();
        if (edit.state.hasProperty ("maxRenderVocal"))
        {
            StringArray out;
            for (auto& id : StringArray::fromTokens (edit.state["maxRenderVocal"].toString(), ",", {}))
                if (te::findTrackForID (edit, te::EditItemID::fromString (id)) != nullptr) out.add (id);
            if (! out.isEmpty()) return out;
        }
        StringArray out;
        for (auto* t : te::getAllTracks (edit))
        {
            if (! (t->isAudioTrack() || t->isFolderTrack()) || hasReturn (*t) || ! looksSung (*t)) continue;
            bool inside = false;
            for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) inside = inside || out.contains (p->itemID.toString());
            if (! inside) out.add (t->itemID.toString());
        }
        return out;
    }
    void setVocal (const StringArray& ids)
    {
        auto& s = project.getEdit().state;
        if (ids.isEmpty()) s.removeProperty ("maxRenderVocal", nullptr); else s.setProperty ("maxRenderVocal", ids.joinIntoString (","), nullptr);
        updateSummary();
    }
    String vocalText (bool only)
    {
        const auto ids = vocalIds();
        if (ids.isEmpty()) return only ? String ("choose the vocal above") : String (CharPointer_UTF8 ("choose the vocal\xe2\x80\xa6"));
        String t;
        if (auto* f = te::findTrackForID (project.getEdit(), te::EditItemID::fromString (ids[0]))) t = f->getName() + (f->isFolderTrack() ? " (folder)" : "");
        if (ids.size() > 1) t = t + " + " + String (ids.size() - 1) + " more";
        return only ? "only " + t : t;
    }
    void chooseVocal()
    {
        PopupMenu m;
        auto& edit = project.getEdit();
        const auto now = vocalIds();
        const bool own = edit.state.hasProperty ("maxRenderVocal");
        m.addSectionHeader ("Which tracks are the vocal?");
        m.addItem ("Found by the Track Names", true, ! own, [this] { setVocal ({}); });
        m.addSeparator();
        for (auto* t : te::getAllTracks (edit))
        {
            if (! (t->isAudioTrack() || t->isFolderTrack()) || hasReturn (*t)) continue;
            int depth = 0; bool covered = false;
            for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) { ++depth; covered = covered || now.contains (p->itemID.toString()); }
            const auto id = t->itemID.toString();
            m.addItem (String::repeatedString ("    ", depth) + t->getName() + (t->isFolderTrack() ? "  (folder)" : ""), ! covered, covered || now.contains (id),
                       [this, now, id] { auto n = now; if (n.contains (id)) n.removeString (id); else n.add (id); setVocal (n); });
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&vocalB).withMinimumWidth (vocalB.getWidth()));
    }

    //============================================================================== presets
    // everything but the name and the folder, as one line of text
    String settingsText() const
    {
        StringArray s { "parts=" + String (parts_()) };
        for (auto& b : combos) s.add (b.key + "=" + String (b.box->getSelectedItemIndex()));
        for (auto& t : toggles) s.add (t.key + "=" + String ((int) t.t->getToggleState()));
        return s.joinIntoString (";");
    }
    // a preset names only what it sets; the rest goes to its usual value
    String fullText (const String& preset) const
    {
        StringPairArray p;
        for (auto& e : StringArray::fromTokens (preset, ";", {})) p.set (e.upToFirstOccurrenceOf ("=", false, false), e.fromFirstOccurrenceOf ("=", false, false));
        StringArray s { "parts=" + p.getValue ("parts", "1") };
        for (auto& b : combos) s.add (b.key + "=" + String (jlimit (0, b.box->getNumItems() - 1, p.getValue (b.key, String (b.def)).getIntValue())));
        for (auto& t : toggles) s.add (t.key + "=" + p.getValue (t.key, String ((int) t.def)));
        return s.joinIntoString (";");
    }
    void applyPreset (const String& preset)
    {
        StringPairArray p;
        for (auto& e : StringArray::fromTokens (fullText (preset), ";", {})) p.set (e.upToFirstOccurrenceOf ("=", false, false), e.fromFirstOccurrenceOf ("=", false, false));
        setParts (p["parts"].getIntValue());
        for (auto& b : combos) { b.box->setSelectedItemIndex (p[b.key].getIntValue(), dontSendNotification); Settings::get().setValue ("render." + b.key, b.box->getSelectedItemIndex()); }
        for (auto& t : toggles) { t.t->setToggleState (p[t.key] == "1", dontSendNotification); Settings::get().setValue ("render." + t.key, t.t->getToggleState()); }
        rangeSeg.repaint(); levelSeg.repaint();
        updateSummary();
    }
    static int builtInPresets() { return 4; }
    void loadPresets()
    {
        presetNames = { "Release", "Quick MP3", "Stems for Mixing", "Loop" };
        presetTexts = { "parts=7;bits=1;second=1", "parts=1;format=4", "parts=8;stems=0;bits=1", "parts=1;range=1;tail=2;wrap=1" };
        for (auto& l : StringArray::fromLines (Settings::get().getValue ("render.presets")))
            if (l.contains ("\t")) { presetNames.add (l.upToFirstOccurrenceOf ("\t", false, false)); presetTexts.add (l.fromFirstOccurrenceOf ("\t", false, false)); }
    }
    void storePresets()
    {
        StringArray l;
        for (int i = builtInPresets(); i < presetNames.size(); ++i) l.add (presetNames[i] + "\t" + presetTexts[i]);
        Settings::get().setValue ("render.presets", l.joinIntoString ("\n"));
        updateSummary();
    }
    void savePreset()
    {
        auto* w = new AlertWindow ("Save These Settings", "What, range, loudness and format - not the name and the folder.", MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", "", "Name");
        w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([sp = SafePointer<RenderDialog> (this), w] (int r)
        {
            const auto n = w->getTextEditorContents ("name").replaceCharacters ("\t\r\n", "   ").trim().substring (0, 40);
            if (r != 1 || sp == nullptr || n.isEmpty()) return;
            int at = -1;
            for (int i = builtInPresets(); i < sp->presetNames.size(); ++i) if (sp->presetNames[i].equalsIgnoreCase (n)) at = i;
            if (at >= 0) sp->presetTexts.set (at, sp->settingsText()); else { sp->presetNames.add (n); sp->presetTexts.add (sp->settingsText()); }
            sp->storePresets();
        }), true);
        if (auto* e = w->getTextEditor ("name")) e->grabKeyboardFocus();
    }
    void presetMenu (int i)
    {
        if (i < builtInPresets() || i >= presetNames.size()) return;
        PopupMenu m;
        const auto n = presetNames[i];
        m.addItem ("Put the Settings of Now into \"" + n + "\"", [this, n] { if (const int k = presetNames.indexOf (n); k >= builtInPresets()) { presetTexts.set (k, settingsText()); storePresets(); } });
        m.addItem ("Delete \"" + n + "\"", [this, n] { if (const int k = presetNames.indexOf (n); k >= builtInPresets()) { presetNames.remove (k); presetTexts.remove (k); storePresets(); } });
        m.showMenuAsync (PopupMenu::Options().withMousePosition());
    }

    //============================================================================== after the render
    static bool addsToProject() { return Settings::get().getBoolValue ("render.addToProject", false); }
    static bool reveals() { return Settings::get().getBoolValue ("render.reveal", true); }
    void thenMenu()
    {
        PopupMenu m;
        auto item = [&] (const String& t, const char* key, bool on) { m.addItem (t, true, on, [this, key, on] { Settings::get().setValue (key, ! on); updateSummary(); }); };
        item ("Show in Finder", "render.reveal", reveals());
        item ("Add the Files to the Project", "render.addToProject", addsToProject());
        m.addSeparator();
        item ("Replace a File of the Same Name (the old one goes to the Trash)", "render.replace", replaces());
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&thenB));
    }

    enum Fmt { wav, aiff, flac, ogg, mp3, m4a };

    static File lameBinary()
    {
        for (auto p : { "/opt/homebrew/bin/lame", "/usr/local/bin/lame", "/usr/bin/lame" })
            if (File (p).existsAsFile()) return File (p);
        return {};
    }

    static StringArray formatNames()
    {
        StringArray s { "WAV", "AIFF", "FLAC", "OGG Vorbis" };
       #if MAXSTUDIO_LAME
        s.add ("MP3");
       #else
        s.add (lameBinary().existsAsFile() ? "MP3" : "MP3 (install lame)");
       #endif
        s.add ("M4A (AAC)");
        return s;
    }

    Fmt fmt() const { return (Fmt) jlimit (0, 5, formatBox.getSelectedItemIndex()); }
    bool formatIsLossy() const { auto f = fmt(); return f == ogg || f == mp3 || f == m4a; }
    static String extOf (Fmt f) { const char* e[] = { ".wav", ".aif", ".flac", ".ogg", ".mp3", ".m4a" }; return e[f]; }

    // (user 2026-11-17 22:24) where: the project's own folder (its "Renders" folder, beside the project file), the last
    // folder chosen, or another one
    File projectRenders() const { const auto f = project.getFile(); return f == File() ? File() : f.getParentDirectory().getChildFile ("Renders"); }
    File target() const { return intoProject && projectRenders() != File() ? projectRenders() : folder; }
    void chooseFolder()
    {
        PopupMenu m;
        const auto pr = projectRenders();
        m.addItem ("Project Folder" + (pr != File() ? "  (" + pr.getParentDirectory().getFileName() + "/Renders)" : String ("  (save the project first)")),
                   pr != File(), intoProject, [this] { intoProject = true; Settings::get().setValue ("render.intoProject", true); updateSummary(); });
        m.addItem ("Folder: " + folder.getFullPathName(), true, ! intoProject, [this] { intoProject = false; Settings::get().setValue ("render.intoProject", false); updateSummary(); });
        // (user 2026-12-26 22:04) the folders rendered into last, newest first
        bool head = false;
        for (auto& path : recentFolders())
        {
            const File f (path);
            if (f == folder || f == pr) continue;
            if (! head) { m.addSectionHeader ("Last Used"); head = true; }
            m.addItem (f.getParentDirectory().getFileName() + "/" + f.getFileName(), true, false, [this, f] { useFolder (f); });
        }
        m.addSeparator();
        m.addItem (String (CharPointer_UTF8 ("Choose Another Folder\xe2\x80\xa6")), [this] { pickFolder(); });
        m.addSeparator();
        m.addItem ("Replace a file of the same name (the old one goes to the Trash)", true, replaces(), [this] { Settings::get().setValue ("render.replace", ! replaces()); updateSummary(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&folderB));
    }
    static StringArray recentFolders()
    {
        auto a = StringArray::fromLines (Settings::get().getValue ("render.recentFolders"));
        a.removeEmptyStrings();
        for (int i = a.size(); --i >= 0;) if (! File::isAbsolutePath (a[i]) || ! File (a[i]).isDirectory()) a.remove (i);     // (a drive that is not plugged in is only left out of the menu)
        return a;
    }
    static void rememberFolder (const File& f)
    {
        auto a = StringArray::fromLines (Settings::get().getValue ("render.recentFolders"));
        a.removeEmptyStrings();
        a.removeString (f.getFullPathName());
        a.insert (0, f.getFullPathName());
        if (a.size() > 10) a.removeRange (10, a.size() - 10);
        Settings::get().setValue ("render.recentFolders", a.joinIntoString ("\n"));
    }
    void useFolder (const File& f)
    {
        folder = f; intoProject = false;
        Settings::get().setValue ("render.folder", folder.getFullPathName());
        Settings::get().setValue ("render.intoProject", false);
        updateSummary();
    }
    void pickFolder()
    {
        chooser = std::make_unique<FileChooser> ("Render into this folder", folder);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            if (fc.getResult().isDirectory())
            useFolder (fc.getResult());
        });
    }

    void close()
    {
        if (auto* w = findParentComponentOfClass<DialogWindow>()) w->exitModalState (0);
        else if (auto* d = findParentComponentOfClass<DocumentWindow>()) d->closeButtonPressed();
    }

    //==============================================================================
    struct Job { String trackName, regionName; te::TimeRange range; juce::BigInteger tracks; bool master = true; StringArray ids; int part = 0; bool stem = false; };      // (ids: the tracks of a stem, for the queue)

    Array<te::Track*> sourceTracks (int mode)
    {
        auto& edit = project.getEdit();
        Array<te::Track*> out;
        if (mode == 1)
        {
            // (2026-12-24: a muted track gave a silent file) (2026-12-26, sound-10) the files add up to the mix: a track that plays into another
            // track is in the file of that one (with its fader and effects), so it gets none of its own; nor one that has no output
            for (auto t : te::getAudioTracks (edit))
                if (! t->isMuted (true) && hasSound (*t) && t->getOutput().getDestinationTrack() == nullptr && ! t->getOutput().outputsToNone()) out.add (t);
        }
        else if (mode == 2 || mode == 3)
        {
            for (auto t : project.getSelection().getItemsOfType<te::Track>()) out.add (t);
            if (out.isEmpty() && project.selectedTrack != nullptr) out.add (project.selectedTrack.get());
            if (mode == 2) for (int i = out.size(); --i >= 0;) if (out[i]->isMuted (true)) out.remove (i);       // (2026-12-26, render-settings-25: as in mode 1; run() names them)
        }
        return out;
    }

    // (2026-12-26, sound-10) it has clips, is a bus, or something that sounds plays into it
    static bool hasSound (te::AudioTrack& t, int depth = 0)
    {
        if (! t.getClips().isEmpty() || TrackHelpers::roleOf (t) == "bus") return true;
        if (depth < 16)
            for (auto* in : t.getInputTracks())
                if (auto* at = dynamic_cast<te::AudioTrack*> (in); at != nullptr && ! at->isMuted (true) && hasSound (*at, depth + 1)) return true;
        return false;
    }

    // which tracks are in the stem of another one, and which are in none: a line for the end of the render
    StringArray stemNotes (int mode)
    {
        StringArray n, noOutput;
        const auto ts = sourceTracks (mode);
        for (auto* t : te::getAudioTracks (project.getEdit()))
        {
            if (t->isMuted (true) || ! hasSound (*t)) continue;
            auto* to = t->getOutput().getDestinationTrack();
            for (int i = 0; to != nullptr && i < 16 && ! ts.contains (to); ++i) to = to->isMuted (true) ? nullptr : to->getOutput().getDestinationTrack();
            if (to != nullptr) n.add (t->getName() + " is in the stem of " + to->getName() + (ts.contains (t) ? " too" : ""));
            else if (mode == 1 && t->getOutput().outputsToNone()) noOutput.add (t->getName());
        }
        if (! noOutput.isEmpty()) n.add ("No output, so not in the mix and no stem: " + noOutput.joinIntoString (", "));
        return n;
    }

    // (2026-12-26, render-settings-25) the names of the muted tracks among those chosen: no stem of their own, silent in a mix
    String mutedNames (int mode)
    {
        StringArray n;
        if (mode == 1) { for (auto t : te::getAudioTracks (project.getEdit())) if (t->isMuted (true) && (! t->getClips().isEmpty() || (! t->getInputTracks().isEmpty() && hasSound (*t)))) n.add (t->getName()); }
        else if (mode >= 2)
        {
            auto ts = project.getSelection().getItemsOfType<te::Track>();
            for (auto t : ts) if (t->isMuted (true)) n.add (t->getName());
            if (ts.isEmpty() && project.selectedTrack != nullptr && project.selectedTrack->isMuted (true)) n.add (project.selectedTrack->getName());
        }
        return n.joinIntoString (", ");
    }

    juce::BigInteger bitsFor (const Array<te::Track*>& ts) { return bitsFor (project.getEdit(), ts); }
    static juce::BigInteger bitsFor (te::Edit& edit, const Array<te::Track*>& ts)
    {
        auto all = te::getAllTracks (edit);
        juce::BigInteger b;
        for (auto* t : ts)
        {
            if (auto i = all.indexOf (t); i >= 0) b.setBit (i);
            if (auto f = dynamic_cast<te::FolderTrack*> (t))
                for (auto sub : f->getAllSubTracks (true)) if (auto i = all.indexOf (sub); i >= 0) b.setBit (i);
            for (auto p = t->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
                if (auto i = all.indexOf (p); i >= 0) b.setBit (i);
        }
        return b;
    }

    Array<std::pair<String, te::TimeRange>> ranges()
    {
        auto& edit = project.getEdit();
        auto& tr = edit.getTransport();
        Array<std::pair<String, te::TimeRange>> out;
        auto song = te::TimeRange (te::TimePosition(), edit.getLength());
        switch (rangeBox.getSelectedItemIndex())
        {
            case 1: out.add ({ "cycle", tr.getLoopRange() }); break;
            case 2:
            {
                auto s = (double) edit.state.getProperty ("maxMarqueeStart", -1.0), e = (double) edit.state.getProperty ("maxMarqueeEnd", -1.0);
                auto loop = tr.getLoopRange();
                if (s >= 0 && e > s) out.add ({ "selection", te::TimeRange (te::TimePosition::fromSeconds (s), te::TimePosition::fromSeconds (e)) });
                else if (s >= 0) out.add ({ "selection", te::TimeRange (te::TimePosition::fromSeconds (s), loop.getEnd() > te::TimePosition::fromSeconds (s) ? loop.getEnd() : song.getEnd()) });
                else out.add ({ "cycle", loop });
                break;
            }
            case 3:
            {
                // a marker starts a region that runs to the next marker (or the end of the song)
                auto markers = edit.getMarkerManager().getMarkers();
                std::sort (markers.begin(), markers.end(), [] (auto& a, auto& b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
                for (int i = 0; i < markers.size(); ++i)
                {
                    auto s = markers[i]->getPosition().getStart();
                    auto e = i + 1 < markers.size() ? markers[i + 1]->getPosition().getStart() : song.getEnd();
                    if (e > s) out.add ({ markers[i]->getName(), te::TimeRange (s, e) });
                }
                if (out.isEmpty()) out.add ({ "song", song });
                break;
            }
            case 4:
                for (auto c : project.getSelection().getItemsOfType<te::Clip>()) out.add ({ c->getName(), c->getPosition().time });
                break;                                  // (2026-12-26, render-settings-28: none selected = nothing to render, not the whole song)
            default: out.add ({ "song", song }); break;
        }
        return out;
    }

    static String partName (int part) { return part == 1 ? "Instrumental" : part == 2 ? "A Cappella" : "Mix"; }
    String fileNameFor (const Job& j) const
    {
        auto& edit = project.getEdit();
        auto n = nameF.ed.getText().trim();
        if (n.isEmpty()) n = "$project $part $region";
        // (the word "Mix" only where there is something beside the mix)
        const auto part = j.master ? (j.part == 0 && parts_() == partMix ? String() : partName (j.part)) : j.trackName;
        const bool said = n.contains ("$part") || (n.contains ("$track") && ! j.master);
        n = n.replace ("$project", project.getTitle())
             .replace ("$part", part)
             .replace ("$track", j.master || n.contains ("$part") ? String() : j.trackName)
             .replace ("$region", j.regionName == "song" ? String() : j.regionName)
             .replace ("$bpm", UI::tempoText (edit.tempoSequence.getTempo (0)->getBpm()) + "bpm")      // (2026-12-26, design-9: "127.5", never "127.49999")
             .replace ("$key", edit.state.getProperty ("maxKey").toString())
             .replace ("$date", Time::getCurrentTime().formatted ("%Y-%m-%d"));
        if (! said && part.isNotEmpty() && ! (j.master && j.part == 0)) n << " " << part;
        while (n.contains ("  ")) n = n.replace ("  ", " ");
        n = File::createLegalFileName (n.trim());
        return n.isEmpty() ? String ("Render") : n;
    }

    std::vector<Job> jobs()
    {
        std::vector<Job> out;
        auto& edit = project.getEdit();
        const int parts = parts_(), mode = stemsMode();
        const bool vocal = (parts & (partInstrumental | partACappella)) != 0 && ! vocalIds().isEmpty();
        juce::BigInteger all;
        for (int i = 0, n = te::getAllTracks (edit).size(); i < n; ++i) all.setBit (i);
        for (auto& r : ranges())
        {
            for (int part = 0; part < 3; ++part)
                if ((parts & (1 << part)) != 0 && (part == 0 || vocal))
                { Job j { {}, r.first, r.second, all, true }; j.part = part; out.push_back (j); }
            if (mode == 3)
            {
                const auto ts = sourceTracks (3);
                StringArray ids; for (auto* t : ts) ids.add (t->itemID.toString());
                if (! ts.isEmpty()) out.push_back ({ "selection", r.first, r.second, bitsFor (ts), false, ids });
            }
            else if (mode > 0)
                for (auto* t : sourceTracks (mode))
                { Job j { t->getName(), r.first, r.second, bitsFor ({ t }), false, { t->itemID.toString() } }; j.stem = true; out.push_back (j); }
        }
        return out;
    }
    // the piece(s) the window would render now: a short key, to see when the cycle / selection / clips changed under it
    String currentRangeKey()
    {
        String k = String (rangeBox.getSelectedItemIndex()) + ":" + String (parts_()) + ":" + (vocalText (false) + ":") + String ((int) project.getSelection().getItemsOfType<te::Clip>().size()) + ":";
        for (auto& r : ranges()) k << r.second.getStart().inSeconds() << "-" << r.second.getEnd().inSeconds() << ";";
        k << project.getEdit().getLength().inSeconds();
        if (const int m = stemsMode(); m > 0) for (auto* t : sourceTracks (m)) k << t->itemID.toString() << ",";      // (2026-12-26, render-settings-27)
        return k;
    }

    void timerCallback() override
    {
        if (busy || ! isShowing()) return;
        auto k = currentRangeKey();
        if (k != rangeKey) { rangeKey = k; updateSummary(); }
    }

    // "Add to queue": every piece the window would render now (the cycle, the cut clips, the selection ...) goes into the queue with its own
    // start / end and these settings. The window stays open: mark the next place in the song, add again.
    bool addPiecesToQueue()
    {
        if (! queue.add) return false;
        if (! project.hasFile()) { queueMsg = "Save the project first (Cmd+S), then add it to the queue."; repaint(); return false; }
        if (! project.saveAndWait()) { queueMsg = "Not added: the project could not be saved, and the queue renders its file."; repaint(); return false; }      // (2026-12-26, c5-10)
        const File folder = target();
        folder.createDirectory();
        const auto f = fmt();
        const auto common = options();
        const auto group = Uuid().toString() + ":";
        int added = 0, skipped = 0;
        for (auto& j : jobs())
        {
            if (j.range.getLength().inSeconds() <= 0.001 || (! j.master && j.ids.isEmpty())) { ++skipped; continue; }
            auto o = optionsFor (j, common, group);
            o.ids = j.master ? StringArray() : j.ids;    // (2026-12-26, render-settings-43: stems go into the queue too, by their tracks' ids)
            const auto all = o.toText();                 // (2026-12-24: every setting of the window goes with the piece)
            auto out = folder.getChildFile (fileNameFor (j) + extOf (f));
            queue.add (project.getFile(), ! j.master ? j.trackName : j.part > 0 ? partName (j.part) : j.regionName, j.range.getStart().inSeconds(), j.range.getEnd().inSeconds(), out, all);
            ++added;
        }
        if (added == 0) queueMsg = "Nothing was added: there is nothing to render in this range.";
        else
        {
            queueMsg = String (added) + (added == 1 ? " piece" : " pieces") + " added. In the queue: " + String (queue.count ? queue.count() : added) + ".";
            if (skipped > 0) queueMsg << "  " + String (skipped) + " skipped (empty range).";
        }
        if (status) status (queueMsg);
        repaint();
        return added > 0;
    }

    double bytesPerSecond (Fmt f, int quality) const
    {
        const double rates[] = { 0, 44100, 48000, 88200, 96000 }, kbps[] = { 320, 256, 192, 128 };
        double rate = rates[jlimit (0, 4, rateBox.getSelectedItemIndex())];
        if (rate <= 0) rate = jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
        const int ch = chanBox.getSelectedItemIndex() == 1 ? 1 : 2, bits[] = { 16, 24, 32 }, bit = bits[jlimit (0, 2, bitsBox.getSelectedItemIndex())];
        switch (f)
        {
            case m4a: case mp3: return kbps[jlimit (0, 3, quality)] * 125.0;
            case ogg:  return 200.0 * 125.0;
            case flac: return rate * ch * jmin (24, bit) / 8.0 * 0.6;
            case aiff: return rate * ch * jmin (24, bit) / 8.0;
            default:   return rate * ch * bit / 8.0;
        }
    }

    // how much plays at each place of the song (0..1): the picture in the range strip
    void measureDensity()
    {
        const int n = 150;
        density.assign ((size_t) n, 0.0f);
        for (auto* t : te::getAudioTracks (project.getEdit()))
        {
            if (t->isMuted (true)) continue;
            std::vector<bool> on ((size_t) n, false);
            for (auto* c : t->getClips())
            {
                if (c->isMuted()) continue;
                const auto r = c->getPosition().time;
                const int a = jlimit (0, n, (int) (r.getStart().inSeconds() / songSeconds * n)), b = jlimit (0, n, (int) std::ceil (r.getEnd().inSeconds() / songSeconds * n));
                for (int i = a; i < b; ++i) on[(size_t) i] = true;
            }
            for (int i = 0; i < n; ++i) if (on[(size_t) i]) density[(size_t) i] += 1.0f;
        }
        const float top = *std::max_element (density.begin(), density.end());
        if (top > 0) for (auto& d : density) d = d > 0 ? 0.15f + 0.85f * d / top : 0.0f;
    }

    void updateSummary()
    {
        queueMsg.clear();
        const auto pr = projectRenders();
        auto shortName = [] (const File& f) { return f.getParentDirectory().getFileName() + " / " + f.getFileName(); };
        folderB.setButtonText (shortName (target()));
        folderB.setTooltip (target().getFullPathName() + "\nClick to choose another one");
        recentShown.clear();
        StringArray recentNames;
        for (auto& path : recentFolders())
            if (const File f (path); f != target() && recentShown.size() < 6) { recentShown.add (path); recentNames.add (f.getFileName() == "Renders" ? shortName (f) : f.getFileName()); }
        recentPills.set (recentNames, -1);
        vocalB.setButtonText (vocalText (false));
        vocalB.setTooltip ("Which tracks are the vocal: the instrumental is made without them, the a cappella of them alone");

        auto js = jobs();
        songSeconds = jmax (1.0, project.getEdit().getLength().inSeconds());
        rangesShown.clear();
        auto mmss = [] (double t) { return String::formatted ("%d:%02d", (int) t / 60, (int) t % 60); };
        const auto dash = String (CharPointer_UTF8 (" \xe2\x80\x93 "));
        double inAll = 0;
        const auto rs = ranges();
        for (auto& r : rs)
        {
            const double a = r.second.getStart().inSeconds(), b = r.second.getEnd().inSeconds();
            rangesShown.push_back ({ a, jmax (a, b) }); songSeconds = jmax (songSeconds, b); inAll += jmax (0.0, b - a);
        }
        measureDensity();
        const bool noClip = rangeBox.getSelectedItemIndex() == 4 && rs.isEmpty();
        if (rs.isEmpty() || inAll <= 0.001) rangeText = noClip ? "no clip is selected" : "nothing in this range";
        else if (rs.size() == 1) rangeText = mmss (rangesShown[0].getStart()) + dash + mmss (rangesShown[0].getEnd());
        else rangeText = String (rs.size()) + " parts, " + mmss (inAll) + " in all";
        // (2026-12-26, app5-16) what lies before the first marker is in no file
        if (rangeBox.getSelectedItemIndex() == 3 && ! rs.isEmpty() && rangesShown[0].getStart() > 0.05) rangeText << "; 0:00" << dash << mmss (rangesShown[0].getStart()) << " is not in";
        // (2026-12-26, render-settings-28) "Selection" without one takes the cycle: said
        if (rangeBox.getSelectedItemIndex() == 2 && (double) project.getEdit().state.getProperty ("maxMarqueeStart", -1.0) < 0 && ! rs.isEmpty()) rangeText << "  (no time selection: the cycle)";
        // (2026-12-26, render-settings-11 / 12) what does not count for this source is off
        const int parts = parts_();
        const bool stems = onlyStems(), mixes = (parts & 7) != 0, several = mixes && ! isPowerOfTwo (parts & 7);
        masterFxT.setEnabled (mixes);
        trimT.setEnabled (! stems && ! several);
        trimT.setTooltip (several ? "Off: the mix, the instrumental and the a cappella keep one length" : String());
        levelSeg.setEnabled (! stems); levelSeg.setAlpha (stems ? 0.4f : 1.0f);
        stemsBox.setEnabled (stemsT.getToggleState()); stemsBox.setAlpha (stemsT.getToggleState() ? 1.0f : 0.5f);
        const bool needsVocal = (parts & (partInstrumental | partACappella)) != 0;
        vocalB.setAlpha (needsVocal ? 1.0f : 0.6f);

        // the files, by the names they will really get (2026-12-26, render-settings-41)
        filesList.rows.clear();
        const auto dir = target(); const bool replace = replaces() && ! addsToProject();
        const double tails[] = { 0, 1, 2, 4, 8 }, tail = wrapT.getToggleState() ? 0.0 : tails[jlimit (0, 4, tailBox.getSelectedItemIndex())];
        const int second = formatIsLossy() ? 0 : secondBox.getSelectedItemIndex();
        const char* kinds[] = { "WAV", "AIFF", "FLAC", "OGG", "MP3", "M4A" };
        StringArray taken; double bytes = 0, seconds = 0;
        auto addRow = [&] (const String& base, Fmt f, int quality, double secs)
        {
            FilesList::Row w;
            auto file = dir.getChildFile (base + extOf (f));
            w.replaces = replace && file.existsAsFile() && ! taken.contains (file.getFileName(), true);
            for (int n = 2; ! w.replaces && (taken.contains (file.getFileName(), true) || file.exists()); ++n) file = dir.getChildFile (base + " (" + String (n) + ")" + extOf (f));       // (as getNonexistentChildFile names them)
            taken.add (file.getFileName());
            const double b = bytesPerSecond (f, quality) * secs, mb = b / 1.0e6;
            bytes += b;
            w.name = file.getFileName(); w.kind = kinds[f]; w.size = (mb < 10 ? String (mb, 1) : String (roundToInt (mb))) + " MB";
            filesList.rows.push_back (w);
        };
        for (auto& j : js)
        {
            const double secs = j.range.getLength().inSeconds() + tail;
            const auto base = fileNameFor (j);
            addRow (base, fmt(), qualityBox.getSelectedItemIndex(), secs);
            if (second > 0) addRow (base, second == 1 ? mp3 : m4a, secondQBox.getSelectedItemIndex(), secs);
            seconds = jmax (seconds, secs);
        }
        const bool noVocal = needsVocal && vocalIds().isEmpty();
        filesList.empty = parts == 0 ? "Tick what to render: the mix, the instrumental, the a cappella or stems."
                        : noVocal ? "Choose which tracks are the vocal: none was found by its name."
                        : noClip ? "No clip is selected: select one, or take another range."
                        : (parts & partStems) != 0 && stemsMode() >= 2 ? "No track is selected."
                        : "Nothing to render: check the range and the tracks.";
        filesList.repaint();
        const auto dot = String (CharPointer_UTF8 ("  \xc2\xb7  "));
        const int n = (int) filesList.rows.size();
        const double mb = bytes / 1.0e6;
        summaryTitle = n == 0 ? String ("Nothing to render")
                              : String (n) + (n == 1 ? " file" : " files") + dot + mmss (rs.size() > 1 ? inAll : seconds) + dot + "about " + (mb < 10 ? String (mb, 1) : String (roundToInt (mb))) + " MB";
        thenB.setButtonText ("Then: " + StringArray { reveals() ? "show in Finder" : "", addsToProject() ? "add to the project" : "" }.joinIntoString (", ").trimCharactersAtStart (", ").trimCharactersAtEnd (", "));
        if (! reveals() && ! addsToProject()) thenB.setButtonText ("Then: nothing more");
        summary.clear();
        if (noVocal && n > 0) summary << "No vocal chosen: only the mix is made.  ";
        if (fmt() == mp3 || fmt() == m4a) if (addsToProject()) summary << "MP3 / M4A files are not put into the project.  ";
        if ((fmt() == aiff || fmt() == flac) && bitsBox.getSelectedItemIndex() == 2) summary << "AIFF / FLAC: 24-bit.  ";      // (2026-12-26, render-settings-26)
       #if ! MAXSTUDIO_LAME
        if ((fmt() == mp3 && ! lameBinary().existsAsFile()) || second == 1) summary << "MP3 needs the LAME encoder: in Terminal  brew install lame  ";
       #endif
        if (levelBox.getSelectedItemIndex() >= 3 && ! stems) summary << "Loudness: the true peak stays under -1 dBTP.  ";

        // which preset this is
        if (presetNames.isEmpty()) loadPresets();
        int sel = -1;
        const auto now = settingsText();
        for (int i = 0; i < presetTexts.size() && sel < 0; ++i) if (fullText (presetTexts[i]) == now) sel = i;
        auto shown = presetNames; shown.add ("+ Save These Settings");
        presetPills.set (shown, sel);
        resized();
        repaint();
    }

    // everything the window asks for one file, as plain values: the queue keeps them with a piece and renders it the same way
    struct Options
    {
        int fmt = 0, bits = 24, level = 0, quality = 0; double rate = 0, tail = 0;
        bool mono = false, wrap = false, trim = false, online = false, dither = false, masterFx = true, add = false; int second = 0, secondQuality = 0;      // (second: 0 none, 1 MP3, 2 M4A beside the first)
        int part = 0; StringArray vocal; String group;   // (part: 0 the whole mix, 1 without the vocal, 2 the vocal alone; group: these files get one gain)
        StringArray ids;                                 // (queue) the tracks of a stem; empty = the master mix
        String toText() const { return StringArray { String (fmt), String (bits), String (level), String (quality), String (rate), String (tail), String ((int) mono), String ((int) wrap), String ((int) trim),
                                                     String ((int) online), String ((int) dither), String ((int) masterFx), String (second), ids.joinIntoString (","),
                                                     String (secondQuality), String (part), vocal.joinIntoString (","), group }.joinIntoString ("|"); }
        static bool fromText (const String& t, Options& o)
        {
            auto p = StringArray::fromTokens (t, "|", {}); if (p.size() < 12) return false;
            o.fmt = p[0].getIntValue(); o.bits = p[1].getIntValue(); o.level = p[2].getIntValue(); o.quality = p[3].getIntValue(); o.rate = p[4].getDoubleValue(); o.tail = p[5].getDoubleValue();
            o.mono = p[6] == "1"; o.wrap = p[7] == "1"; o.trim = p[8] == "1"; o.online = p[9] == "1"; o.dither = p[10] == "1"; o.masterFx = p[11] == "1";
            o.second = p.size() > 12 ? p[12].getIntValue() : 0; o.secondQuality = p[14].getIntValue(); o.part = p[15].getIntValue(); o.vocal = StringArray::fromTokens (p[16], ",", {}); o.group = p[17];
            o.ids = StringArray::fromTokens (p.size() > 13 ? p[13] : String(), ",", {});
            return true;
        }
    };
    Options options() const
    {
        const int bits[] = { 16, 24, 32 }; const double rates[] = { 0, 44100, 48000, 88200, 96000 }, tails[] = { 0, 1, 2, 4, 8 };
        Options o;
        o.fmt = (int) fmt(); o.bits = bits[jlimit (0, 2, bitsBox.getSelectedItemIndex())]; o.level = levelBox.getSelectedItemIndex(); o.quality = qualityBox.getSelectedItemIndex();
        o.rate = rates[jlimit (0, 4, rateBox.getSelectedItemIndex())]; o.tail = tails[jlimit (0, 4, tailBox.getSelectedItemIndex())];
        o.mono = chanBox.getSelectedItemIndex() == 1; o.wrap = wrapT.getToggleState(); o.trim = trimT.getToggleState(); o.online = realT.getToggleState();
        o.dither = ditherT.getToggleState(); o.masterFx = masterFxT.getToggleState(); o.add = addsToProject();
        o.second = formatIsLossy() ? 0 : secondBox.getSelectedItemIndex(); o.secondQuality = secondQBox.getSelectedItemIndex();
        return o;
    }
    // the settings for one of the files. (2026-12-26, render-settings-12) stems keep their balance and their common start: no level, no trim for
    // each file by itself; the mix, the instrumental and the a cappella of one range get one gain (the first one's) and one length
    Options optionsFor (const Job& j, Options o, const String& groupOfAll)
    {
        if (j.stem) { o.level = 0; o.trim = false; }
        o.part = j.part;
        if (j.part > 0) o.vocal = vocalIds();
        if (j.master && ! isPowerOfTwo (parts_() & 7)) { o.trim = false; if (o.level > 0) o.group = groupOfAll + String (j.range.getStart().inSeconds(), 4) + "-" + String (j.range.getEnd().inSeconds(), 4); }
        return o;
    }
    static bool replaces() { return Settings::get().getBoolValue ("render.replace", false); }

    // (2026-12-24) one piece rendered by these settings into finalFile; what was written (File() = nothing, see lastError).
    // Static: nothing of the window is touched, it may be closed meanwhile
    static std::map<String, float>& groupGains() { static std::map<String, float> m; return m; }       // (message thread; the queue's too, while the program runs)
    static File renderPiece (te::Edit& edit, const Options& o, const Job& j, const File& finalFile,
                             const std::function<void (const String&)>& status, StringArray& notes, String& lastError, File* secondMade = nullptr)
    {
        auto& engine = edit.engine;
        auto& afm = engine.getAudioFileFormatManager();
        const int f = o.fmt;
        bool convert = f == mp3 || f == m4a;
        auto renderFile = convert ? File::createTempFile (".wav") : finalFile;

        te::Renderer::Parameters p (edit);
        p.destFile = renderFile;
        p.audioFormat = f == aiff ? afm.getAiffFormat() : f == flac ? afm.getFlacFormat() : f == ogg ? afm.getOggFormat() : afm.getWavFormat();
        // (the encoder's input: LAME reads only plain 16-bit WAV - a 24-bit file is written as WAVE_FORMAT_EXTENSIBLE,
        // which it refuses, and then no MP3 came out at all)
       #if MAXSTUDIO_LAME
        const int mp3Bits = 32;                       // (the built-in encoder takes float: no 16-bit step on the way)
       #else
        const int mp3Bits = 16;
       #endif
        p.bitDepth = f == mp3 ? mp3Bits : convert ? 24 : (f == ogg ? 16 : o.bits);
        if ((f == flac || f == aiff) && p.bitDepth == 32) p.bitDepth = 24;   // (neither writer here takes 32-bit float)
        auto rate = o.rate;
        if (rate <= 0) rate = jmax (44100.0, engine.getDeviceManager().getSampleRate());
        // (2026-11-14, review AE14) MP3 goes up to 48 kHz: at 88.2 / 96 kHz the encoder refused and nothing was written
        if (f == mp3 && rate > 48000.0) rate = std::fmod (rate, 44100.0) == 0.0 ? 44100.0 : 48000.0;
        p.sampleRateForAudio = rate;
        const double tailSec = o.tail;
        const bool wrapTail = o.wrap && tailSec > 0;
        // the tail: the engine's own "end allowance" stops at the first quiet block (a delay's later echoes were cut),
        // so the range itself is made that much longer; the wrap-around (loops) is folded in finishFile (2026-12-26, render-settings-13)
        p.time = te::TimeRange (j.range.getStart(), j.range.getEnd() + te::TimeDuration::fromSeconds (tailSec));
        p.endAllowance = {};
        p.trimSilenceAtEnds = o.trim && ! (o.add && ! convert) && ! wrapTail;      // (2026-12-24) added to the project it must keep its place: not trimmed then; nor with the tail wrapped (it was not wrapped then)
        p.realTimeRender = o.online;
        // a bus (a track with a return) has no sound of its own: what it plays comes in through the sends of
        // other tracks. Its stem renders those tracks too, with their own outputs silenced for the render, so the
        // file holds the bus alone (it said "no audio" before)
        std::unique_ptr<te::FreezePointPlugin::ScopedTrackUnsoloer> noSolo;       // (2026-12-24) a Solo left on made every other stem silent
        // (user 2026-12-26 23:07) the instrumental / the a cappella: the whole mix with the vocal, or everything else, silent for the time of the render
        std::unique_ptr<PartMute> partMute;
        if (o.part > 0)
        {
            partMute = std::make_unique<PartMute> (edit, o.part, o.vocal);
            if (partMute->sungTracks == 0) { lastError = "The vocal is not chosen, so there is no " + String (o.part == 1 ? "instrumental" : "a cappella") + " to make"; return {}; }
        }
        if (! j.master || o.part > 0) { noSolo = std::make_unique<te::FreezePointPlugin::ScopedTrackUnsoloer> (edit); edit.updateMuteSoloStatuses(); }
        // (2026-12-26, sound-14) the mix is rendered as it is heard, a Solo left on counts too: said
        if (j.master && o.part == 0 && edit.areAnyTracksSolo())
        {
            StringArray only;
            for (auto* t : te::getAllTracks (edit)) if (t->isSolo (false)) only.add (t->getName());
            const auto note = "Solo was on: only " + only.joinIntoString (", ") + (only.size() == 1 ? " is" : " are") + " in the file";
            notes.addIfNotAlreadyThere (note); RenderView::log ("note   " + note);
        }
        TrackHelpers::DirectOut direct (edit, j.master ? juce::BigInteger() : j.tracks);    // (2026-12-24: a stem that plays into another track was not written)
        BusFeed feed (edit, j.master ? juce::BigInteger() : j.tracks);
        p.tracksToDo = j.tracks | feed.extra;
        p.usePlugins = true;
        p.useMasterPlugins = j.master;
        // (2026-12-26, render-settings-11) without the master's effects its fader, rides and fades still count (they went with the effects)
        PluginsOff masterOff;
        if (j.master && ! o.masterFx)
            for (auto* pl : edit.getMasterPluginList())
                if (dynamic_cast<te::VolumeAndPanPlugin*> (pl) == nullptr) masterOff.add (*pl);
        // mono: rendered in stereo and summed afterwards (the engine's mono kept only the left channel)
        const bool wantMono = o.mono;
        p.mustRenderInMono = false;
        p.canRenderInMono = false;
        p.ditheringEnabled = (o.dither || f == mp3) && p.bitDepth == 16;
        p.quality = f == ogg ? 8 : 0;
        switch (o.level)
        {
            case 1: p.shouldNormalise = true; p.normaliseToLevelDb = -0.1f; break;
            case 2: p.shouldNormalise = true; p.normaliseToLevelDb = -1.0f; break;
            case 3: case 4: case 5: case 6:
            {
                const float lufs[] = { -14, -16, -9, -23 };
                p.shouldNormaliseByLUFS = true; p.normaliseToLevelDb = lufs[o.level - 3];
                p.limitTruePeak = true; p.truePeakCeilingDb = -1.0f;
                break;
            }
            default: break;
        }
        // (2026-11-14, review AE3 / AE4 / AE12) mono or another sample rate: the mix renders at the project's own rate
        // into a 32-bit float file without dither; then, in this order, it is converted to the asked rate (band-limited,
        // src/Resample.h), summed to mono, brought to the asked level, dithered ONCE and written at the asked depth.
        // (Rendering at another rate ran every plug-in at that rate - a different sound than the one mixed.)
        const double projectRate = engine.getDeviceManager().getSampleRate();
        const bool resample = projectRate > 0.0 && std::abs (rate - projectRate) > 0.5;
        float groupGain = 0.0f;       // (one gain for the mix, the instrumental and the a cappella: measured on the first of them)
        const bool grouped = o.group.isNotEmpty() && o.level > 0;
        if (grouped) if (auto it = groupGains().find (o.group); it != groupGains().end()) groupGain = it->second;
        const bool gainKnown = groupGain > 0.0f;
        const bool post = wantMono || resample || wrapTail || grouped;      // (the level is measured after the tail was added to the start)
        AudioFormat* finalFormat = p.audioFormat;
        const int finalBits = p.bitDepth; const bool finalDither = p.ditheringEnabled; const int finalQuality = p.quality;
        int normMode = 0; float normTarget = 0.0f;
        if (post)
        {
            if (! convert) renderFile = File::createTempFile (".wav");
            p.destFile = renderFile;
            p.audioFormat = afm.getWavFormat();
            p.bitDepth = 32; p.ditheringEnabled = false; p.quality = 0;
            if (resample) p.sampleRateForAudio = projectRate;
            if (p.shouldNormalise || p.shouldNormaliseByLUFS)
            {
                normMode = p.shouldNormaliseByLUFS ? 2 : 1; normTarget = p.normaliseToLevelDb;
                p.shouldNormalise = p.shouldNormaliseByLUFS = p.limitTruePeak = false;
            }
        }
        // (2026-12-26, app5-10) the title and the date are in the file (the tempo too in an MP3)
        const String title = finalFile.getFileNameWithoutExtension(), songBpm = UI::tempoText (edit.tempoSequence.getTempo (0)->getBpm());
        if (f == ogg) p.metadata.set (OggVorbisAudioFormat::id3title, title);
        else if (f == wav) { p.metadata.set (WavAudioFormat::riffInfoTitle, title); p.metadata.set (WavAudioFormat::riffInfoDateCreated, Time::getCurrentTime().formatted ("%Y-%m-%d")); }
        if (status) status ("Rendering " + finalFile.getFileName() + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
        String err;
        auto out = RenderView::render (p, err);      // (the render window closes by itself when it is done)
        partMute.reset();
        if (! out.existsAsFile())
        {
            lastError = err;
            if (feed.isBus && feed.extra.isZero())
                lastError = j.trackName + ": nothing is sent to this bus, so its stem would be silent - no file written";
            return {};
        }
        if (post)
        {
            if (status) status ("Finishing " + finalFile.getFileName() + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
            // convert: the encoder's WAV stays the temporary file (at the asked rate); otherwise the final file is written
            const File target = convert ? renderFile : finalFile;
            bool finished = false;
            RenderView::offWindow ([&] { finished = finishFile (out, target, convert ? afm.getWavFormat() : finalFormat, finalBits, finalDither, finalQuality,
                                                                resample ? rate : 0.0, wantMono, normMode, normTarget, wrapTail ? j.range.getLength().inSeconds() : 0.0,
                                                                p.metadata, j.range.getStart().inSeconds(), &groupGain); });
            if (finished && grouped && groupGain > 0.0f) groupGains()[o.group] = groupGain;
            if (! finished)
            {
                lastError = "Could not finish " + finalFile.getFileName() + " (sample rate / mono / level step)";
                RenderView::log ("fail   " + lastError);
                if (! convert) out.deleteFile();
                return {};
            }
            if (! convert) { out.deleteFile(); out = finalFile; }
        }
        {
            // what came out: clipped samples, and the loudness reached when a loudness was asked for
            const int li = o.level;
            const float lufsWanted[] = { -14, -16, -9, -23 };
            String note;
            RenderView::offWindow ([&] { note = checkRendered (out, ! gainKnown && li >= 3 && li <= 6 ? lufsWanted[li - 3] : 0.0f, finalBits == 32 && f == wav); });
            if (note.isNotEmpty()) { notes.add (finalFile.getFileName() + ": " + note); RenderView::log ("note   " + finalFile.getFileName() + ": " + note); }
        }
        if (convert)
        {
            ChildProcess cp;
            const char* kbps[] = { "320", "256", "192", "128" };
            auto q = kbps[jlimit (f == m4a && wantMono ? 1 : 0, 3, o.quality)];         // (AAC takes no more than about 260 kbps for one channel)
            StringArray args;
            if (f == mp3) args = { lameBinary().getFullPathName(), "--silent", "-b", q, renderFile.getFullPathName(), finalFile.getFullPathName() };
            else args = { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", "-b", String (String (q).getIntValue() * 1000), renderFile.getFullPathName(), finalFile.getFullPathName() };
            bool ok = false;
            String output;
           #if MAXSTUDIO_LAME
            if (f == mp3)
            {
                if (status) status ("Encoding " + finalFile.getFileName() + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
                RenderView::offWindow ([&] { ok = encodeMp3 (renderFile, finalFile, String (q).getIntValue(), output, title, songBpm) && finalFile.getSize() > 0; });
                args.set (0, "built-in");
            }
            else
           #endif
            {
                RenderView::offWindow ([&]
                {
                    ok = args[0].isNotEmpty() && cp.start (args);
                    output = ok ? cp.readAllProcessOutput() : String();
                    ok = ok && cp.waitForProcessToFinish (600000) && cp.getExitCode() == 0 && finalFile.existsAsFile() && finalFile.getSize() > 0;
                });
            }
            if (! ok)
            {
                // the encoder failed: the render is not lost - it is kept as a WAV under the same name
                finalFile.deleteFile();
                const auto wavFile = finalFile.getParentDirectory().getNonexistentChildFile (finalFile.getFileNameWithoutExtension(), ".wav", false);
                const bool kept = renderFile.moveFileTo (wavFile);
                lastError = "Could not encode " + finalFile.getFileName() + (f == mp3 && args[0].isEmpty() ? " (the LAME encoder is missing: brew install lame)" : String())
                          + (output.trim().isNotEmpty() ? "\n\nEncoder: " + output.trim().substring (0, 400) : String())
                          + (kept ? "\n\nThe render was kept as " + wavFile.getFileName() : String());
                RenderView::log ("fail   " + lastError.replace ("\n", " "));
                return kept ? wavFile : File();
            }
            renderFile.deleteFile();
        }
        else if (o.second > 0 && f != ogg)
        {
            // (2026-12-26, render-settings-42) the same sound as an MP3 / M4A beside it (MP3 up to 48 kHz: LAME takes no more)
            const bool isMp3 = o.second == 1;
            const int rates[] = { 320, 256, 192, 128 }; const int kb = rates[jlimit (! isMp3 && wantMono ? 1 : 0, 3, o.secondQuality)];
            if (status) status ("Encoding the " + String (isMp3 ? "MP3" : "M4A") + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
            const auto file2 = finalFile.getParentDirectory().getNonexistentChildFile (finalFile.getFileNameWithoutExtension(), isMp3 ? ".mp3" : ".m4a", false);
            bool ok = false; String output;
            RenderView::offWindow ([&]
            {
                auto from = finalFile;
                if (isMp3 ? rate > 48000.0 : f == flac)
                {
                    from = File::createTempFile (".wav");
                    if (! finishFile (finalFile, from, afm.getWavFormat(), isMp3 ? 32 : 24, false, 0, ! isMp3 ? 0.0 : std::fmod (rate, 44100.0) == 0.0 ? 44100.0 : 48000.0, false, 0, 0.0f)) { output = "sample rate step"; from.deleteFile(); return; }
                }
                if (isMp3) ok = encodeMp3 (from, file2, kb, output, title, songBpm);
                else
                {
                    ChildProcess cp;
                    ok = cp.start (StringArray { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", "-b", String (kb * 1000), from.getFullPathName(), file2.getFullPathName() });
                    output = ok ? cp.readAllProcessOutput().trim() : String ("the macOS encoder did not start");
                    ok = ok && cp.waitForProcessToFinish (600000) && cp.getExitCode() == 0 && file2.getSize() > 0;
                    if (! ok) file2.deleteFile();
                }
                if (from != finalFile) from.deleteFile();
            });
            if (! ok) notes.add ("No " + String (isMp3 ? "MP3" : "M4A") + " of " + finalFile.getFileName() + ": " + output);
            else if (secondMade != nullptr) *secondMade = file2;
        }
        return finalFile;
    }

    //==============================================================================
    void run()
    {
        if (busy) return;
        auto& edit = project.getEdit();
        const File folder = target();   // the project's Renders folder or the chosen one
        folder.createDirectory();
        auto js = jobs();
        if (js.empty()) { queueMsg = filesList.empty; repaint(); if (status) status ("Nothing to render"); return; }
        if (Prefs::flag ("render.saveFirst") && project.hasFile()) { project.save(); project.waitForWrites(); }      // (2026-12-26, render-settings-19: here, not when the window opens)
        auto f = fmt();
        int done = 0;
        notes.clear();
        if (const int src = stemsMode(); src > 0)
            if (const auto muted = mutedNames (src); muted.isNotEmpty())
                notes.add ((src == 3 ? "Muted, so not heard in the mix: " : "Muted, so no stem was made: ") + muted);
        if (const int src = stemsMode(); src == 1 || src == 2)
            if (const auto shared = stemNotes (src); ! shared.isEmpty()) notes.add (shared.joinIntoString ("\n"));
        lastError.clear();
        File last;
        // the settings window goes away as soon as the render window comes up (it comes back only if nothing was rendered).
        // It is made see-through, not hidden: a hidden modal window is dismissed and deleted while the render runs its
        // own message loop, and then this dialog would be gone under our feet (the crash after the first file).
        Component::SafePointer<RenderDialog> self (this);
        Component::SafePointer<TopLevelWindow> settingsWindow (findParentComponentOfClass<TopLevelWindow>());
        busy = true;
        if (settingsWindow != nullptr) { settingsWindow->setAlpha (0.0f); settingsWindow->setInterceptsMouseClicks (false, false); }
        auto opts = options(); const auto say = status; auto noted = notes;
        const auto group = Uuid().toString() + ":";
        // (2026-12-26, render-settings-38 / 41) what goes into the project is added after the last file: one Undo for all of it
        struct Add { File f; te::TimePosition at; String name; };
        std::vector<Add> toAdd;
        Array<File> made;
        // "Replace a file of the same name": the new file is finished first, then the old one goes to the Trash. Not for a file the project plays
        auto takeName = [&] (File& now, const File& wanted)
        {
            if (! replaces() || opts.add || now == wanted || made.contains (wanted) || ! wanted.existsAsFile()) return;
            for (auto t : te::getAudioTracks (edit))
                for (auto c : t->getClips())
                    if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) if (w->getOriginalFile() == wanted) return;
            if (wanted.moveToTrash() && now.moveFileTo (wanted)) now = wanted;
        };
        if (opts.add && (f == mp3 || f == m4a)) noted.add ("MP3 and M4A files are not put into the project (they start a little late): render WAV for that.");
        for (auto& j : js)
        {
            String failed;
            auto base = fileNameFor (j);
            auto finalFile = folder.getNonexistentChildFile (base, extOf (f), false);
            File secondFile;
            auto written = renderPiece (edit, optionsFor (j, opts, group), j, finalFile, say, noted, failed, &secondFile);
            if (self == nullptr) return;                           // (the dialog was closed meanwhile: stop safely)
            notes = noted; if (failed.isNotEmpty()) lastError = failed;
            if (written == File()) { if (failed == "Render cancelled") break; continue; }
            ++done;
            if (written == finalFile) takeName (written, folder.getChildFile (base + extOf (f)));
            if (secondFile != File()) { takeName (secondFile, folder.getChildFile (base + secondFile.getFileExtension())); made.add (secondFile); }
            made.add (written);
            last = written;
            if (opts.add && f != mp3 && f != m4a) toAdd.push_back ({ written, j.range.getStart(), j.part > 0 ? partName (j.part) : j.trackName.isEmpty() ? String ("Bounce") : j.trackName + " (bounce)" });
        }
        // (2026-12-28) only this render's own: the queue may be between two files of a group of its own, and lost its common gain
        for (auto it = groupGains().begin(); it != groupGains().end();) it = it->first.startsWith (group) ? groupGains().erase (it) : std::next (it);
        if (! toAdd.empty())
        {
            edit.getUndoManager().beginNewTransaction ("Add renders to the project");
            for (auto& a : toAdd) addToProject (a.f, a.at, a.name);
        }
        if (status) status (done > 0 ? "Rendered " + String (made.size()) + " file(s) into " + folder.getFileName() : "Render failed: " + lastError);
        if ((done < (int) js.size() || lastError.startsWith ("Could not encode")) && lastError.isNotEmpty() && lastError != "Render cancelled")
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, done > 0 ? "Some files were not rendered" : "Render failed",
                                              lastError + "\n\nDetails: " + Settings::appDataDir().getChildFile ("render.log").getFullPathName());
        else if (done > 0 && ! notes.isEmpty())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rendered - worth a listen",
                                              notes.joinIntoString ("\n\n").substring (0, 1500));
        if (done > 0) rememberFolder (folder);
        if (done > 0 && reveals()) (made.size() == 1 ? last : folder).revealToUser();
        if (done > 0) close();
        else { busy = false; if (settingsWindow != nullptr) { settingsWindow->setAlpha (1.0f); settingsWindow->setInterceptsMouseClicks (true, true); } }
    }

public:
    // plug-ins switched off while a file is made, put back after (no undo step). (2026-12-26, c5-2) also those Low Latency took out: every
    // render switches them on by their mark, so the mark goes for that time too
    struct PluginsOff
    {
        struct Was { ValueTree state; var enabled, mark; };
        std::vector<Was> was;
        void add (te::Plugin& p)
        {
            const bool marked = (bool) p.state.getProperty (TrackHelpers::llBypassed, false);
            if (! p.isEnabled() && ! marked) return;
            was.push_back ({ p.state, p.state.getProperty (te::IDs::enabled), p.state.getProperty (TrackHelpers::llBypassed) });
            p.state.removeProperty (TrackHelpers::llBypassed, nullptr);
            p.state.setProperty (te::IDs::enabled, false, nullptr);
        }
        void putBack()
        {
            auto put = [] (ValueTree& s, const Identifier& id, const var& v) { if (v.isVoid()) s.removeProperty (id, nullptr); else s.setProperty (id, v, nullptr); };
            for (auto& w : was) { put (w.state, te::IDs::enabled, w.enabled); put (w.state, TrackHelpers::llBypassed, w.mark); }
            was.clear();
        }
        ~PluginsOff() { putBack(); }
    };

    // the vocal silent (part 1), or everything but the vocal (part 2), while a file is made: a mark that only the render sees - nothing in the
    // project changes. Buses with a return stay on in both: they give back only what is sent to them. A track that the vocal plays into stays on too
    struct PartMute
    {
        PartMute (te::Edit& edit, int part, const StringArray& vocal)
        {
            std::function<bool (te::Track&, int)> sung = [&] (te::Track& t, int depth)
            {
                if (vocal.contains (t.itemID.toString())) return true;
                for (auto p = t.getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack()) if (vocal.contains (p->itemID.toString())) return true;
                if (auto* at = dynamic_cast<te::AudioTrack*> (&t); at != nullptr && depth < 16) if (auto* to = at->getOutput().getDestinationTrack()) return sung (*to, depth + 1);
                return false;
            };
            const auto all = te::getAudioTracks (edit);
            std::set<te::Track*> carries;
            for (auto* t : all)
                if (sung (*t, 0))
                {
                    if (! hasReturn (*t)) ++sungTracks;
                    int n = 0;
                    for (auto* to = t->getOutput().getDestinationTrack(); to != nullptr && n < 16; to = to->getOutput().getDestinationTrack(), ++n) carries.insert (to);
                }
            for (auto* t : all)
                if (! hasReturn (*t) && (part == 1 ? sung (*t, 0) : ! sung (*t, 0) && carries.count (t) == 0)) { t->muteInRender = true; muted.add (t); }
        }
        ~PartMute() { for (auto t : muted) t->muteInRender = false; }
        te::Track::Array muted;
        int sungTracks = 0;
        JUCE_DECLARE_NON_COPYABLE (PartMute)
    };

    // the tracks that feed the buses in `tracks` through sends, or key a side-chained effect there (2026-12-26, render-settings-1),
    // and are not in `tracks` themselves: added to the render, running but not heard in the file; put back when this goes out of
    // scope (no undo step, the project is unchanged). sendsToo = false: only the side-chain keys (Freeze)
    struct BusFeed
    {
        BusFeed (te::Edit& e, const juce::BigInteger& tracks, bool sendsToo = true)
        {
            auto all = te::getAllTracks (e);
            std::set<int> buses;
            std::set<te::EditItemID> keys;
            auto collect = [&] (te::Track& t, bool returns)
            {
                for (auto* pl : t.pluginList)
                {
                    if (auto r = dynamic_cast<te::AuxReturnPlugin*> (pl); r != nullptr && returns) buses.insert (r->busNumber.get());
                    if (auto id = pl->getSidechainSourceID(); id.isValid() && pl->isEnabled()) keys.insert (id);
                }
            };
            for (int i = 0; i < all.size(); ++i) if (tracks[i]) collect (*all[i], sendsToo);
            // (2026-12-26, app5-4) also the keys of the tracks that play into those: a bass ducked by the kick lost it in the stem of the track it plays into
            juce::BigInteger inputs = tracks;
            for (bool more = true; more;)
            {
                more = false;
                for (int i = 0; i < all.size(); ++i)
                    if (auto* at = inputs[i] ? nullptr : dynamic_cast<te::AudioTrack*> (all[i]))
                        if (auto* dst = at->getOutput().getDestinationTrack())
                            if (auto k = all.indexOf (dst); k >= 0 && inputs[k]) { inputs.setBit (i); collect (*at, false); more = true; }
            }
            isBus = ! buses.empty();
            if (buses.empty() && keys.empty()) return;
            // (2026-12-24) again and again until nothing new is found: a bus fed through another bus, a feeder fed by the
            // outputs of other tracks, folders with sends
            juce::BigInteger in = inputs, feeders;
            for (bool grew = true; grew;)
            {
                grew = false;
                for (int i = 0; i < all.size(); ++i)
                {
                    if (in[i] || ! (all[i]->isAudioTrack() || all[i]->isFolderTrack())) continue;
                    bool feeds = false;
                    for (auto* pl : all[i]->pluginList)
                        if (auto sp = dynamic_cast<te::AuxSendPlugin*> (pl)) if (sp->isEnabled() && buses.count (sp->getBusNumber())) feeds = true;
                    if (auto* at = dynamic_cast<te::AudioTrack*> (all[i]))
                        if (auto* dst = at->getOutput().getDestinationTrack()) if (auto k = all.indexOf (dst); k >= 0 && feeders[k]) feeds = true;
                    if (keys.count (all[i]->itemID)) feeds = true;
                    if (! feeds) continue;
                    in.setBit (i); feeders.setBit (i); grew = true;
                    collect (*all[i], true);
                    if (auto* f = dynamic_cast<te::FolderTrack*> (all[i]))          // (a folder sounds through what is in it)
                        for (auto* sub : f->getAllSubTracks (true))
                            if (auto k = all.indexOf (sub); k >= 0 && ! in[k]) { in.setBit (k); feeders.setBit (k); collect (*sub, true); }
                }
            }
            extra = feeders;
            for (int i = 0; i < all.size(); ++i)
            {
                if (! feeders[i]) continue;
                // the folders between it and a folder of the render, so it is built inside that one (without such a folder it is built on its own)
                bool intoFeeder = false;
                juce::BigInteger between;
                for (auto f = all[i]->getParentFolderTrack(); f != nullptr; f = f->getParentFolderTrack())
                    if (auto k = all.indexOf (f); k >= 0) { if (in[k]) extra |= between; if (feeders[k]) intoFeeder = true; between.setBit (k); }
                if (auto* at = dynamic_cast<te::AudioTrack*> (all[i]))
                    if (auto* dst = at->getOutput().getDestinationTrack())
                    {
                        if (auto k = all.indexOf (dst); k >= 0 && in[k] && ! at->isPartOfSubmix()) continue;         // (it plays into a track of the render: that one needs it)
                        // (a track that plays into a track outside the render would not be built at all)
                        auto dev = at->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
                        if (dev.isValid()) { saved.push_back ({ dev, dev[te::IDs::name] }); dev.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr); }
                    }
                if (intoFeeder) continue;                          // (it is part of a folder that feeds)
                all[i]->feedOnlyInRender = true; quiet.add (all[i]);
                RenderView::log ("feed   from " + all[i]->getName() + " (runs, not in the file)");
            }
        }
        ~BusFeed()
        {
            for (auto& [v, name] : saved) v.setProperty (te::IDs::name, name, nullptr);
            for (auto t : quiet) t->feedOnlyInRender = false;
        }
        juce::BigInteger extra;
        bool isBus = false;
        std::vector<std::pair<ValueTree, var>> saved;
        te::Track::Array quiet;
        JUCE_DECLARE_NON_COPYABLE (BusFeed)
    };

    // (2026-12-26, render-settings-13) the silence (under -70 dB) after a tail is cut off the end of a file; the first `keep` seconds always stay
    static bool cutSilentEnd (const File& f, double keep)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return false;
        const auto least = jlimit ((int64) 0, r->lengthInSamples, (int64) std::llround (keep * r->sampleRate));
        const int chunk = 16384;
        AudioBuffer<float> b ((int) jmax (1u, r->numChannels), chunk);
        int64 end = r->lengthInSamples;
        for (bool found = false; end > least && ! found;)
        {
            const int n = (int) jmin ((int64) chunk, end - least);
            r->read (&b, 0, n, end - n, true, true);
            int last = -1;
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = n; --i > last;) if (std::abs (b.getSample (c, i)) > 0.000316f) last = i;
            found = last >= 0;
            end = found ? end - n + last + 1 : end - n;
        }
        if (end >= r->lengthInSamples || end <= 0) return true;
        auto* format = fm.findFormatForFileExtension (f.getFileExtension());
        if (format == nullptr) return false;
        const auto tmp = f.getSiblingFile (f.getFileNameWithoutExtension() + ".finishing" + f.getFileExtension());
        tmp.deleteFile();
        {
            auto os = tmp.createOutputStream();
            if (os == nullptr) return false;
            std::unique_ptr<AudioFormatWriter> w (format->createWriterFor (os.release(), r->sampleRate, r->numChannels, (int) r->bitsPerSample, r->metadataValues, 0));
            if (w == nullptr || ! w->writeFromAudioReader (*r, 0, end)) { w.reset(); tmp.deleteFile(); return false; }
        }
        r.reset();
        return tmp.moveFileTo (f);
    }

private:

    // Reads a rendered file back: samples at full scale (clipped - a fixed-point file cannot hold more; a float
    // file can, but a player will clip them), and the integrated loudness (BS.1770) when one was asked for:
    // a loudness target is reached by turning the whole mix up or down, then the -1 dBTP ceiling may hold it lower
    static String checkRendered (const File& f, float wantedLufs, bool isFloat)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return {};
        int64 clipped = 0; float peak = 0;
        const int chunk = 16384;
        AudioBuffer<float> buf ((int) jmax (1u, r->numChannels), chunk);
        for (int64 pos = 0; pos < r->lengthInSamples; pos += chunk)
        {
            const auto num = (int) jmin ((int64) chunk, r->lengthInSamples - pos);
            r->read (&buf, 0, num, pos, true, true);
            for (int c = 0; c < buf.getNumChannels(); ++c)
            {
                auto* d = buf.getReadPointer (c);
                for (int i = 0; i < num; ++i) { const float a = std::abs (d[i]); peak = jmax (peak, a); if (a >= 0.99997f) ++clipped; }
            }
        }
        StringArray out;
        if (clipped > 0)
            out.add (String (clipped) + (isFloat ? " samples over 0 dBFS (kept in the float file, but a player will clip them)"
                                                 : " samples at full scale (clipped)") + " - turn the master or the loud track down, or use Peak -1 dB");
        if (wantedLufs < 0.0f)
        {
            const float got = LoudnessMeter::measureFile (*r, true);
            if (got > -99.0f)
            {
                if (wantedLufs - got > 1.0f)
                    out.add ("reached " + String (got, 1) + " LUFS, not " + String (wantedLufs, 0) + ": the -1 dBTP ceiling held it lower (the mix's peaks are high for its loudness)");
                else
                    out.add ("loudness " + String (got, 1) + " LUFS (asked " + String (wantedLufs, 0) + "); the whole mix was turned up or down to reach it");
            }
        }
        // a plain loudness note alone is not worth a window: only the problems are
        if (clipped == 0 && (wantedLufs >= 0.0f || out.isEmpty() || out[0].startsWith ("loudness"))) { if (! out.isEmpty()) RenderView::log ("info   " + out[0]); return {}; }
        return out.joinIntoString ("; ");
    }

    // The steps after a render at the project rate (32-bit float in): to `outRate` (0 = keep), (L + R) / 2 when `mono`,
    // the level (1 = sample peak to targetDb, 2 = loudness to targetDb LUFS with the true peak held under -1 dBTP,
    // gain only), TPDF dither once when going to 16 bit, written to `dest` in `format` (dest may be `src`)
    static bool finishFile (const File& src, const File& dest, AudioFormat* format, int bits, bool dither, int quality,
                            double outRate, bool mono, int normMode, float targetDb, double wrapAt = 0.0, StringPairArray meta = {}, double startSec = 0.0, float* gain = nullptr)      // (wrapAt > 0: what comes after this many seconds is added to the start; gain: > 0 = this gain in place of the level, otherwise the gain found goes there)
    {
        if (format == nullptr) return false;
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (src));
        if (rd == nullptr) return false;
        auto len = (int) rd->lengthInSamples;
        const int nch = (int) jmax (1u, rd->numChannels);
        AudioBuffer<float> b (nch, jmax (1, len));
        b.clear();
        rd->read (&b, 0, len, 0, true, true);
        double rate = rd->sampleRate;
        rd.reset();

        if (const int region = roundToInt (wrapAt * rate); region > 0 && region < len)
        {
            for (int c = 0; c < nch; ++c)
                for (int at = region; at < len; at += region) b.addFrom (c, 0, b, c, at, jmin (region, len - at));
            b.setSize (nch, region, true);
            len = region;
        }

        if (outRate > 0.0 && std::abs (outRate - rate) > 0.5)
        {
            std::vector<std::vector<float>> conv ((size_t) nch);
            {
                std::vector<std::thread> workers;          // one channel per thread
                for (int c = 0; c < nch; ++c)
                    workers.emplace_back ([&, c] { conv[(size_t) c] = maxresample::convert (b.getReadPointer (c), len, rate, outRate); });
                for (auto& w : workers) w.join();
            }
            const int newLen = (int) conv[0].size();
            b.setSize (nch, jmax (1, newLen), false, true, false);
            b.clear();
            for (int c = 0; c < nch; ++c) b.copyFrom (c, 0, conv[(size_t) c].data(), newLen);
            rate = outRate;
        }
        const int n = b.getNumSamples();

        if (mono && nch > 1)
        {
            AudioBuffer<float> m (1, n);
            for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < nch; ++c) v += b.getSample (c, i); m.setSample (0, i, v / (float) nch); }
            b = std::move (m);
        }

        if (gain != nullptr && *gain > 0.0f) { b.applyGain (*gain); normMode = 0; }
        if (normMode == 1)
        {
            float pk = 0.0f;
            for (int c = 0; c < b.getNumChannels(); ++c) pk = jmax (pk, b.getMagnitude (c, 0, n));
            if (pk > 1.0e-6f) { const float by = Decibels::decibelsToGain (targetDb) / pk; b.applyGain (by); if (gain != nullptr) *gain = by; }
        }
        else if (normMode == 2)
        {
            float lufs = -100.0f, tp = -100.0f;
            LoudnessMeter::measureBuffer (b, rate, lufs, tp, true);
            if (lufs > -70.0f)
            {
                float gainDb = targetDb - lufs;
                if (tp > -100.0f && tp + gainDb > -1.0f) gainDb = -1.0f - tp;
                b.applyGain (Decibels::decibelsToGain (gainDb));
                if (gain != nullptr) *gain = Decibels::decibelsToGain (gainDb);
            }
        }

        if (dither && bits == 16)
        {
            Random rnd; const float q = 1.0f / 32768.0f;
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < n; ++i) b.addSample (c, i, (rnd.nextFloat() - rnd.nextFloat()) * q);
        }

        // (app5-11) the writers cut the lower bits off: half a step up, so that 16 bit is rounded
        if (bits == 16 && dynamic_cast<OggVorbisAudioFormat*> (format) == nullptr)
            for (int c = 0; c < b.getNumChannels(); ++c) FloatVectorOperations::add (b.getWritePointer (c), 0.5f / 32768.0f, n);
        if (meta.size() > 0) te::AudioFileUtils::addBWAVStartToMetadata (meta, (te::SampleCount) std::llround (startSec * rate));        // (app5-9)

        auto tmp = dest.getSiblingFile (dest.getFileNameWithoutExtension() + ".finishing" + dest.getFileExtension());
        tmp.deleteFile();
        {
            auto os = tmp.createOutputStream();
            if (os == nullptr) return false;
            std::unique_ptr<AudioFormatWriter> w (format->createWriterFor (os.release(), rate, (unsigned int) b.getNumChannels(), bits, meta, quality));
            if (w == nullptr) { tmp.deleteFile(); return false; }
            if (! w->writeFromAudioSampleBuffer (b, 0, n)) { w.reset(); tmp.deleteFile(); return false; }
        }
        return tmp.moveFileTo (dest);
    }

    void addToProject (const File& f, te::TimePosition at, const String& name)
    {
        auto& edit = project.getEdit();
        auto t = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);
        if (t == nullptr) return;
        t->setName (name);
        te::AudioFile af (edit.engine, f);
        t->insertWaveClip (f.getFileNameWithoutExtension(), f, { { at, te::TimeDuration::fromSeconds (af.getLength()) }, {} }, false);
    }
};
