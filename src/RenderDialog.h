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
    RenderChoice (ComboBox& b, StringArray l, bool chipsStyle = false) : box (b), labels (std::move (l)), chips (chipsStyle) {}
    ComboBox& box;
    StringArray labels;
    bool chips = false;
    int hover = -1;
    std::vector<Rectangle<float>> cells;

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
        const int sel = box.getSelectedItemIndex();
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
            g.drawText (labels[i], cr, Justification::centred, false);
        }
    }
    int cellAt (Point<float> p) const { for (size_t i = 0; i < cells.size(); ++i) if (cells[i].contains (p)) return (int) i; return -1; }
    void mouseMove (const MouseEvent& e) override { auto h = cellAt (e.position); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const MouseEvent&) override { hover = -1; repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        auto i = cellAt (e.position);
        if (i >= 0 && i != box.getSelectedItemIndex()) box.setSelectedItemIndex (i, sendNotification);
        repaint();
    }
};

class RenderQueue;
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

    RenderDialog (Project& p, std::function<void (const String&)> statusFn, QueueHooks queueFn)
        : project (p), status (std::move (statusFn)), queue (std::move (queueFn))
    {
        auto combo = [this] (ComboBox& c, const StringArray& items, const String& key, int def)
        {
            c.addItemList (items, 1);
            c.setSelectedItemIndex (jlimit (0, items.size() - 1, Settings::get().getIntValue ("render." + key, def)), dontSendNotification);
            c.onChange = [this, &c, key] { Settings::get().setValue ("render." + key, c.getSelectedItemIndex()); updateSummary(); };
            addAndMakeVisible (c);
        };
        combo (sourceBox, { "Master mix", "Stems: every track", "Stems: selected tracks", "Selected tracks as one mix" }, "source", 0);
        combo (rangeBox, { "Whole song", "Cycle range", "Time selection", "Each marker region", "Each selected clip" }, "range", 0);
        combo (formatBox, formatNames(), "format", 0);
        combo (bitsBox, { "16-bit", "24-bit", "32-bit float" }, "bits", 1);
        combo (rateBox, { "Project / device rate (" + String (jmax (44100.0, p.engine.getDeviceManager().getSampleRate()) / 1000.0, 1) + " kHz)", "44.1 kHz", "48 kHz", "88.2 kHz", "96 kHz" }, "rate", 0);
        combo (chanBox, { "Stereo", "Mono" }, "channels", 0);
        combo (levelBox, { "No normalising", "Peak -0.1 dB", "Peak -1 dB", "Loudness -14 LUFS (streaming, gain only)", "Loudness -16 LUFS (Apple, gain only)",
                           "Loudness -9 LUFS (club, gain only)", "Loudness -23 LUFS (broadcast, gain only)" }, "level", 0);
        combo (tailBox, { "No tail", "Tail 1 s", "Tail 2 s", "Tail 4 s", "Tail 8 s" }, "tail", 0);
        combo (qualityBox, { "320 kbps", "256 kbps", "192 kbps", "128 kbps" }, "quality", 0);

        auto toggle = [this] (ToggleButton& t, const String& text, const String& key, bool def)
        {
            t.setButtonText (text);
            t.setToggleState (Settings::get().getBoolValue ("render." + key, def), dontSendNotification);
            t.onClick = [this, &t, key] { Settings::get().setValue ("render." + key, t.getToggleState()); updateSummary(); };
            addAndMakeVisible (t);
        };
        toggle (masterFxT, "Master effects", "masterFx", true);
        toggle (ditherT, "Dither (16-bit)", "dither", true);
        toggle (wrapT, "Wrap the tail to the start (seamless loop)", "wrap", false);
        toggle (trimT, "Trim silence at both ends", "trim", false);
        toggle (addT, "Add the result to the project", "addToProject", false);
        toggle (revealT, "Show in Finder when done", "reveal", true);
        // (user 2026-11-13 23:14) as it plays: every block at real speed, the plug-ins in real-time mode exactly as in
        // playback - for plug-ins that misbehave when rendered faster than real time (Instinct crackled and came late)
        toggle (realT, "Online render (real time, as it plays - for plug-ins that glitch)", "realTime", false);
        toggle (mp3T, "Also an MP3 (320 kbps)", "alsoMp3", false);       // (2026-12-26, render-settings-42)

        addAndMakeVisible (nameEd);
        nameEd.onReturnKey = [this] { renderB.triggerClick(); };
        nameEd.setText (Settings::get().getValue ("render.pattern", "$project $region"), dontSendNotification);
        nameEd.onTextChange = [this] { Settings::get().setValue ("render.pattern", nameEd.getText()); updateSummary(); };
        folder = File (Settings::get().getValue ("render.folder"));
        if (! folder.isDirectory()) folder = Settings::userDir().getChildFile ("Renders");
        intoProject = Settings::get().getBoolValue ("render.intoProject", false);
        addAndMakeVisible (folderB);
        folderB.onClick = [this] { chooseFolder(); };
        addAndMakeVisible (renderB); addAndMakeVisible (queueB); addAndMakeVisible (cancelB);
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
        renderB.setToggleState (true, dontSendNotification); renderB.onColour = P().accent;          // (the main button: drawn in the accent colour)
        UI::styleField (nameEd);
        folderB.setTooltip ("Click to choose the folder");
        queueB.setEnabled (queue.add != nullptr);
        // the choices with few items are one click each (the boxes behind them stay hidden)
        for (auto* b : { &rangeBox, &formatBox, &bitsBox, &chanBox, &levelBox, &qualityBox }) b->setVisible (false);
        for (auto* ch : { &rangeSeg, &formatSeg, &bitsSeg, &chanSeg, &levelChips, &qualitySeg }) addAndMakeVisible (ch);
        updateSummary();
        setWantsKeyboardFocus (true);
        setSize (780, 642 + jmax (0, levelChips.heightFor (780 - 60) - 28));       // (2026-12-26, app5-7: two rows of levels pushed the last row of WHERE out)
    }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg1);
        // the cards and their headings
        for (auto& cd : cards)
        {
            auto r = cd.area.toFloat();
            g.setColour (c.bg2); g.fillRoundedRectangle (r, 12.0f);
            g.setColour (c.line); g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (10.5f), Font::bold));
            g.drawText (cd.title, cd.area.reduced (14, 0).withHeight (34).withTrimmedTop (6), Justification::centredLeft);
            if (cd.note.isNotEmpty()) { g.setFont (FontOptions (UI::fs (11.0f))); g.drawText (cd.note, cd.area.reduced (14, 0).withHeight (34).withTrimmedTop (6), Justification::centredRight); }
        }
        g.setFont (FontOptions (UI::fs (12.5f)));
        for (auto& l : labels) { g.setColour (c.text2); g.drawText (l.first, l.second, Justification::centredLeft); }
        // the song with the range that will be rendered
        if (! rangeStrip.isEmpty())
        {
            auto r = rangeStrip.toFloat();
            g.setColour (c.bg1); g.fillRoundedRectangle (r, 7.0f);
            g.setColour (c.line); g.drawRoundedRectangle (r.reduced (0.5f), 7.0f, 1.0f);
            const double len = jmax (1.0, songSeconds);
            for (auto& rg : rangesShown)
            {
                auto x0 = r.getX() + 3.0f + (float) (rg.getStart() / len) * (r.getWidth() - 6.0f);
                auto x1 = r.getX() + 3.0f + (float) (rg.getEnd() / len) * (r.getWidth() - 6.0f);
                auto hr = Rectangle<float> (x0, r.getY() + 3.0f, jmax (2.0f, x1 - x0), r.getHeight() - 6.0f);
                g.setColour (P().neutralFill.withAlpha (0.25f)); g.fillRoundedRectangle (hr, 4.0f);
                g.setColour (P().neutralFill); g.fillRect (hr.removeFromLeft (2.0f)); g.fillRect (Rectangle<float> (x1 - 2.0f, r.getY() + 3.0f, 2.0f, r.getHeight() - 6.0f));
            }
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (rangeText, rangeStrip.translated (0, rangeStrip.getHeight() + 2).withHeight (18), Justification::centredLeft);
        }
        // the footer
        g.setColour (c.bg2.darker (0.15f)); g.fillRect (footer);
        g.setColour (c.line); g.fillRect (footer.withHeight (1));
        auto sr = summaryArea;
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.5f), Font::bold));
        g.drawText (summaryTitle, sr.removeFromTop (sr.getHeight() / 2), Justification::bottomLeft, true);
        g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.5f)));
        g.drawText (queueMsg.isNotEmpty() ? queueMsg : summary, sr, Justification::topLeft, true);
    }

    void resized() override
    {
        labels.clear(); cards.clear();
        auto all = getLocalBounds();
        footer = all.removeFromBottom (64);
        {
            auto f = footer.reduced (16, 14);
            renderB.setBounds (f.removeFromRight (96)); f.removeFromRight (8);        // (2026-12-26, design-26)
            cancelB.setBounds (f.removeFromRight (96)); f.removeFromRight (8);
            queueB.setBounds (f.removeFromRight (120)); f.removeFromRight (8);
            f.removeFromRight (4);
            summaryArea = f;
        }
        auto r = all.reduced (16, 14);
        auto row = [&] (Rectangle<int>& in, const String& label, int h = 28) { auto rr = in.removeFromTop (h); in.removeFromTop (8); if (label.isNotEmpty()) labels.push_back ({ label, rr.removeFromLeft (92) }); return rr; };
        auto card = [&] (Rectangle<int> area, const String& title, const String& note = {}) { cards.push_back ({ area, title, note }); return area.reduced (14, 0).withTrimmedTop (40).withTrimmedBottom (12); };

        // top: WHAT | FORMAT
        auto top = r.removeFromTop (250); r.removeFromTop (12);
        auto what = card (top.removeFromLeft ((top.getWidth() - 12) / 2), "WHAT"); top.removeFromLeft (12);
        auto fmtA = card (top, "FORMAT");
        sourceBox.setBounds (row (what, "Source"));
        rangeSeg.setBounds (row (what, {}));
        rangeStrip = what.removeFromTop (30); what.removeFromTop (22);
        {
            auto rr = what.removeFromTop (26); what.removeFromTop (4);
            tailBox.setBounds (rr.removeFromRight (120));
            trimT.setBounds (rr);
        }
        wrapT.setBounds (what.removeFromTop (24));

        formatSeg.setBounds (row (fmtA, {}, 30));
        const bool lossy = formatIsLossy();
        bitsSeg.setVisible (! lossy); qualitySeg.setVisible (lossy && fmt() != ogg);
        {
            auto rr = row (fmtA, lossy ? "Quality" : "Bit depth");
            (lossy ? qualitySeg : bitsSeg).setBounds (rr.removeFromRight (jmin (rr.getWidth(), (lossy ? qualitySeg : bitsSeg).preferredWidth())));
        }
        { auto rr = row (fmtA, "Sample rate"); rateBox.setBounds (rr.removeFromRight (jmin (rr.getWidth(), 200))); }
        { auto rr = row (fmtA, "Channels"); chanSeg.setBounds (rr.removeFromRight (jmin (rr.getWidth(), chanSeg.preferredWidth()))); }
        {
            auto rr = fmtA.removeFromTop (24);
            masterFxT.setBounds (rr.removeFromLeft (rr.getWidth() / 2));
            ditherT.setBounds (rr);
            ditherT.setVisible (! lossy);
        }

        // LOUDNESS
        {
            const int h = levelChips.heightFor (r.getWidth() - 28);
            auto ld = card (r.removeFromTop (h + 54), "LOUDNESS"); r.removeFromTop (12);
            levelChips.setBounds (ld.withHeight (h));
        }
        // WHERE
        {
            auto js = (int) jobsCount;
            auto wh = card (r, "WHERE", String (js) + (js == 1 ? " file" : " files"));
            nameEd.setBounds (wh.removeFromTop (32)); wh.removeFromTop (8);
            folderB.setBounds (wh.removeFromTop (32)); wh.removeFromTop (8);
            auto rr = wh.removeFromTop (24);
            revealT.setBounds (rr.removeFromLeft (rr.getWidth() / 2));
            addT.setBounds (rr);
            wh.removeFromTop (4);
            auto last = wh.removeFromTop (24);
           #if MAXSTUDIO_LAME
            mp3T.setBounds (last.removeFromRight (190));
           #endif
            realT.setBounds (last);
        }
    }

    // UI test: name + render
    void debugRun (const String& name)
    {
        // (test hook) the source and the format can be chosen by environment: MAXSTUDIO_RENDER_SRC / _FMT = item index
        auto pick = [] (ComboBox& b, const char* env) { auto v = SystemStats::getEnvironmentVariable (env, {}); if (v.isNotEmpty()) b.setSelectedItemIndex (v.getIntValue(), sendNotificationSync); };
        pick (sourceBox, "MAXSTUDIO_RENDER_SRC"); pick (formatBox, "MAXSTUDIO_RENDER_FMT"); pick (chanBox, "MAXSTUDIO_RENDER_CH"); pick (levelBox, "MAXSTUDIO_RENDER_LEVEL");
        nameEd.setText (name, true); renderB.triggerClick();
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
    ComboBox sourceBox, rangeBox, formatBox, bitsBox, rateBox, chanBox, levelBox, tailBox, qualityBox;
    ToggleButton masterFxT, ditherT, wrapT, trimT, addT, revealT, realT, mp3T;
    TextEditor nameEd;
    struct FolderField : public UI::FlatButton      // (2026-12-26, design-38: a bare bold path; nothing said that a click changes it)
    {
        using UI::FlatButton::FlatButton;
        void paintButton (Graphics& g, bool over, bool) override
        {
            g.setColour (P().bg3.brighter (over ? 0.08f : 0.0f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 5.0f);
            auto r = getLocalBounds().reduced (10, 0);
            g.setFont (FontOptions (UI::fs (12.5f)));
            g.setColour (P().text2);
            g.drawText (String (CharPointer_UTF8 ("Change\xe2\x80\xa6")), r.removeFromRight (64), Justification::centredRight);
            g.drawText ("Folder:", r.removeFromLeft (52), Justification::centredLeft);
            g.setColour (P().text); g.drawFittedText (getButtonText(), r, Justification::centredLeft, 1, 0.8f);
        }
    } folderB { "" };
    UI::FlatButton renderB { "Render" }, queueB { "Add to Render Queue" }, cancelB { "Cancel" };
    File folder; bool intoProject = false;
    String summary, summaryTitle, rangeText;
    Rectangle<int> summaryArea, footer, rangeStrip;
    std::vector<std::pair<String, Rectangle<int>>> labels;
    struct Card { Rectangle<int> area; String title, note; };
    std::vector<Card> cards;
    std::vector<Range<double>> rangesShown;
    double songSeconds = 0;
    size_t jobsCount = 0;
    RenderChoice rangeSeg { rangeBox, { "Song", "Cycle", "Selection", "Markers", "Clips" } },
                 formatSeg { formatBox, { "WAV", "AIFF", "FLAC", "OGG", "MP3", "M4A" } },
                 bitsSeg { bitsBox, { "16", "24", "32 float" } },
                 chanSeg { chanBox, { "Stereo", "Mono" } },
                 levelChips { levelBox, { "As it is", String (CharPointer_UTF8 ("Peak \xe2\x88\x92" "0.1 dB")), String (CharPointer_UTF8 ("Peak \xe2\x88\x92" "1 dB")),
                                          String (CharPointer_UTF8 ("\xe2\x88\x92" "14 LUFS \xc2\xb7 streaming")), String (CharPointer_UTF8 ("\xe2\x88\x92" "16 LUFS \xc2\xb7 Apple")),
                                          String (CharPointer_UTF8 ("\xe2\x88\x92" "9 LUFS \xc2\xb7 club")), String (CharPointer_UTF8 ("\xe2\x88\x92" "23 LUFS \xc2\xb7 broadcast")) }, true },
                 qualitySeg { qualityBox, { "320", "256", "192", "128 kbps" } };
    std::unique_ptr<FileChooser> chooser;
    String lastError;
    StringArray notes;             // what the read-back of the rendered files found (clipping, loudness not reached)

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
    struct Job { String trackName, regionName; te::TimeRange range; juce::BigInteger tracks; bool master = true; StringArray ids; };      // (ids: the tracks of a stem, for the queue)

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

    String fileNameFor (const String& track, const String& region) const
    {
        auto& edit = project.getEdit();
        auto n = nameEd.getText().trim();
        if (n.isEmpty()) n = "$project $region";
        n = n.replace ("$project", project.getTitle())
             .replace ("$track", track)
             .replace ("$region", region == "song" ? String() : region)
             .replace ("$bpm", UI::tempoText (edit.tempoSequence.getTempo (0)->getBpm()) + "bpm")      // (2026-12-26, design-9: "127.5", never "127.49999")
             .replace ("$key", edit.state.getProperty ("maxKey").toString())
             .replace ("$date", Time::getCurrentTime().formatted ("%Y-%m-%d"));
        if (track.isNotEmpty() && ! nameEd.getText().contains ("$track")) n << " " << track;
        n = File::createLegalFileName (n.trim().replace ("  ", " "));
        return n.isEmpty() ? String ("Render") : n;
    }

    std::vector<Job> jobs()
    {
        std::vector<Job> out;
        auto& edit = project.getEdit();
        auto mode = sourceBox.getSelectedItemIndex();
        auto rs = ranges();
        for (auto& r : rs)
        {
            if (mode == 0)
            {
                juce::BigInteger all;
                for (int i = 0; i < te::getAllTracks (edit).size(); ++i) all.setBit (i);
                out.push_back ({ {}, r.first, r.second, all, true });
            }
            else if (mode == 3)
            {
                StringArray ids; for (auto* t : sourceTracks (3)) ids.add (t->itemID.toString());
                out.push_back ({ "selection", r.first, r.second, bitsFor (sourceTracks (3)), false, ids });
            }
            else
                for (auto* t : sourceTracks (mode))
                    out.push_back ({ t->getName(), r.first, r.second, bitsFor ({ t }), false, { t->itemID.toString() } });
        }
        return out;
    }

    // the piece(s) the window would render now: a short key, to see when the cycle / selection / clips changed under it
    String currentRangeKey()
    {
        String k = String (rangeBox.getSelectedItemIndex()) + ":" + String (sourceBox.getSelectedItemIndex()) + ":" + String ((int) project.getSelection().getItemsOfType<te::Clip>().size()) + ":";
        for (auto& r : ranges()) k << r.second.getStart().inSeconds() << "-" << r.second.getEnd().inSeconds() << ";";
        if (const int m = sourceBox.getSelectedItemIndex(); m > 0) for (auto* t : sourceTracks (m)) k << t->itemID.toString() << ",";      // (2026-12-26, render-settings-27)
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
        auto o = options();
        stemRules (o);
        int added = 0, skipped = 0;
        for (auto& j : jobs())
        {
            if (j.range.getLength().inSeconds() <= 0.001 || (! j.master && j.ids.isEmpty())) { ++skipped; continue; }
            o.ids = j.master ? StringArray() : j.ids;    // (2026-12-26, render-settings-43: stems go into the queue too, by their tracks' ids)
            const auto all = o.toText();                 // (2026-12-24: every setting of the window goes with the piece)
            auto out = folder.getChildFile (fileNameFor (j.trackName, j.regionName) + extOf (f));
            queue.add (project.getFile(), j.master ? j.regionName : j.trackName, j.range.getStart().inSeconds(), j.range.getEnd().inSeconds(), out, all);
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

    void updateSummary()
    {
        queueMsg.clear();
        folderB.setButtonText (intoProject && projectRenders() != File() ? "Project folder  " + String::fromUTF8 ("\xc2\xb7  ") + projectRenders().getFullPathName() : folder.getFullPathName());
        auto js = jobs();
        jobsCount = js.size();
        // the strip: the song, and the part(s) that will be rendered
        songSeconds = jmax (1.0, project.getEdit().getLength().inSeconds());
        rangesShown.clear();
        double total = 0;
        for (auto& j : js) { rangesShown.push_back ({ j.range.getStart().inSeconds(), j.range.getEnd().inSeconds() }); songSeconds = jmax (songSeconds, j.range.getEnd().inSeconds()); }
        auto mmss = [] (double t) { return String::formatted ("%d:%02d", (int) t / 60, (int) t % 60); };
        if (! js.empty())
        {
            for (auto& j : js) total += j.range.getLength().inSeconds();
            rangeText = js.size() == 1 ? mmss (js[0].range.getStart().inSeconds()) + String (CharPointer_UTF8 (" \xe2\x80\x93 ")) + mmss (js[0].range.getEnd().inSeconds())
                                       : String ((int) js.size()) + " parts, " + mmss (total) + " in all";
        }
        else rangeText = rangeBox.getSelectedItemIndex() == 4 && project.getSelection().getItemsOfType<te::Clip>().isEmpty() ? "No clip is selected" : "Nothing to render in this range";
        // (2026-12-26, app5-16) what lies before the first marker is in no file
        if (rangeBox.getSelectedItemIndex() == 3 && ! js.empty() && js[0].range.getStart().inSeconds() > 0.05)
            rangeText << "; 0:00 " << String (CharPointer_UTF8 ("\xe2\x80\x93 ")) << mmss (js[0].range.getStart().inSeconds()) << " is not in";
        // (2026-12-26, render-settings-28) "Selection" without one takes the cycle: said
        if (rangeBox.getSelectedItemIndex() == 2 && (double) project.getEdit().state.getProperty ("maxMarqueeStart", -1.0) < 0 && ! js.empty()) rangeText << "  (no time selection: the cycle)";
        // (2026-12-26, render-settings-11 / 12) what does not count for this source is off
        const int src = sourceBox.getSelectedItemIndex();
        masterFxT.setEnabled (src == 0);
        const bool stems = src == 1 || src == 2;
        trimT.setEnabled (! stems);
        levelChips.setEnabled (! stems); levelChips.setAlpha (stems ? 0.4f : 1.0f);
        mp3T.setEnabled (! formatIsLossy());
        // about how big the file(s) get
        {
            const double rates[] = { 0, 44100, 48000, 88200, 96000 };
            double rate = rates[jlimit (0, 4, rateBox.getSelectedItemIndex())];
            if (rate <= 0) rate = jmax (44100.0, project.engine.getDeviceManager().getSampleRate());
            const int ch = chanBox.getSelectedItemIndex() == 1 ? 1 : 2;
            const int bitsArr[] = { 16, 24, 32 };
            const double kbpsArr[] = { 320, 256, 192, 128 };
            double bytesPerSec = 0;
            switch (fmt())
            {
                case m4a:
                case mp3: bytesPerSec = kbpsArr[jlimit (0, 3, qualityBox.getSelectedItemIndex())] * 125.0; break;
                case ogg: bytesPerSec = 200.0 * 125.0; break;
                case flac: bytesPerSec = rate * ch * jmin (24, bitsArr[jlimit (0, 2, bitsBox.getSelectedItemIndex())]) / 8.0 * 0.6; break;
                case aiff: bytesPerSec = rate * ch * jmin (24, bitsArr[jlimit (0, 2, bitsBox.getSelectedItemIndex())]) / 8.0; break;
                default: bytesPerSec = rate * ch * bitsArr[jlimit (0, 2, bitsBox.getSelectedItemIndex())] / 8.0; break;
            }
            const double mb = bytesPerSec * total / (1024.0 * 1024.0);
            summaryTitle = js.empty() ? String ("Nothing to render")
                                      : (js.size() == 1 ? nameOnDisk (fileNameFor (js[0].trackName, js[0].regionName)) : String ((int) js.size()) + " files")
                                        + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + mmss (total) + String (CharPointer_UTF8 ("  \xc2\xb7  about ")) + (mb < 10 ? String (mb, 1) : String (roundToInt (mb))) + " MB";
        }
        summary = stems ? "Stems keep their level and start, so they line up." : "The render window closes by itself when it is done.";
        if ((fmt() == aiff || fmt() == flac) && bitsBox.getSelectedItemIndex() == 2) summary << "  AIFF / FLAC: 24-bit.";      // (2026-12-26, render-settings-26)
       #if ! MAXSTUDIO_LAME
        if (fmt() == mp3 && ! lameBinary().existsAsFile()) summary << "  MP3 needs the LAME encoder: in Terminal  brew install lame";
       #endif
        if (fmt() == m4a) summary << "  AAC uses the encoder built into macOS.";
        if (levelBox.getSelectedItemIndex() >= 3 && ! stems) summary << "  Loudness normalising keeps the true peak under -1 dBTP.";
        resized();
        repaint();
    }

    // everything the window asks for one file, as plain values: the queue keeps them with a piece and renders it the same way
    struct Options
    {
        int fmt = 0, bits = 24, level = 0, quality = 0; double rate = 0, tail = 0;
        bool mono = false, wrap = false, trim = false, online = false, dither = false, masterFx = true, add = false, mp3 = false;
        StringArray ids;                                 // (queue) the tracks of a stem; empty = the master mix
        String toText() const { return StringArray { String (fmt), String (bits), String (level), String (quality), String (rate), String (tail), String ((int) mono), String ((int) wrap), String ((int) trim),
                                                     String ((int) online), String ((int) dither), String ((int) masterFx), String ((int) mp3), ids.joinIntoString (",") }.joinIntoString ("|"); }
        static bool fromText (const String& t, Options& o)
        {
            auto p = StringArray::fromTokens (t, "|", {}); if (p.size() < 12) return false;
            o.fmt = p[0].getIntValue(); o.bits = p[1].getIntValue(); o.level = p[2].getIntValue(); o.quality = p[3].getIntValue(); o.rate = p[4].getDoubleValue(); o.tail = p[5].getDoubleValue();
            o.mono = p[6] == "1"; o.wrap = p[7] == "1"; o.trim = p[8] == "1"; o.online = p[9] == "1"; o.dither = p[10] == "1"; o.masterFx = p[11] == "1";
            o.mp3 = p.size() > 12 && p[12] == "1"; o.ids = StringArray::fromTokens (p.size() > 13 ? p[13] : String(), ",", {});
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
        o.dither = ditherT.getToggleState(); o.masterFx = masterFxT.getToggleState(); o.add = addT.getToggleState();
        o.mp3 = mp3T.getToggleState() && ! formatIsLossy();
        return o;
    }
    // (2026-12-26, render-settings-12) stems keep their balance and their common start: no level, no trim for each file by itself
    void stemRules (Options& o) const { const int src = sourceBox.getSelectedItemIndex(); if (src == 1 || src == 2) { o.level = 0; o.trim = false; } }
    // (2026-12-26, render-settings-41) the name the file really gets
    static bool replaces() { return Settings::get().getBoolValue ("render.replace", false); }
    String nameOnDisk (const String& base) const
    {
        if (replaces() && ! addT.getToggleState()) return base + extOf (fmt());
        return target().getNonexistentChildFile (base, extOf (fmt()), false).getFileName();
    }

    // (2026-12-24) one piece rendered by these settings into finalFile; what was written (File() = nothing, see lastError).
    // Static: nothing of the window is touched, it may be closed meanwhile
    static File renderPiece (te::Edit& edit, const Options& o, const Job& j, const File& finalFile,
                             const std::function<void (const String&)>& status, StringArray& notes, String& lastError, File* mp3Made = nullptr)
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
        if (! j.master) { noSolo = std::make_unique<te::FreezePointPlugin::ScopedTrackUnsoloer> (edit); edit.updateMuteSoloStatuses(); }
        // (2026-12-26, sound-14) the mix is rendered as it is heard, a Solo left on counts too: said
        if (j.master && edit.areAnyTracksSolo())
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
        const bool post = wantMono || resample || wrapTail;      // (the level is measured after the tail was added to the start)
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
                                                                p.metadata, j.range.getStart().inSeconds()); });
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
            RenderView::offWindow ([&] { note = checkRendered (out, li >= 3 && li <= 6 ? lufsWanted[li - 3] : 0.0f, finalBits == 32 && f == wav); });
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
        else if (o.mp3 && f != ogg)
        {
            // (2026-12-26, render-settings-42) the same sound as an MP3 beside it (up to 48 kHz: LAME takes no more)
            if (status) status ("Encoding the MP3" + String (CharPointer_UTF8 ("\xe2\x80\xa6")));
            const auto mp3File = finalFile.getParentDirectory().getNonexistentChildFile (finalFile.getFileNameWithoutExtension(), ".mp3", false);
            bool ok = false; String output;
            RenderView::offWindow ([&]
            {
                auto from = finalFile;
                if (rate > 48000.0)
                {
                    from = File::createTempFile (".wav");
                    if (! finishFile (finalFile, from, afm.getWavFormat(), 32, false, 0, std::fmod (rate, 44100.0) == 0.0 ? 44100.0 : 48000.0, false, 0, 0.0f)) { output = "sample rate step"; from.deleteFile(); return; }
                }
                ok = encodeMp3 (from, mp3File, 320, output, title, songBpm);
                if (from != finalFile) from.deleteFile();
            });
            if (! ok) notes.add ("No MP3 of " + finalFile.getFileName() + ": " + output);
            else if (mp3Made != nullptr) *mp3Made = mp3File;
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
        if (js.empty()) { queueMsg = "Nothing to render: check the range and the tracks."; repaint(); if (status) status ("Nothing to render"); return; }
        if (Prefs::flag ("render.saveFirst") && project.hasFile()) { project.save(); project.waitForWrites(); }      // (2026-12-26, render-settings-19: here, not when the window opens)
        auto f = fmt();
        int done = 0;
        notes.clear();
        if (const int src = sourceBox.getSelectedItemIndex(); src > 0)
            if (const auto muted = mutedNames (src); muted.isNotEmpty())
                notes.add ((src == 3 ? "Muted, so not heard in the mix: " : "Muted, so no stem was made: ") + muted);
        if (const int src = sourceBox.getSelectedItemIndex(); src == 1 || src == 2)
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
        stemRules (opts);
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
            auto base = fileNameFor (j.trackName, j.regionName);
            auto finalFile = folder.getNonexistentChildFile (base, extOf (f), false);
            File mp3File;
            auto written = renderPiece (edit, opts, j, finalFile, say, noted, failed, &mp3File);
            if (self == nullptr) return;                           // (the dialog was closed meanwhile: stop safely)
            notes = noted; if (failed.isNotEmpty()) lastError = failed;
            if (written == File()) { if (failed == "Render cancelled") break; continue; }
            ++done;
            if (written == finalFile) takeName (written, folder.getChildFile (base + extOf (f)));
            if (mp3File != File()) { takeName (mp3File, folder.getChildFile (base + ".mp3")); made.add (mp3File); }
            made.add (written);
            last = written;
            if (opts.add && f != mp3 && f != m4a) toAdd.push_back ({ written, j.range.getStart(), j.trackName.isEmpty() ? String ("Bounce") : j.trackName + " (bounce)" });
        }
        if (! toAdd.empty())
        {
            edit.getUndoManager().beginNewTransaction ("Add renders to the project");
            for (auto& a : toAdd) addToProject (a.f, a.at, a.name);
        }
        if (status) status (done > 0 ? "Rendered " + String (done) + " file(s) into " + folder.getFileName() : "Render failed: " + lastError);
        if ((done < (int) js.size() || lastError.startsWith ("Could not encode")) && lastError.isNotEmpty() && lastError != "Render cancelled")
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, done > 0 ? "Some files were not rendered" : "Render failed",
                                              lastError + "\n\nDetails: " + Settings::appDataDir().getChildFile ("render.log").getFullPathName());
        else if (done > 0 && ! notes.isEmpty())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rendered - worth a listen",
                                              notes.joinIntoString ("\n\n").substring (0, 1500));
        if (done > 0) rememberFolder (folder);
        if (done > 0 && revealT.getToggleState()) (done == 1 ? last : folder).revealToUser();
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
                            double outRate, bool mono, int normMode, float targetDb, double wrapAt = 0.0, StringPairArray meta = {}, double startSec = 0.0)      // (wrapAt > 0: what comes after this many seconds is added to the start)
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

        if (normMode == 1)
        {
            float pk = 0.0f;
            for (int c = 0; c < b.getNumChannels(); ++c) pk = jmax (pk, b.getMagnitude (c, 0, n));
            if (pk > 1.0e-6f) b.applyGain (Decibels::decibelsToGain (targetDb) / pk);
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
