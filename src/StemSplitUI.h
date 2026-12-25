#pragma once
#include "Glass.h"
#include "NeuralModels.h"

//==============================================================================
// Stem Splitter windows (TODO 369 / 370, design/stem_splitter_v8): 1) the setup window: which parts and the quality;
// Split closes it and 2) a separate small progress window opens (the clip's own waveform, a scan line, the parts ticking off).
// Both are glass windows (Glass.h). Parts: Vocals, Drums, Bass, Other (+ Instrumental = the mix without the vocals).

namespace StemUI
{
    // the order on screen (Vocals first) -> the model's order (drums, bass, other, vocals)
    static constexpr int uiToModel[4] = { 3, 0, 1, 2 };
    inline const char* partName (int modelK) { static const char* n[4] = { "Drums", "Bass", "Other", "Vocals" }; return n[modelK]; }
    inline Colour partColour (int modelK)
    {
        static const uint32 c[4] = { 0xff2f8cff, 0xff7c4dff, 0xff1fd16a, 0xffff3d9a };     // drums blue, bass violet, other green, vocals pink
        return Colour (c[modelK]);
    }
    inline String lengthText (double secs) { return String::formatted ("%d:%02d", (int) secs / 60, (int) secs % 60); }

    //==========================================================================
    // the remembered quality: 0 Fast, 1 Balanced, 2 Best (the old on/off "Best quality" setting of 0.1.100 and before = Best)
    inline int savedQuality()
    {
        auto& s = Settings::get();
        if (s.containsKey ("stems.quality")) return jlimit (0, 2, s.getIntValue ("stems.quality", 1));
        return s.getBoolValue ("stems.best", false) ? 2 : 1;
    }

    class SetupDialog : public Component
    {
    public:
        // wanted[k]: drums, bass, other, vocals (the model's order); instrumental; quality 0 Fast, 1 Balanced, 2 Best
        std::function<void (std::array<bool, 4>, bool, int)> onSplit;

        SetupDialog (const String& clipName, double seconds) : clip (clipName), length (seconds)
        {
            auto wanted = Settings::get().getValue ("stems.wanted", "1111");
            for (int i = 0; i < 4; ++i)
            {
                const int k = uiToModel[i];
                parts.add (new Glass::Check (partName (k), partColour (k)));
                auto* c = parts.getLast();
                c->on = wanted[k] != '0';
                c->onChange = [this] { update(); };
                addAndMakeVisible (c);
            }
            instrumental.on = Settings::get().getBoolValue ("stems.instrumental", false);
            instrumental.onChange = [this] { update(); };
            addAndMakeVisible (instrumental);
            quality.items = { "Fast", "Balanced", "Best" };
            quality.selected = savedQuality();
            quality.onChange = [this] { update(); };
            addAndMakeVisible (quality);
            addAndMakeVisible (split); addAndMakeVisible (cancel);
            cancel.onClick = [this] { Glass::closeWindowOf (*this); };
            split.onClick = [this]
            {
                auto w = modelWanted();
                String s; for (bool b : w) s << (b ? "1" : "0");
                Settings::get().setValue ("stems.wanted", s);
                Settings::get().setValue ("stems.instrumental", instrumental.on);
                Settings::get().setValue ("stems.quality", quality.selected);
                auto cb = onSplit; const auto instr = instrumental.on; const auto q = quality.selected;
                Glass::closeWindowOf (*this);
                if (cb) cb (w, instr, q);
            };
            setSize (440, 376);           // (2026-12-26, design-24: the note's third line stood on the buttons)
            update();
        }

        std::array<bool, 4> modelWanted() const
        {
            std::array<bool, 4> w { false, false, false, false };
            for (int i = 0; i < 4; ++i) w[(size_t) uiToModel[i]] = parts[i]->on;
            return w;
        }

        void paint (Graphics& g) override
        {
            g.setColour (Glass::ink()); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (clip + " (" + lengthText (length) + ")", 26, 6, getWidth() - 52, 20, Justification::centredLeft, true);       // cut with ... when long
            g.setColour (Colours::white.withAlpha (0.14f));
            g.fillRect (26, 214, getWidth() - 52, 1);
            g.setColour (Glass::inkDim()); g.setFont (FontOptions (UI::fs (13.0f)));
            g.drawText ("Quality", 26, 224, 100, 30, Justification::centredLeft);
            g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawFittedText (note, 26, 262, getWidth() - 52, 44, Justification::topLeft, 3);
        }

        void resized() override
        {
            for (int i = 0; i < 4; ++i) parts[i]->setBounds (26, 36 + i * 32, 200, 32);
            instrumental.setBounds (26, 36 + 4 * 32 + 8, getWidth() - 52, 32);
            quality.setBounds (getWidth() - 26 - 220, 226, 220, 28);
            cancel.setBounds (getWidth() - 26 - 96 - 10 - 96, getHeight() - 52, 96, 30);
            split.setBounds (getWidth() - 26 - 96, getHeight() - 52, 96, 30);
        }

    private:
        String clip; double length = 0;
        OwnedArray<Glass::Check> parts;
        Glass::Check instrumental { "Also make an instrumental (everything but the vocals)" };
        Glass::Seg quality;
        Glass::Capsule split { "Split", true }, cancel { "Cancel" };
        String note;

        void update()
        {
            auto w = modelWanted();
            const bool any = std::any_of (w.begin(), w.end(), [] (bool b) { return b; }) || instrumental.on;
            split.setEnabled (any); split.repaint();
            bool need[4] = { w[0], w[1], w[2], w[3] || instrumental.on };
            int64 mb = 0;
            for (auto* f : NeuralModels::stemFiles (quality.selected, need))
                if (! NeuralModels::have (*f)) mb += f->bytes;
            note = quality.selected == 2 ? String ("Best: a fine-tuned model for each part and more overlap between chunks: the slowest, the cleanest. ")
                 : quality.selected == 1 ? String ("Balanced: one model for all parts, more overlap between chunks (about 1.5 times the model runs of Fast). ")
                                         : String ("Fast: one model for all parts. ");
            note << "Runs on this computer.";
            if (mb > 0) note << " Downloads once from GitHub: " << UI::whole ((double) mb / 1.0e6) << " MB.";
            repaint();
        }
    };

    //==========================================================================
    // what the separating thread tells the progress window (and what the window tells the thread)
    struct Run
    {
        std::atomic<float> progress { 0.0f };
        std::atomic<bool> cancel { false };
        const double startMs = Time::getMillisecondCounterHiRes();
        CriticalSection lock;
        String step;
        void setStep (const String& s) { const ScopedLock sl (lock); step = s; }
        String getStep() const { const ScopedLock sl (lock); return step; }
    };

    // the clip's own waveform as `bars` peaks, 0..1 (mono mix of the two channels)
    inline std::vector<float> makePeaks (const std::vector<float>& L, const std::vector<float>& R, int bars)
    {
        std::vector<float> p ((size_t) jmax (1, bars), 0.0f);
        const size_t n = jmin (L.size(), R.size());
        if (n == 0) return p;
        float top = 1.0e-6f;
        for (size_t b = 0; b < p.size(); ++b)
        {
            const size_t a = n * b / p.size(), e = jmax (a + 1, n * (b + 1) / p.size());
            float m = 0.0f;
            const size_t stride = jmax ((size_t) 1, (e - a) / 64);
            for (size_t i = a; i < e && i < n; i += stride) m = jmax (m, 0.5f * (std::abs (L[i]) + std::abs (R[i])));
            p[b] = m; top = jmax (top, m);
        }
        for (auto& v : p) v /= top;
        return p;
    }

    class ProgressView : public Component, private Timer
    {
    public:
        // need[k]: the parts being separated (model order); passes: how many model runs (Best: one per part; Fast: one)
        ProgressView (const String& clipName, double seconds, std::vector<float> peaksIn, std::array<bool, 4> wantedParts,
                      std::array<bool, 4> needParts, int passesIn, std::shared_ptr<Run> r)
            : clip (clipName), length (seconds), peaks (std::move (peaksIn)), wanted (wantedParts), need (needParts), passes (jmax (1, passesIn)), run (std::move (r))
        {
            addAndMakeVisible (cancel);
            cancel.onClick = [this] { run->cancel = true; cancel.text = String (CharPointer_UTF8 ("Cancelling\xe2\x80\xa6")); cancel.setEnabled (false); cancel.repaint(); };
            setSize (440, 214);
            startTimerHz (15);
        }

        void paint (Graphics& g) override
        {
            g.setColour (Glass::ink()); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText ("Separating " + clip + " (" + lengthText (length) + ")", 26, 6, getWidth() - 52, 20, Justification::centredLeft, true);

            // the waveform with the scan line
            auto wave = Rectangle<float> (26.0f, 34.0f, (float) getWidth() - 52.0f, 44.0f);
            g.setColour (Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (wave, 12.0f);
            g.setColour (Colours::white.withAlpha (0.14f)); g.drawRoundedRectangle (wave.reduced (0.5f), 12.0f, 1.0f);
            const float p = jlimit (0.0f, 1.0f, run->progress.load());
            {
                Graphics::ScopedSaveState ss (g);
                Path clipPath; clipPath.addRoundedRectangle (wave, 12.0f); g.reduceClipRegion (clipPath);
                const int n = (int) peaks.size();
                const float step = wave.getWidth() / (float) jmax (1, n);
                for (int i = 0; i < n; ++i)
                {
                    const float x = wave.getX() + ((float) i + 0.5f) * step;
                    const float h = jmax (1.0f, peaks[(size_t) i] * (wave.getHeight() * 0.5f - 4.0f));
                    g.setColour ((x - wave.getX()) / wave.getWidth() <= p ? Colour (0xff8f86d8) : Colour (0xff8f86d8).withAlpha (0.45f));
                    g.drawLine (x, wave.getCentreY() - h, x, wave.getCentreY() + h, jmax (1.0f, step * 0.7f));
                }
                const float sx = wave.getX() + wave.getWidth() * p;
                g.setGradientFill (ColourGradient (Colour (0x0022d3ee), sx - 44.0f, 0.0f, Colour (0x4222d3ee), sx, 0.0f, false));
                g.fillRect (Rectangle<float> (sx - 44.0f, wave.getY(), 44.0f, wave.getHeight()));
                g.setColour (Colour (0xff22d3ee)); g.fillRect (sx - 1.0f, wave.getY(), 2.0f, wave.getHeight());
            }

            // the bar
            auto bar = Rectangle<float> (26.0f, 92.0f, (float) getWidth() - 52.0f, 8.0f);
            g.setColour (Colours::black.withAlpha (0.28f)); g.fillRoundedRectangle (bar, 4.0f);
            g.setColour (Glass::violet()); g.fillRoundedRectangle (bar.withWidth (jmax (8.0f, bar.getWidth() * p)), 4.0f);

            // the parts: ticked off as their model run finishes
            const int doneRuns = (int) std::floor (p * (float) passes + 1.0e-4f);
            float x = 26.0f;
            const FontOptions partFont (UI::fs (12.5f));
            g.setFont (partFont);
            for (int i = 0; i < 4; ++i)
            {
                const int k = uiToModel[i];
                if (! need[(size_t) k]) continue;
                int runIndex = 0;                                    // Best: the model runs go drums, bass, other, vocals
                if (passes > 1) for (int j = 0; j < k; ++j) if (need[(size_t) j]) ++runIndex;
                const bool done = passes > 1 ? runIndex < doneRuns : p >= 0.999f;    // Fast: one run, all parts at its end
                const String name = (k == 3 && ! wanted[3]) ? String ("Instrumental") : String (partName (k));
                const String text = (done ? String (juce::CharPointer_UTF8 ("\xe2\x9c\x93 ")) : String()) + name;
                g.setColour (done ? Colour (0xff46e58a) : Glass::inkDim().withAlpha (0.8f));
                const int w = GlyphArrangement::getStringWidthInt (partFont, text) + 14;
                g.drawText (text, (int) x, 112, w, 20, Justification::centredLeft);
                x += (float) w + 8.0f;
            }

            g.setColour (Glass::inkDim()); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (run->getStep(), 26, 140, getWidth() - 52 - 120, 18, Justification::centredLeft, true);
            // the time left, from how fast this very run has gone (shown once it is past 5 %)
            if (p > 0.05f && p < 0.995f)
            {
                const double elapsed = (Time::getMillisecondCounterHiRes() - run->startMs) / 1000.0;
                const int left = (int) std::lround (elapsed * (1.0 - (double) p) / (double) p);
                g.drawText (String::formatted ("about %d:%02d left", left / 60, left % 60), getWidth() - 26 - 120, 140, 120, 18, Justification::centredRight);
            }
            g.drawText ("You can keep working.", 26, getHeight() - 42, 200, 18, Justification::centredLeft);
        }

        void resized() override { cancel.setBounds (getWidth() - 26 - 96, getHeight() - 48, 96, 30); }

    private:
        String clip; double length = 0;
        std::vector<float> peaks;
        std::array<bool, 4> wanted, need;
        int passes = 1;
        std::shared_ptr<Run> run;
        Glass::Capsule cancel { "Cancel" };
        void timerCallback() override { repaint(); }
    };
}
