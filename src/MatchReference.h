#pragma once
// Match to Reference (user 2026-11-09 14:46 / 14:57): a vocal clip tuned toward a reference vocal - smart, not 1:1:
// a note sung as the reference's note but out of tune moves toward it; a note sung another way on purpose (another
// note held, a run, a harmony line, another octave) stays. Only the note centres move, so the vibrato, the slides and
// the breaths stay the singer's own. One render command, no pitch editor (CLAUDE.md) - with one exception (the user,
// 2026-11-10 14:16): a note can be dragged to another tone by hand here. The engine is maxdsp/vocal (VocalMatch.h).
// Design (2026-11-10): design/match_reference_pitch.png (the pitch view: piano rows, note blocks, one pitch line, Play,
// Original | Matched, Zoom, Live on the track, the AI marks) and design/match_reference_controls.png (the controls:
// PITCH · AI, FEEL, VOICE · AI).
#include "maxdsp/vocal/VocalMatch.h"
#include "maxdsp/vocal/Rebuild.h"
#include "maxdsp/vocal/PYin.h"
#include "maxdsp/vocal/Synth.h"       // the self-test (synthetic singers)
#include <atomic>
#include <thread>

namespace MatchRef
{
    namespace mv = maxdsp::vocal;

    // the house's saturated colours (no yellow / amber)
    namespace C
    {
        const Colour violet (0xff7c4dff), cyan (0xff00c8ff), magenta (0xffe0249f), blue (0xff1f6bff), green (0xff00c853),
                     grey (0xff6b6f7a), lane (0xff0e0e14), laneRowW (0xff111119), laneRowB (0xff0d0d13), panel (0xff0e0e14),
                     line (0xff282838), text (0xffececf2), text2 (0xff9696a5), text3 (0xff646472);
    }

    inline Colour decisionColour (mv::MatchDecision d)
    {
        switch (d)
        {
            case mv::MatchDecision::tuned:   return C::violet;
            case mv::MatchDecision::kept:    return C::magenta;
            case mv::MatchDecision::harmony: return C::blue;
            case mv::MatchDecision::inTune:  return C::green;
            default:                         return C::grey;
        }
    }

    inline void spark (Graphics& g, float x, float y, float r, Colour c)
    {
        Path p;
        p.startNewSubPath (x, y - r); p.lineTo (x + r * 0.28f, y - r * 0.28f); p.lineTo (x + r, y); p.lineTo (x + r * 0.28f, y + r * 0.28f);
        p.lineTo (x, y + r); p.lineTo (x - r * 0.28f, y + r * 0.28f); p.lineTo (x - r, y); p.lineTo (x - r * 0.28f, y - r * 0.28f); p.closeSubPath();
        g.setColour (c); g.fillPath (p);
    }
    inline void aiTag (Graphics& g, Rectangle<float> r)
    {
        g.setGradientFill (ColourGradient (C::violet, r.getX(), 0, C::cyan, r.getRight(), 0, false));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (Colours::white); g.setFont (FontOptions (9.5f, Font::bold));
        g.drawText ("AI", r, Justification::centred);
    }

    // the look of the panel's controls: ring knobs (violet -> cyan, a bright dot at the tip), pill switches, pills
    struct Look : public LookAndFeel_V4
    {
        void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s) override
        {
            const auto c0 = s.getProperties().contains ("c0") ? Colour ((uint32) (int64) s.getProperties()["c0"]) : C::violet;
            const auto c1 = s.getProperties().contains ("c1") ? Colour ((uint32) (int64) s.getProperties()["c1"]) : C::cyan;
            const float r = (float) jmin (w, h) * 0.5f - 6.0f, cx = (float) x + (float) w * 0.5f, cy = (float) y + (float) h * 0.5f;
            Path bg; bg.addCentredArc (cx, cy, r, r, 0.0f, a0, a1, true);
            g.setColour (Colour (0xff262634)); g.strokePath (bg, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            const float a = a0 + pos * (a1 - a0);
            const int steps = 40;
            for (int i = 0; i < steps; ++i)
            {
                const float t0 = a0 + (a - a0) * (float) i / steps, t1 = a0 + (a - a0) * (float) (i + 1) / steps;
                Path seg; seg.addCentredArc (cx, cy, r, r, 0.0f, t0, t1 + 0.01f, true);
                g.setColour (c0.interpolatedWith (c1, (float) i / steps));
                g.strokePath (seg, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            const float px = cx + r * std::sin (a), py = cy - r * std::cos (a);
            g.setColour (c1.withAlpha (0.35f)); g.fillEllipse (px - 8, py - 8, 16, 16);
            g.setColour (Colours::white); g.fillEllipse (px - 4.5f, py - 4.5f, 9, 9);
        }
        void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool) override
        {
            const bool on = b.getToggleState();
            auto r = b.getLocalBounds().toFloat();
            const float h = jmin (20.0f, r.getHeight() - 2.0f), w = h * 1.8f;
            auto sw = Rectangle<float> (r.getX() + 1, r.getCentreY() - h / 2, w, h);
            const auto c = b.getProperties().contains ("on") ? Colour ((uint32) (int64) b.getProperties()["on"]) : C::violet;
            g.setColour (! b.isEnabled() ? Colour (0xff2a2a36) : on ? c : Colour (over ? 0xff3e3e50 : 0xff32323f));
            g.fillRoundedRectangle (sw, h / 2);
            const float k = h - 6, kx = on ? sw.getRight() - k - 3 : sw.getX() + 3;
            g.setColour (Colours::white.withAlpha (b.isEnabled() ? 1.0f : 0.4f)); g.fillEllipse (kx, sw.getY() + 3, k, k);
            g.setColour ((b.isEnabled() ? C::text : C::text3)); g.setFont (FontOptions (13.0f));
            g.drawText (b.getButtonText(), r.withTrimmedLeft (w + 10), Justification::centredLeft);
        }
        void drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down) override
        {
            auto r = b.getLocalBounds().toFloat().reduced (1.0f);
            const bool on = b.getToggleState();
            const float rad = b.getProperties().contains ("pill") ? r.getHeight() / 2 : 9.0f;
            if (b.getProperties().contains ("gradient"))
            {
                g.setGradientFill (ColourGradient (C::violet.brighter (over ? 0.15f : 0.0f), r.getX(), 0, C::blue.brighter (over ? 0.15f : 0.0f), r.getRight(), 0, false));
                g.fillRoundedRectangle (r, rad);
                if (! b.isEnabled()) { g.setColour (Colour (0x99141418)); g.fillRoundedRectangle (r, rad); }
                return;
            }
            auto c = on ? (b.getProperties().contains ("on") ? Colour ((uint32) (int64) b.getProperties()["on"]) : C::violet) : Colour (0xff282836);
            if (over && ! on) c = c.brighter (0.12f);
            if (down) c = c.darker (0.1f);
            g.setColour (c); g.fillRoundedRectangle (r, rad);
        }
        void drawButtonText (Graphics& g, TextButton& b, bool, bool) override
        {
            auto r = b.getLocalBounds();
            g.setColour (b.isEnabled() ? C::text : C::text3);
            g.setFont (FontOptions (b.getProperties().contains ("big") ? 14.0f : 12.5f, b.getProperties().contains ("big") ? Font::bold : Font::plain));
            if (b.getProperties().contains ("spark"))
            {
                const int tw = GlyphArrangement::getStringWidthInt (g.getCurrentFont(), b.getButtonText());
                const float x = (float) r.getCentreX() - (float) tw / 2 - 10;
                spark (g, x, (float) r.getCentreY(), 6.0f, Colours::white);
                g.drawText (b.getButtonText(), r.withTrimmedLeft (14), Justification::centred);
                return;
            }
            g.drawText (b.getButtonText(), r, Justification::centred);
        }
    };

    // what the dialog works on: the clip's part of its file (all channels) and a mono copy for the analysis
    struct Vocal
    {
        String clipName, trackName;
        double rate = 44100.0;
        double editStart = 0.0, length = 0.0;       // the clip on the timeline (seconds)
        int64 fileStart = 0;                        // the clip's first sample in its file
        AudioBuffer<float> channels;                // the clip's part of the file
        mv::Signal mono;
    };

    struct ReferenceChoice { String name; te::Track* track = nullptr; File file; };

    // the transport's round Play / Pause button
    struct PlayButton : public Button
    {
        bool playing = false;
        PlayButton() : Button ("Play") {}
        void paintButton (Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (C::violet.withAlpha (over ? 0.45f : 0.3f)); g.fillEllipse (r);
            r = r.reduced (4.0f);
            g.setColour (down ? C::violet.darker (0.15f) : C::violet); g.fillEllipse (r);
            const float cx = r.getCentreX(), cy = r.getCentreY(), s = r.getWidth() * 0.22f;
            g.setColour (Colours::white);
            if (playing) { g.fillRoundedRectangle (cx - s * 0.95f, cy - s, s * 0.6f, s * 2, 1.5f); g.fillRoundedRectangle (cx + s * 0.35f, cy - s, s * 0.6f, s * 2, 1.5f); }
            else { Path p; p.addTriangle (cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, cx + s * 1.1f, cy); g.fillPath (p); }
        }
    };
    struct StopButton : public Button
    {
        StopButton() : Button ("Stop") {}
        void paintButton (Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds().toFloat().reduced (2.0f);
            g.setColour (Colour (over ? 0xff34344a : 0xff282836)); g.fillRoundedRectangle (r, 9.0f);
            g.setColour (Colours::white); g.fillRect (r.withSizeKeepingCentre (11, 11));
        }
    };

    class Panel : public Component, private Timer
    {
    public:
        // readTrack: a track's sound over a timeline range at a rate (mono); render: the result goes to the clip (live:
        // the clip's live take is replaced, not a new take made)
        std::function<std::optional<AudioBuffer<float>> (te::Track&, te::TimeRange, double)> readTrack;
        std::function<void (const AudioBuffer<float>&, bool live)> onRender;

        Panel (te::Engine& e, std::shared_ptr<Vocal> v, std::vector<ReferenceChoice> choices, int preselect)
            : engine (e), vocal (std::move (v)), refs (std::move (choices))
        {
            setLookAndFeel (&look);
            setWantsKeyboardFocus (true);
            addAndMakeVisible (refBox);
            for (int i = 0; i < (int) refs.size(); ++i) refBox.addItem (refs[(size_t) i].name, i + 1);
            refBox.addSeparator();
            refBox.addItem (String (CharPointer_UTF8 ("Choose a file\xe2\x80\xa6")), 1000);
            refBox.setTextWhenNothingSelected ("Pick the reference vocal");
            refBox.onChange = [this] { referenceChosen(); };

            auto knob = [this] (Slider& s, double v, Colour c0 = C::violet, Colour c1 = C::cyan)
            {
                s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
                s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
                s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
                s.setRange (0.0, 1.0, 0.01);
                s.setValue (v, dontSendNotification);
                s.setDoubleClickReturnValue (true, v);
                s.getProperties().set ("c0", (int64) c0.getARGB()); s.getProperties().set ("c1", (int64) c1.getARGB());
                s.onValueChange = [this] { settingsChanged(); };
                addAndMakeVisible (s);
            };
            knob (howFar, settings.amount);
            knob (steady, settings.steady);
            knob (nola, settings.nola);
            knob (feel, settings.expression, C::magenta, C::violet);
            onScale.setButtonText ("Song's scale");
            onScale.setToggleState (settings.onScale, dontSendNotification);
            harmonies.setButtonText ("Own notes in tune");
            harmonies.setToggleState (settings.tuneHarmonies, dontSendNotification);
            formants.setButtonText ("Keep formants");
            formants.setToggleState (settings.keepFormants, dontSendNotification);
            refKey.setButtonText ("Reference's key");
            refKey.setToggleState (settings.toReferenceKey, dontSendNotification);
            for (auto* b : { &onScale, &harmonies, &formants, &refKey }) { b->onClick = [this] { settingsChanged(); }; addAndMakeVisible (*b); }
            // Max Rebuild (2026-11-10): the badly sung places from the singer's own voice (needs ContentVec)
            rebuild.setButtonText ({});
            rebuild.getProperties().set ("on", (int64) C::cyan.getARGB());
            rebuild.setToggleState (NeuralModels::haveContentVec(), dontSendNotification);
            rebuild.setEnabled (NeuralModels::haveContentVec());
            rebuild.onClick = [this] { previewStale = true; editChanged (-1); repaint(); };
            addAndMakeVisible (rebuild);
            auto pills = [this] (std::array<TextButton, 3>& bs, const char* const* names, int group, int sel, std::function<void (int)> onPick)
            {
                for (int i = 0; i < 3; ++i)
                {
                    auto& b = bs[(size_t) i];
                    b.setButtonText (names[i]);
                    b.setClickingTogglesState (true);
                    b.setRadioGroupId (group);
                    b.getProperties().set ("pill", true);
                    b.setToggleState (i == sel, dontSendNotification);
                    b.onClick = [&b, onPick, i] { if (b.getToggleState()) onPick (i); };
                    addAndMakeVisible (b);
                }
            };
            static const char* tn[3] = { "Off", "Gentle", "Tight" };
            static const char* wn[3] = { "Strict", "Balanced", "Loose" };
            pills (timingBtn, tn, 7731, settings.timing, [this] (int) { settingsChanged(); });
            pills (wayBtn, wn, 7732, settings.ownWay < 0.3 ? 0 : settings.ownWay > 0.6 ? 2 : 1, [this] (int) { settingsChanged(); });

            // the transport
            addAndMakeVisible (playBtn); addAndMakeVisible (stopBtn);
            playBtn.onClick = [this] { togglePlay(); };
            stopBtn.onClick = [this] { stopPlayer(); playPos = 0.0; repaint(); };
            for (int i = 0; i < 2; ++i)
            {
                auto& b = srcBtn[(size_t) i];
                b.setButtonText (i == 0 ? "Original" : "Matched");
                b.setClickingTogglesState (true); b.setRadioGroupId (7733);
                b.setToggleState (i == 1, dontSendNotification);
                b.onClick = [this, i] { if (srcBtn[(size_t) i].getToggleState()) sourceChanged(); };
                addAndMakeVisible (b);
            }
            live.setButtonText ("Live on the track");
            live.onClick = [this] { if (live.getToggleState()) { liveDue = Time::getMillisecondCounter() + 200; startTimerHz (15); } repaint(); };
            addAndMakeVisible (live);
            zoom.setSliderStyle (Slider::LinearHorizontal);
            zoom.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            zoom.setRange (1.0, 24.0, 0.01); zoom.setSkewFactor (0.5);
            zoom.setValue (1.0, dontSendNotification);
            zoom.setColour (Slider::trackColourId, C::violet); zoom.setColour (Slider::backgroundColourId, Colour (0xff2d2d3a));
            zoom.setColour (Slider::thumbColourId, Colours::white);
            zoom.onValueChange = [this] { const double c = viewStart + viewLen() * 0.5; viewLenSec = vocal->length / zoom.getValue(); viewStart = c - viewLen() * 0.5; clampView(); repaint(); };
            addAndMakeVisible (zoom);
            viewLenSec = std::max (0.5, vocal->length);

            renderBtn.setButtonText ("Render as a new take");
            renderBtn.getProperties().set ("gradient", true); renderBtn.getProperties().set ("big", true); renderBtn.getProperties().set ("spark", true);
            renderBtn.onClick = [this] { renderTake(); };
            addAndMakeVisible (renderBtn);
            setSize (1360, 728);
            enableButtons();
            firstChoice = preselect;
        }

        // after readTrack / onRender are set: the preselected reference is analysed straight away
        void begin()
        {
            if (firstChoice >= 0 && firstChoice < (int) refs.size()) refBox.setSelectedId (firstChoice + 1, sendNotificationSync);
        }

        ~Panel() override
        {
            stopPlayer();
            if (job) job->cancel = true;
            if (worker.joinable()) worker.join();
            setLookAndFeel (nullptr);
        }

        // tests
        bool analysing() const { return job != nullptr && ! job->done; }
        bool hasResult() const { return ! an.notes.empty(); }
        const mv::MatchAnalysis& analysis() const { return an; }
        mv::MatchSettings& currentSettings() { return settings; }
        String statsText() const { return stats; }
        void chooseReference (int i) { refBox.setSelectedId (i + 1, sendNotificationSync); }
        void toggleNote (int i) { mv::toggleMatchNote (an, i, settings); updateStats(); editChanged (i); repaint(); }
        void dragNoteTo (int i, double cents) { mv::setMatchNoteTarget (an, i, cents, settings); updateStats(); editChanged (i); repaint(); }
        void pressRender() { renderTake(); }
        void setTiming (int i) { timingBtn[(size_t) std::clamp (i, 0, 2)].setToggleState (true, sendNotificationSync); }
        void setLive (bool on) { live.setToggleState (on, sendNotificationSync); }
        void waitForWork() { if (worker.joinable()) worker.join(); timerCallback(); }
        void waitUntilIdle (int ms = 60000)
        {
            const auto end = Time::getMillisecondCounter() + (uint32) ms;
            while (Time::getMillisecondCounter() < end)
            {
                waitForWork();
                if (job == nullptr && ! pendingRegion && ! pendingFull && (! live.getToggleState() || liveDue == 0)) break;
                if (live.getToggleState() && liveDue != 0) liveDue = 1;          // (tests: no waiting for the idle time)
                timerCallback();
            }
        }
        const AudioBuffer<float>& previewBuffer() const { return matchedPreview; }
        int liveRenders() const { return liveCount; }

    private:
        struct Job
        {
            std::atomic<double> progress { 0.0 };
            std::atomic<bool> cancel { false }, done { false };
            mv::MatchAnalysis result;
            AudioBuffer<float> rendered;
            String error;
            int kind = 0;               // 0 analysis, 1 the preview (mono, whole), 2 the take, 3 a stretch of the preview, 4 the live take
            bool neural = false;        // the reference's pitch came from the neural model
            std::shared_ptr<mv::ContentFeatures> content;     // the vocal's content features (Rebuild)
            std::vector<double> vocalConf;                     // RMVPE's confidence on the vocal, per 10 ms
            int rebuiltPlaces = -1;                            // (a render with Rebuild)
            std::shared_ptr<mv::TimbreTrack> timbre;           // (a whole render: kept for the stretches)
            double from = 0.0;                                 // (a stretch: where it starts, seconds)
        };

        Look look;
        te::Engine& engine;
        std::shared_ptr<Vocal> vocal;
        std::vector<ReferenceChoice> refs;
        mv::MatchAnalysis an;
        mv::MatchSettings settings;
        mv::PitchEdit editCache;                                // the edit as shown (the pitch line)
        std::shared_ptr<Job> job;
        std::vector<mv::TimingAnchor> anchors;
        std::thread worker;
        String stats, message;
        ComboBox refBox;
        Slider howFar, steady, nola, feel, zoom;
        ToggleButton harmonies, formants, refKey, onScale, rebuild, live;
        std::array<TextButton, 3> timingBtn, wayBtn;
        std::array<TextButton, 2> srcBtn;
        PlayButton playBtn; StopButton stopBtn;
        TextButton renderBtn;
        std::shared_ptr<mv::ContentFeatures> content;
        std::vector<double> vocalConf;
        std::shared_ptr<mv::TimbreTrack> timbre;                // from the last whole render (the AI marks; the stretches)
        int rebuiltPlaces = -1;
        bool neuralPitch = false;
        Rectangle<int> laneR, keysR, rulerR, transportR, legendR, ctrlR, footR, vocalR, refR;
        Rectangle<int> secPitch, secFeel, secVoice, rebuildCard;
        int lastRef = -1, firstChoice = -1;
        double viewStart = 0.0, viewLenSec = 1.0;
        // the player
        AudioBuffer<float> previewBuf;
        std::unique_ptr<MemoryAudioSource> previewSrc;
        AudioTransportSource transport;
        AudioSourcePlayer player;
        bool playerOn = false;
        int playingWhich = -1;          // 0 = original, 1 = matched
        double playPos = 0.0;           // where Play starts (seconds into the clip)
        bool previewStale = true, playWhenReady = false;
        AudioBuffer<float> matchedPreview;
        // the live preview: what changed since the last render
        bool pendingFull = false, pendingRegion = false;
        double dirty0 = 1e9, dirty1 = -1e9;
        uint32 liveDue = 0;             // when the live take is due (ms counter; 0 = nothing to do)
        int liveCount = 0;
        // dragging a note
        int dragNote = -1; float dragY0 = 0; double dragCents0 = 0, dragCents = 0; bool dragMoved = false;

        double viewLen() const { return std::max (0.25, viewLenSec); }
        void clampView() { viewStart = std::clamp (viewStart, 0.0, std::max (0.0, vocal->length - viewLen())); }

        void enableButtons()
        {
            const bool ready = hasResult() && (job == nullptr || job->kind == 3 || job->kind == 4 || job->kind == 1);
            for (auto& b : timingBtn) b.setEnabled (! hasResult() || an.timingAvailable());
            refKey.setVisible (hasResult() && an.keyShiftCents != 0.0);
            playBtn.setEnabled (vocal->mono.samples.size() > 0);
            srcBtn[1].setEnabled (hasResult());
            live.setEnabled (hasResult() && onRender != nullptr);
            renderBtn.setEnabled (ready && job == nullptr);
        }

        void referenceChosen()
        {
            const int id = refBox.getSelectedId();
            if (id == 1000)
            {
                auto chooser = std::make_shared<FileChooser> ("The reference vocal", File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a");
                Component::SafePointer<Panel> safe (this);
                chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [safe, chooser] (const FileChooser& fc)
                {
                    if (safe == nullptr) return;
                    if (fc.getResult().existsAsFile())
                    {
                        safe->refs.push_back ({ fc.getResult().getFileName(), nullptr, fc.getResult() });
                        const int i = (int) safe->refs.size() - 1;
                        safe->refBox.clear (dontSendNotification);
                        for (int k = 0; k < (int) safe->refs.size(); ++k) safe->refBox.addItem (safe->refs[(size_t) k].name, k + 1);
                        safe->refBox.addSeparator();
                        safe->refBox.addItem (String (CharPointer_UTF8 ("Choose a file\xe2\x80\xa6")), 1000);
                        safe->refBox.setSelectedId (i + 1, sendNotificationSync);
                    }
                    else if (safe->lastRef >= 0) safe->refBox.setSelectedId (safe->lastRef + 1, dontSendNotification);
                    else safe->refBox.setSelectedId (0, dontSendNotification);
                });
                return;
            }
            const int i = id - 1;
            if (i < 0 || i >= (int) refs.size() || i == lastRef) return;
            lastRef = i;
            startAnalysis (refs[(size_t) i]);
        }

        // the reference's sound: a track over the clip's time (+-3 s: the singers need not be in time), or a file
        std::optional<mv::Signal> referenceSignal (const ReferenceChoice& c)
        {
            mv::Signal s;
            s.sampleRate = vocal->rate;
            if (c.track != nullptr)
            {
                if (! readTrack) return {};
                const double a = std::max (0.0, vocal->editStart - 3.0), b = vocal->editStart + vocal->length + 3.0;
                auto buf = readTrack (*c.track, { te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) }, vocal->rate);
                if (! buf || buf->getNumSamples() == 0) return {};
                s.samples.assign ((size_t) buf->getNumSamples(), 0.0f);
                for (int ch = 0; ch < buf->getNumChannels(); ++ch)
                    for (int i = 0; i < buf->getNumSamples(); ++i) s.samples[(size_t) i] += buf->getSample (ch, i) / (float) buf->getNumChannels();
                return s;
            }
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (c.file));
            if (r == nullptr || r->lengthInSamples <= 0) return {};
            const int n = (int) std::min<int64> (r->lengthInSamples, (int64) (r->sampleRate * 600));
            AudioBuffer<float> b ((int) r->numChannels, n);
            r->read (&b, 0, n, 0, true, true);
            const double ratio = r->sampleRate / vocal->rate;
            const int m = (int) (n / ratio);
            s.samples.assign ((size_t) m, 0.0f);
            for (int i = 0; i < m; ++i)
            {
                const double x = i * ratio; const int j = (int) x; const float f = (float) (x - j);
                if (j + 1 >= n) break;
                float v = 0;
                for (int ch = 0; ch < b.getNumChannels(); ++ch) v += b.getSample (ch, j) + (b.getSample (ch, j + 1) - b.getSample (ch, j)) * f;
                s.samples[(size_t) i] = v / (float) b.getNumChannels();
            }
            return s;
        }

        void startAnalysis (const ReferenceChoice& c)
        {
            stopPlayer();
            if (job) job->cancel = true;
            if (worker.joinable()) worker.join();
            an = {};
            previewStale = true; matchedPreview.setSize (0, 0); timbre = nullptr;
            auto ref = referenceSignal (c);
            if (! ref) { message = "The reference could not be read (" + c.name + ")"; job = nullptr; enableButtons(); repaint(); return; }
            message = {};
            job = std::make_shared<Job>();
            auto j = job;
            auto v = vocal;
            const double refStart = c.track != nullptr ? std::max (0.0, vocal->editStart - 3.0) - vocal->editStart
                                                       : std::numeric_limits<double>::quiet_NaN();
            worker = std::thread ([j, v, refStart, r = std::move (*ref)]
            {
                std::vector<double> refHz;
                mv::MatchExtras ex;
                {
                    std::vector<float> rs (r.samples.begin(), r.samples.end());
                    if (NeuralModels::vocalPitch (rs, r.sampleRate, refHz, [j] (float x) { j->progress = 0.05 * x; return ! j->cancel.load(); }) && ! refHz.empty())
                    {
                        ex.referenceNeuralHz = &refHz;
                        j->neural = true;
                    }
                }
                std::vector<double> vocHz;
                std::vector<float> vs (v->mono.samples.begin(), v->mono.samples.end());
                if (j->neural)
                {
                    if (NeuralModels::vocalPitch (vs, v->mono.sampleRate, vocHz, [j] (float x) { j->progress = 0.05 + 0.05 * x; return ! j->cancel.load(); }, &j->vocalConf) && ! vocHz.empty())
                        ex.vocalFillHz = &vocHz;
                }
                double base = j->neural ? 0.1 : 0.0;
                if (NeuralModels::haveContentVec())
                {
                    auto cf = std::make_shared<mv::ContentFeatures>();
                    int rows = 0;
                    const double b0 = base;
                    if (NeuralModels::contentFeatures (vs, v->mono.sampleRate, cf->data, rows, [j, b0] (float x) { j->progress = b0 + 0.15 * x; return ! j->cancel.load(); }) && rows > 0)
                    {
                        cf->dim = 768; cf->frameSeconds = 0.02;
                        j->content = cf;
                    }
                    base += 0.15;
                }
                j->result = mv::analyseMatch (v->mono, r, [j, base] (double x) { j->progress = base + (1.0 - base) * x; return ! j->cancel.load(); }, ex);
                j->result.refStartInVocal = refStart;
                j->done = true;
            });
            startTimerHz (15);
            enableButtons();
            repaint();
        }

        void settingsChanged()
        {
            settings.amount = howFar.getValue();
            settings.tuneHarmonies = harmonies.getToggleState();
            settings.tuneOwnNotes = harmonies.getToggleState();
            settings.steady = steady.getValue();
            settings.nola = nola.getValue();
            settings.keepFormants = formants.getToggleState();
            settings.toReferenceKey = refKey.getToggleState();
            settings.onScale = onScale.getToggleState();
            settings.expression = feel.getValue();
            settings.expressionPitch = 0.43 * feel.getValue();     // the vibrato part: 30 % at 70 % (the user's W)
            static const double ways[3] = { 0.2, 0.35, 0.75 };
            for (int i = 0; i < 3; ++i) if (wayBtn[(size_t) i].getToggleState()) settings.ownWay = ways[i];
            for (int i = 0; i < 3; ++i) if (timingBtn[(size_t) i].getToggleState()) settings.timing = i;
            if (hasResult() && ! an.timingAvailable()) settings.timing = 0;
            mv::decideMatch (an, settings);
            updateStats();
            editChanged (-1);
            repaint();
        }

        // something changed: a note (index) or everything (-1). A playing preview follows at once: a moved note's
        // stretch is rendered again and spliced in; a control means the whole preview again. Live: the track after.
        void editChanged (int note)
        {
            if (! hasResult()) return;
            if (note >= 0 && note < (int) an.notes.size() && ! previewStale && settings.timing == 0 && matchedPreview.getNumSamples() > 0)
            {
                const auto& n = an.notes[(size_t) note].note;
                dirty0 = std::min (dirty0, n.start); dirty1 = std::max (dirty1, n.end);
                pendingRegion = true;
            }
            else { previewStale = true; pendingFull = true; pendingRegion = false; dirty0 = 1e9; dirty1 = -1e9; }
            if (live.getToggleState()) liveDue = Time::getMillisecondCounter() + 800;
            startTimerHz (15);
            pumpWork();
        }

        void updateStats()
        {
            int c[5] = {}; double off = 0; int nOff = 0, byHand = 0;
            for (auto& n : an.notes)
            {
                ++c[(int) n.decision];
                if (n.decision == mv::MatchDecision::tuned) { off += std::abs (n.refCents - n.userCents); ++nOff; }
                if (! std::isnan (n.manualCents)) ++byHand;
            }
            if (an.notes.empty()) { stats = {}; return; }
            stats = String (c[0]) + " notes tuned"
                  + (nOff > 0 ? " (" + String (CharPointer_UTF8 ("\xc2\xb1")) + String (roundToInt (off / nOff)) + " c off)" : String())
                  + ", " + String (c[1]) + " kept as your own"
                  + (byHand > 0 ? ", " + String (byHand) + " moved by hand" : String())
                  + (c[2] > 0 ? ", " + String (c[2]) + " in a harmony line" : String())
                  + ", " + String (c[3]) + " already in tune"
                  + (rebuiltPlaces > 0 && rebuild.getToggleState() ? ", " + String (rebuiltPlaces) + " places rebuilt from your voice" : String())
                  + (settings.expression > 0.0 ? ", the reference's feel at " + String (roundToInt (settings.expression * 100)) + " %" : String());
            anchors = mv::matchTiming (an, settings, vocal->length);
            double ms = 0; int moved = 0;
            for (auto& a : anchors) if (std::abs (a.to - a.from) > 0.002) { ms += std::abs (a.to - a.from) * 1000.0; ++moved; }
            if (moved > 0) stats << ", " << moved << " note starts moved (" << roundToInt (ms / moved) << " ms)";
            editCache = mv::matchEdit (an, settings);
        }

        void timerCallback() override
        {
            if (job != nullptr && job->done)
            {
                if (worker.joinable()) worker.join();
                auto j = job;
                job = nullptr;
                finished (*j);
            }
            pumpWork();
            if (playerOn)
            {
                playPos = transport.getCurrentPosition();
                if (! transport.isPlaying()) { stopPlayer(); playPos = 0.0; }
                // the view follows the playhead
                if (playPos > viewStart + viewLen() * 0.92) { viewStart = playPos - viewLen() * 0.1; clampView(); }
            }
            playBtn.playing = playerOn; playBtn.repaint();
            if (job == nullptr && ! playerOn && ! pendingFull && ! pendingRegion && liveDue == 0) stopTimer();
            repaint();
        }

        void finished (Job& j)
        {
            if (j.kind == 0)
            {
                an = std::move (j.result);
                neuralPitch = j.neural;
                content = j.content;
                vocalConf = std::move (j.vocalConf);
                rebuiltPlaces = -1;
                mv::decideMatch (an, settings);
                updateStats();
                if (an.notes.empty()) message = "No sung notes were found in this clip";
                viewStart = 0.0; viewLenSec = vocal->length / zoom.getValue();
            }
            else if (j.kind == 1)
            {
                matchedPreview = std::move (j.rendered);
                previewStale = pendingFull;          // (an edit came in meanwhile: again)
                if (j.timbre != nullptr) timbre = j.timbre;
                if (j.rebuiltPlaces >= 0) { rebuiltPlaces = j.rebuiltPlaces; updateStats(); }
                if (playWhenReady || (playerOn && playingWhich == 1)) { playWhenReady = false; play (matchedPreview, 1, playerOn ? transport.getCurrentPosition() : playPos); }
            }
            else if (j.kind == 3)
            {
                // the stretch into the preview (and into what is playing, in place)
                const int s0 = (int) std::lround (j.from * vocal->rate);
                for (auto* dst : { &matchedPreview, &previewBuf })
                {
                    if (dst == &previewBuf && ! (playerOn && playingWhich == 1)) continue;
                    if (dst->getNumSamples() == 0) continue;
                    for (int i = 0; i < j.rendered.getNumSamples() && s0 + i < dst->getNumSamples(); ++i)
                        for (int ch = 0; ch < dst->getNumChannels(); ++ch) dst->setSample (ch, s0 + i, j.rendered.getSample (std::min (ch, j.rendered.getNumChannels() - 1), i));
                }
            }
            else if (j.kind == 2 || j.kind == 4)
            {
                if (j.rendered.getNumSamples() > 0 && onRender) { onRender (j.rendered, j.kind == 4); if (j.kind == 4) ++liveCount; }
                if (j.kind == 2) message = j.rendered.getNumSamples() > 0 ? "Rendered: the clip plays the matched take (Takes in the clip menu go back)" : "The render failed";
                else message = "Live: the track plays the matched voice";
                if (j.rebuiltPlaces >= 0) { rebuiltPlaces = j.rebuiltPlaces; updateStats(); }
            }
            enableButtons();
            repaint();
        }

        // the next piece of work, when the worker is free: a stretch, the whole preview (when wanted), the live take
        void pumpWork()
        {
            if (job != nullptr || ! hasResult()) return;
            const bool wantPreview = playWhenReady || (playerOn && playingWhich == 1);
            if (pendingRegion && matchedPreview.getNumSamples() > 0)
            {
                pendingRegion = false;
                const double a = dirty0, b = dirty1; dirty0 = 1e9; dirty1 = -1e9;
                startRender (3, a, b);
                return;
            }
            if (pendingFull && wantPreview) { pendingFull = false; startRender (1); return; }
            if (liveDue != 0 && live.getToggleState() && Time::getMillisecondCounter() >= liveDue) { liveDue = 0; startRender (4); return; }
        }

        // a render on the worker: 1 the preview (mono), 2 the take (every channel), 3 a stretch of the preview, 4 the live take
        void startRender (int kind, double t0 = 0.0, double t1 = 0.0)
        {
            if (job != nullptr || an.notes.empty()) return;
            job = std::make_shared<Job>();
            job->kind = kind;
            auto j = job; auto v = vocal; auto a = an; auto s = settings;
            const bool mono = kind == 1 || kind == 3;
            auto cf = rebuild.getToggleState() ? content : nullptr;
            auto conf10 = vocalConf;
            auto keepTimbre = rebuild.getToggleState() ? timbre : nullptr;
            worker = std::thread ([j, v, a, s, mono, cf, conf10, keepTimbre, kind, t0, t1]() mutable
            {
                // Rebuild: the timbre track from the singer's own well sung places (Rebuild.h); a stretch reuses the
                // last whole render's
                std::shared_ptr<mv::TimbreTrack> tt = keepTimbre;
                if (cf != nullptr && (kind != 3 || tt == nullptr))
                {
                    const auto e0 = mv::matchEdit (a, s);
                    std::vector<double> conf;
                    if (! conf10.empty())
                    {
                        conf.resize (e0.sourceHz.size());
                        for (size_t k = 0; k < conf.size(); ++k)
                        {
                            const double x = (double) k * e0.hopSeconds / 0.01;
                            const size_t i0 = std::min (conf10.size() - 1, (size_t) x), i1 = std::min (conf10.size() - 1, i0 + 1);
                            conf[k] = conf10[i0] + (conf10[i1] - conf10[i0]) * (x - (double) i0);
                        }
                    }
                    mv::RebuildReport rep;
                    tt = std::make_shared<mv::TimbreTrack> (mv::buildTimbre (v->mono, e0, conf, *cf, {}, &rep));
                    j->rebuiltPlaces = (int) rep.places.size();
                    if (rep.rebuiltFrames == 0) tt = nullptr;
                }
                if (tt != nullptr) s.timbre = tt.get();
                j->timbre = tt;
                std::vector<mv::Signal> chans;
                if (mono) chans.push_back (v->mono);
                else
                    for (int ch = 0; ch < v->channels.getNumChannels(); ++ch)
                    {
                        mv::Signal x; x.sampleRate = v->rate;
                        x.samples.assign (v->channels.getReadPointer (ch), v->channels.getReadPointer (ch) + v->channels.getNumSamples());
                        chans.push_back (std::move (x));
                    }
                std::vector<mv::Signal> out;
                if (kind == 3) out = mv::renderMatchRegion (v->mono, chans, a, s, t0, t1, &j->from);
                else out = mv::renderMatchChannels (v->mono, chans, a, s);
                const int n = kind == 3 ? (out.empty() ? 0 : (int) out[0].samples.size()) : mono ? (int) v->mono.samples.size() : v->channels.getNumSamples();
                j->rendered.setSize ((int) out.size(), n);
                j->rendered.clear();
                for (int ch = 0; ch < (int) out.size(); ++ch)
                    for (int i = 0; i < std::min (n, (int) out[(size_t) ch].samples.size()); ++i) j->rendered.setSample (ch, i, out[(size_t) ch].samples[(size_t) i]);
                j->done = true;
            });
            startTimerHz (15);
            enableButtons();
            repaint();
        }

        void renderTake() { startRender (2); }

        // ------------------------------------------------------------------ playing
        void togglePlay()
        {
            if (playerOn) { playPos = transport.getCurrentPosition(); stopPlayer(); return; }
            const bool matched = srcBtn[1].getToggleState() && hasResult();
            if (! matched) { playOriginal (playPos); return; }
            if (previewStale || matchedPreview.getNumSamples() == 0) { playWhenReady = true; pendingFull = true; pumpWork(); startTimerHz (15); return; }
            play (matchedPreview, 1, playPos);
        }
        void playOriginal (double at)
        {
            AudioBuffer<float> b (1, (int) vocal->mono.samples.size());
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, vocal->mono.samples[(size_t) i]);
            play (b, 0, at);
        }
        void sourceChanged()
        {
            if (! playerOn) { repaint(); return; }
            const double at = transport.getCurrentPosition();
            if (srcBtn[0].getToggleState()) playOriginal (at);
            else if (previewStale || matchedPreview.getNumSamples() == 0) { stopPlayer(); playPos = at; playWhenReady = true; pendingFull = true; pumpWork(); }
            else play (matchedPreview, 1, at);
        }
        void play (const AudioBuffer<float>& b, int which, double at)
        {
            stopPlayer();
            if (b.getNumSamples() == 0) return;
            previewBuf.makeCopyOf (b);
            previewSrc = std::make_unique<MemoryAudioSource> (previewBuf, false);
            transport.setSource (previewSrc.get(), 0, nullptr, vocal->rate, 2);
            player.setSource (&transport);
            engine.getDeviceManager().deviceManager.addAudioCallback (&player);
            playerOn = true;
            playingWhich = which;
            transport.setPosition (std::clamp (at, 0.0, std::max (0.0, vocal->length - 0.01)));
            transport.start();
            startTimerHz (30);
        }
        void stopPlayer()
        {
            if (playerOn) { transport.stop(); engine.getDeviceManager().deviceManager.removeAudioCallback (&player); player.setSource (nullptr); playerOn = false; }
            transport.setSource (nullptr);
            previewSrc.reset();
            playingWhich = -1;
            playBtn.playing = false; playBtn.repaint();
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::spaceKey) { togglePlay(); return true; }
            return false;
        }

        // ------------------------------------------------------------------ the lane's geometry
        float xOf (double sec) const { return (float) laneR.getX() + (float) ((sec - viewStart) / viewLen()) * (float) laneR.getWidth(); }
        double secOf (float x) const { return viewStart + (x - (float) laneR.getX()) / std::max (1.0f, (float) laneR.getWidth()) * viewLen(); }
        void range (double& lo, double& hi) const
        {
            lo = 1e9; hi = -1e9;
            for (auto& n : an.notes) { lo = std::min ({ lo, n.userCents, n.targetCents }); hi = std::max ({ hi, n.userCents, n.targetCents }); }
            if (lo > hi) { lo = 5500; hi = 7500; }
            lo = std::floor (lo / 100.0) * 100.0 - 200; hi = std::ceil (hi / 100.0) * 100.0 + 200;
            if (hi - lo < 1400) { const double c = (lo + hi) / 2; lo = std::floor ((c - 700) / 100) * 100; hi = lo + 1400; }
        }
        float rowH (double lo, double hi) const { return (float) laneR.getHeight() / (float) ((hi - lo) / 100.0 + 1.0); }
        // the centre of the semitone row of `cents` (a note block fills its row)
        float yOf (double c, double lo, double hi) const { const float h = rowH (lo, hi); return (float) laneR.getY() + ((float) ((hi - c) / 100.0) + 0.5f) * h; }
        double centsOfY (float y, double lo, double hi) const { const float h = rowH (lo, hi); return hi - ((y - (float) laneR.getY()) / h - 0.5) * 100.0; }

        static String noteName (double cents)
        {
            static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int m = (int) std::lround (cents / 100.0);
            return String (names[((m % 12) + 12) % 12]) + String (m / 12 - 1);
        }

        // ------------------------------------------------------------------ drawing
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff1d1d1d));
            auto box = [&] (Rectangle<int> r) { g.setColour (Colour (0xff262626)); g.fillRoundedRectangle (r.toFloat(), 9.0f); };
            box (vocalR); box (refR);
            g.setColour (C::text3); g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("YOUR VOCAL", vocalR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.drawText ("REFERENCE", refR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.setColour (C::text); g.setFont (FontOptions (13.5f, Font::bold));
            auto vr = vocalR.reduced (12, 8); vr.removeFromTop (16);
            g.drawText (vocal->clipName, vr.removeFromLeft (vr.getWidth() / 2), Justification::left);
            g.setColour (C::text3); g.setFont (FontOptions (11.5f));
            g.drawText (vocal->trackName + String (CharPointer_UTF8 (" \xc2\xb7 ")) + timeText (vocal->editStart) + String (CharPointer_UTF8 (" \xe2\x80\x93 "))
                        + timeText (vocal->editStart + vocal->length), vr, Justification::left);
            {
                auto rr = refR.reduced (12, 8); rr.removeFromTop (16);
                String line = job != nullptr && job->kind == 0 ? "listening to both voices and lining them up" : hasResult()
                    ? "lined up automatically" + String (CharPointer_UTF8 (" \xc2\xb7 ")) + an.keyName()
                      + (neuralPitch ? String (CharPointer_UTF8 (" \xc2\xb7 AI pitch")) : String())
                      + (std::abs (std::remainder (an.tuningCents, 100.0)) >= 3 ? String (CharPointer_UTF8 (" \xc2\xb7 tuned ")) + String (std::remainder (an.tuningCents, 100.0) >= 0 ? "+" : "")
                                                                                  + String (roundToInt (std::remainder (an.tuningCents, 100.0))) + " c" : String())
                      + (an.octaveCents - an.keyShiftCents != 0 ? String (CharPointer_UTF8 (" \xc2\xb7 you sing ")) + String (std::abs ((an.octaveCents - an.keyShiftCents) / 1200.0), 0)
                                                                    + (an.octaveCents - an.keyShiftCents > 0 ? " octave higher" : " octave lower") : String())
                      + (an.keyShiftCents != 0 ? String (CharPointer_UTF8 (" \xc2\xb7 in another key: ")) + String (roundToInt (std::abs (an.keyShiftCents) / 100.0))
                                                   + (std::abs (an.keyShiftCents) > 150 ? " semitones " : " semitone ") + (an.keyShiftCents > 0 ? "higher" : "lower") : String())
                    : String();
                g.drawText (line, rr.withTrimmedRight (refBox.getWidth() + 10), Justification::left);
            }
            paintLaneFrame (g);
            paintTransport (g);
            paintLane (g);
            paintLegend (g);
            paintControls (g);
            paintFooter (g);
        }

        void paintLaneFrame (Graphics& g)
        {
            auto all = transportR.getUnion (laneR).getUnion (keysR).getUnion (rulerR).toFloat().expanded (1.0f);
            // the AI glow around it, a violet -> cyan line on top
            for (int i = 6; i > 0; --i)
            {
                g.setColour (C::violet.withAlpha (0.035f * (float) (7 - i)));
                g.drawRoundedRectangle (all.expanded ((float) i), 12.0f + (float) i, 2.0f);
            }
            g.setColour (C::lane); g.fillRoundedRectangle (all, 12.0f);
            g.setGradientFill (ColourGradient (C::violet, all.getX() + 20, 0, C::cyan, all.getRight() - 20, 0, false));
            g.fillRect (all.getX() + 14, all.getY(), all.getWidth() - 28, 2.0f);
            g.setColour (Colour (0xff15151f)); g.fillRect (transportR.withTrimmedTop (2));
            g.setColour (C::line); g.fillRect (transportR.getX(), transportR.getBottom() - 1, transportR.getWidth(), 1);
        }

        void paintTransport (Graphics& g)
        {
            auto r = transportR;
            const int cy = r.getCentreY();
            // the time
            const double t = playerOn ? transport.getCurrentPosition() : playPos;
            g.setColour (C::text); g.setFont (FontOptions (15.0f, Font::bold));
            const int tx = stopBtn.getRight() + 14;
            g.drawText (timeText (t, true), tx, cy - 10, 80, 20, Justification::left);
            g.setColour (C::text2); g.setFont (FontOptions (11.5f));
            g.drawText ("/ " + timeText (vocal->length, true), tx + 74, cy - 9, 80, 18, Justification::left);
            // the AI chip
            auto chip = Rectangle<float> ((float) srcBtn[1].getRight() + 10, (float) cy - 13, 210, 26);
            g.setGradientFill (ColourGradient (Colour (0xff46289f), chip.getX(), 0, Colour (0xff006ea8), chip.getRight(), 0, false));
            g.fillRoundedRectangle (chip, 13.0f);
            spark (g, chip.getX() + 15, chip.getCentreY(), 6.5f, Colours::white);
            g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
            g.drawText ("AI match", chip.withTrimmedLeft (28).toNearestInt(), Justification::centredLeft);
            g.setFont (FontOptions (12.0f));
            g.drawText (String (CharPointer_UTF8 ("pitch \xc2\xb7 timbre \xc2\xb7 feel")), chip.withTrimmedLeft (90).toNearestInt(), Justification::centredLeft);
            g.setColour (C::text2); g.setFont (FontOptions (12.0f));
            g.drawText ("Zoom", zoom.getX() - 44, cy - 9, 40, 18, Justification::right);
            g.drawText ("edits play at once", live.getRight() + 6, cy - 9, 120, 18, Justification::left);
            // a job's progress (the analysis, a render)
            if (job != nullptr)
            {
                const String w = job->kind == 0 ? "Listening" : job->kind == 3 ? "Updating" : job->kind == 4 ? "Live" : "Rendering";
                g.setColour (C::cyan); g.setFont (FontOptions (11.5f, Font::bold));
                g.drawText (w + String (CharPointer_UTF8 ("\xe2\x80\xa6")), (int) chip.getRight() + 12, cy - 9, 90, 18, Justification::left);
            }
        }

        void paintLane (Graphics& g)
        {
            double lo, hi; range (lo, hi);
            const float rh = rowH (lo, hi);
            // the piano keys and the rows
            {
                Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (keysR.getUnion (laneR).getUnion (rulerR));
                static const bool black[12] = { false, true, false, true, false, false, true, false, true, false, true, false };
                for (int c = (int) (hi / 100); c * 100 >= lo; --c)
                {
                    const int pc = ((c % 12) + 12) % 12;
                    const float y = yOf (c * 100.0, lo, hi) - rh * 0.5f;
                    g.setColour (black[pc] ? C::laneRowB : C::laneRowW);
                    g.fillRect ((float) laneR.getX(), y, (float) laneR.getWidth(), rh);
                    g.setColour (Colour (0xff1b1b26)); g.fillRect ((float) laneR.getX(), y, (float) laneR.getWidth(), 1.0f);
                    auto key = Rectangle<float> ((float) keysR.getX(), y + 1, (float) keysR.getWidth() - 2, rh - 1);
                    g.setColour (black[pc] ? Colour (0xff1c1c26) : Colour (0xffd2d2da)); g.fillRect (key);
                    if (rh >= 11.0f || pc == 0)
                    {
                        g.setColour (black[pc] ? C::text2 : Colour (0xff282832)); g.setFont (FontOptions (jmin (11.0f, rh * 0.7f)));
                        g.drawText (noteName (c * 100.0), key.reduced (6, 0).toNearestInt(), Justification::centredLeft);
                    }
                }
                g.setColour (Colour (0xff323244)); g.fillRect (keysR.getRight() - 1, keysR.getY(), 1, keysR.getHeight());
                // the time grid (seconds) and the ruler
                g.setColour (Colour (0xff15151f)); g.fillRect (rulerR);
                const double step = viewLen() > 120 ? 30 : viewLen() > 40 ? 10 : viewLen() > 12 ? 2 : viewLen() > 4 ? 1 : 0.25;
                for (double s = std::ceil (viewStart / step) * step; s <= viewStart + viewLen(); s += step)
                {
                    const float x = xOf (s);
                    g.setColour (Colour (0xff1c1c29)); g.fillRect (x, (float) laneR.getY(), 1.0f, (float) laneR.getHeight());
                    g.setColour (C::text3); g.setFont (FontOptions (10.0f));
                    g.drawText (timeText (vocal->editStart + s, step < 1), (int) x + 4, rulerR.getY(), 60, rulerR.getHeight(), Justification::centredLeft);
                }
            }
            Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (laneR);
            if (job != nullptr && job->kind == 0)
            {
                g.setColour (C::text2); g.setFont (FontOptions (13.0f));
                g.drawText ("Listening " + String (roundToInt (job->progress.load() * 100)) + " %", laneR, Justification::centred);
                auto bar = laneR.withSizeKeepingCentre (260, 4).translated (0, 20).toFloat();
                g.setColour (Colour (0xff2a2a38)); g.fillRoundedRectangle (bar, 2.0f);
                g.setGradientFill (ColourGradient (C::violet, bar.getX(), 0, C::cyan, bar.getRight(), 0, false));
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) job->progress.load()), 2.0f);
                return;
            }
            if (! hasResult())
            {
                g.setColour (C::text3); g.setFont (FontOptions (13.0f));
                g.drawText (message.isNotEmpty() ? message : String ("Pick the reference vocal above"), laneR, Justification::centred);
                return;
            }
            paintOrnaments (g, lo, hi);
            paintReference (g, lo, hi);
            paintNotes (g, lo, hi);
            paintTiming (g, lo, hi);
            // the playhead
            const float px = xOf (playerOn ? transport.getCurrentPosition() : playPos);
            g.setColour (Colours::white.withAlpha (0.85f)); g.fillRect (px - 0.5f, (float) laneR.getY(), 1.5f, (float) laneR.getHeight());
            Path tri; tri.addTriangle (px - 6, (float) laneR.getY(), px + 6, (float) laneR.getY(), px, (float) laneR.getY() + 9); g.fillPath (tri);
        }

        void paintReference (Graphics& g, double lo, double hi)
        {
            const double hop = an.user.hopSeconds;
            Path ref; bool pen = false;
            const size_t k0 = (size_t) std::max (0.0, viewStart / hop), k1 = std::min (an.user.frames.size(), (size_t) ((viewStart + viewLen()) / hop) + 2);
            for (size_t k = k0; k < k1; k += 2)
            {
                const long rk = std::lround (an.refFrameOfUser.empty() ? (double) k : an.refFrameOfUser[k]);
                const bool v = rk >= 0 && rk < (long) an.ref.frames.size() && an.ref.frames[(size_t) rk].voiced;
                if (! v) { pen = false; continue; }
                const float x = xOf ((double) k * hop), y = yOf (an.ref.frames[(size_t) rk].cents + an.octaveCents, lo, hi);
                if (! pen) ref.startNewSubPath (x, y); else ref.lineTo (x, y);
                pen = true;
            }
            Path dashed; const float d[] = { 6.0f, 6.0f };
            PathStrokeType (2.5f).createDashedStroke (dashed, ref, d, 2);
            g.setColour (Colour (0xff50505f)); g.fillPath (dashed);
        }

        // the note blocks on their rows, the pitch line over them, the AI marks
        void paintNotes (Graphics& g, double lo, double hi)
        {
            const float rh = rowH (lo, hi);
            const double hop = an.user.hopSeconds;
            auto rebuiltShare = [&] (const mv::MatchNote& n)
            {
                if (timbre == nullptr || ! rebuild.getToggleState()) return 0.0;
                double s = 0; int c = 0;
                for (int k = n.note.firstFrame; k <= n.note.lastFrame && k < (int) timbre->mix.size(); ++k) { s += timbre->mix[(size_t) k]; ++c; }
                return c > 0 ? s / c : 0.0;
            };
            for (int i = 0; i < (int) an.notes.size(); ++i)
            {
                const auto& n = an.notes[(size_t) i];
                if (n.note.end < viewStart || n.note.start > viewStart + viewLen()) continue;
                const double target = i == dragNote ? dragCents : n.targetCents;
                const auto col = decisionColour (n.decision);
                const float x0 = xOf (n.note.start), x1 = std::max (x0 + 3.0f, xOf (n.note.end));
                auto blk = Rectangle<float>::leftTopRightBottom (x0, yOf (target, lo, hi) - rh * 0.5f + 2, x1, yOf (target, lo, hi) + rh * 0.5f - 2);
                // the note where it was sung (moved: a faint frame and a stem to it)
                if (std::abs (target - n.userCents) >= 50.0)
                {
                    auto ghost = blk.withY (yOf (n.userCents, lo, hi) - rh * 0.5f + 3).withHeight (rh - 6);
                    g.setColour (Colours::white.withAlpha (0.28f)); g.drawRoundedRectangle (ghost, 6.0f, 1.2f);
                    if (i == dragNote || ! std::isnan (n.manualCents))
                        g.fillRect (blk.getCentreX() - 0.5f, std::min (ghost.getCentreY(), blk.getCentreY()), 1.0f, std::abs (ghost.getCentreY() - blk.getCentreY()));
                }
                const double rb = rebuiltShare (n);
                if (rb > 0.5)
                {
                    for (int k = 4; k > 0; --k) { g.setColour (C::cyan.withAlpha (0.07f * (float) (5 - k))); g.fillRoundedRectangle (blk.expanded ((float) k * 2), 8.0f + (float) k); }
                }
                g.setColour (col.withAlpha (i == dragNote ? 1.0f : 0.82f));
                g.fillRoundedRectangle (blk, jmin (8.0f, blk.getHeight() * 0.45f));
                if (rb > 0.5) { g.setColour (C::cyan); g.drawRoundedRectangle (blk, jmin (8.0f, blk.getHeight() * 0.45f), 1.5f); spark (g, blk.getRight() - 1, blk.getY() + 1, 5.0f, C::cyan); }
                if (! std::isnan (n.manualCents) || i == dragNote) { g.setColour (Colours::white); g.drawRoundedRectangle (blk, jmin (8.0f, blk.getHeight() * 0.45f), 1.6f); }
                // the handle
                if (blk.getWidth() > 12)
                {
                    g.setColour (Colour (0xff1e1e28)); g.fillEllipse (blk.getCentreX() - 4, blk.getY() - 4, 8, 8);
                    g.setColour (Colours::white); g.drawEllipse (blk.getCentreX() - 4, blk.getY() - 4, 8, 8, 1.4f);
                }
                if (n.decision == mv::MatchDecision::kept && blk.getWidth() > 40 && i != dragNote)
                {
                    g.setColour (col.brighter (0.5f)); g.setFont (FontOptions (10.0f, Font::bold));
                    g.drawText (n.userChoice ? "kept (you)" : "own note, kept", (int) blk.getX(), (int) blk.getY() - 18, 120, 12, Justification::left);
                }
                if (i == dragNote)
                {
                    const int semis = (int) std::lround ((dragCents - n.userCents) / 100.0);
                    const double cents = dragCents - n.userCents;
                    String t = noteName (dragCents) + String (CharPointer_UTF8 ("  \xc2\xb7  "))
                             + (std::abs (cents - semis * 100.0) < 1.0 ? (semis >= 0 ? "+" : "") + String (semis) + (std::abs (semis) == 1 ? " semitone" : " semitones")
                                                                     : (cents >= 0 ? "+" : "") + String (roundToInt (cents)) + " c")
                             + " (by hand)";
                    const int w = GlyphArrangement::getStringWidthInt (FontOptions (12.0f), t) + 24;
                    auto tip = Rectangle<float> (blk.getX(), blk.getY() - 32, (float) w, 24);
                    g.setColour (Colour (0xf0242430)); g.fillRoundedRectangle (tip, 7.0f);
                    g.setColour (C::violet); g.drawRoundedRectangle (tip, 7.0f, 1.4f);
                    g.setColour (Colours::white); g.setFont (FontOptions (12.0f));
                    g.drawText (t, tip.toNearestInt(), Justification::centred);
                }
            }
            // one pitch line: what the render sings (the vocal's curve plus the edit's shift)
            Path line; bool pen = false;
            const size_t k0 = (size_t) std::max (0.0, viewStart / hop), k1 = std::min (an.user.frames.size(), (size_t) ((viewStart + viewLen()) / hop) + 2);
            std::vector<double> dragShift;
            for (size_t k = k0; k < k1; ++k)
            {
                const auto& fr = an.user.frames[k];
                if (! fr.voiced) { pen = false; continue; }
                double c = fr.cents + (k < editCache.shiftCents.size() ? editCache.shiftCents[k] : 0.0);
                if (dragNote >= 0)
                {
                    const auto& n = an.notes[(size_t) dragNote];
                    if ((int) k >= n.note.firstFrame && (int) k <= n.note.lastFrame) c += dragCents - n.targetCents;
                }
                const float x = xOf ((double) k * hop), y = yOf (c, lo, hi);
                if (! pen) line.startNewSubPath (x, y); else line.lineTo (x, y);
                pen = true;
            }
            g.setColour (Colours::white.withAlpha (0.92f));
            g.strokePath (line, PathStrokeType (1.8f, PathStrokeType::curved, PathStrokeType::rounded));
            // the AI ribbon: where the voice was rebuilt from its own timbre
            if (timbre != nullptr && rebuild.getToggleState())
            {
                const float yb = (float) laneR.getBottom() - 7;
                bool any = false;
                for (size_t k = k0; k < k1 && k < timbre->mix.size();)
                {
                    if (timbre->mix[k] <= 0.5f) { ++k; continue; }
                    size_t e = k; while (e < k1 && e < timbre->mix.size() && timbre->mix[e] > 0.5f) ++e;
                    const float xa = xOf ((double) k * hop), xb = xOf ((double) e * hop);
                    g.setGradientFill (ColourGradient (C::violet, xa, 0, C::cyan, xb, 0, false));
                    g.fillRoundedRectangle (xa, yb, std::max (2.0f, xb - xa), 4.0f, 2.0f);
                    any = true; k = e;
                }
                if (any) { g.setColour (C::cyan); g.setFont (FontOptions (10.5f)); g.drawText ("AI rebuilt from your own voice", laneR.getX() + 10, (int) yb - 18, 220, 14, Justification::left); }
            }
        }

        void paintOrnaments (Graphics& g, double lo, double hi)
        {
            if (settings.nola <= 0.0) return;
            for (auto [s0, e0] : an.ornamentSpans)
            {
                g.setColour (Colour (0xff00b8d4).withAlpha (0.06f));
                g.fillRect (Rectangle<float>::leftTopRightBottom (xOf (s0 * an.user.hopSeconds), (float) laneR.getY() + 1, xOf (e0 * an.user.hopSeconds), (float) laneR.getBottom() - 1));
                (void) lo; (void) hi;
            }
        }

        void paintTiming (Graphics& g, double lo, double hi)
        {
            for (auto& a : anchors)
            {
                if (std::abs (a.to - a.from) < 0.003 || a.note < 0 || a.note >= (int) an.notes.size()) continue;
                const auto& n = an.notes[(size_t) a.note];
                const float y = yOf (n.targetCents, lo, hi) + rowH (lo, hi) * 0.5f + 5.0f, x0 = xOf (a.from), x1 = xOf (a.to);
                g.setColour (Colours::white.withAlpha (0.8f));
                g.drawArrow ({ x0, y, x1, y }, 1.3f, 5.0f, 4.0f);
            }
        }

        void paintLegend (Graphics& g)
        {
            auto lg = legendR;
            g.setFont (FontOptions (11.5f));
            auto key = [&] (Colour c, const String& t, bool ai = false)
            {
                auto r = lg.removeFromLeft (GlyphArrangement::getStringWidthInt (FontOptions (11.5f), t) + 40);
                auto sw = r.removeFromLeft (22).withSizeKeepingCentre (22, 9).toFloat();
                if (ai) { g.setGradientFill (ColourGradient (C::violet, sw.getX(), 0, C::cyan, sw.getRight(), 0, false)); g.fillRoundedRectangle (sw, 3.0f); spark (g, sw.getCentreX(), sw.getCentreY(), 4.0f, Colours::white); }
                else { g.setColour (c); g.fillRoundedRectangle (sw, 3.0f); }
                r.removeFromLeft (6);
                g.setColour (C::text2); g.drawText (t, r, Justification::left);
            };
            key (Colour (0xff50505f), "reference");
            key (decisionColour (mv::MatchDecision::tuned), "tuned toward the reference");
            key (decisionColour (mv::MatchDecision::kept), "your own note: kept");
            key (decisionColour (mv::MatchDecision::harmony), "harmony line");
            key (decisionColour (mv::MatchDecision::inTune), "already in tune");
            key ({}, "AI rebuilt (your timbre)", true);
            g.setColour (C::text3); g.setFont (FontOptions (10.5f));
            g.drawText (String (CharPointer_UTF8 ("Drag: by semitone (Alt: free) \xc2\xb7 double-click: back \xc2\xb7 click: tuned / kept \xc2\xb7 Space: play")), lg, Justification::right);
        }

        void paintControls (Graphics& g)
        {
            auto pr = ctrlR.toFloat();
            g.setColour (C::panel); g.fillRoundedRectangle (pr, 12.0f);
            g.setColour (C::line); g.drawRoundedRectangle (pr, 12.0f, 1.0f);
            g.setGradientFill (ColourGradient (C::violet, pr.getX() + 14, 0, C::cyan, pr.getRight() - 14, 0, false));
            g.fillRect (pr.getX() + 14, pr.getY(), pr.getWidth() - 28, 2.0f);
            auto head = [&] (Rectangle<int> s, const String& t, bool ai)
            {
                g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
                String spaced; for (int i = 0; i < t.length(); ++i) spaced << t[i] << (i + 1 < t.length() ? " " : "");
                const int w = GlyphArrangement::getStringWidthInt (FontOptions (10.5f, Font::bold), spaced);
                g.drawText (spaced, s.getX() + 16, s.getY() + 12, w + 4, 14, Justification::left);
                if (ai) aiTag (g, Rectangle<float> ((float) s.getX() + 24 + (float) w, (float) s.getY() + 11, 22, 15));
            };
            head (secPitch, "PITCH", true); head (secFeel, "FEEL", false); head (secVoice, "VOICE", true);
            g.setColour (C::line);
            g.fillRect (secFeel.getX(), secFeel.getY() + 16, 1, secFeel.getHeight() - 32);
            g.fillRect (secVoice.getX(), secVoice.getY() + 16, 1, secVoice.getHeight() - 32);
            // the knobs' values and names
            auto knobText = [&] (Slider& s, const String& value, const String& name, const String& sub)
            {
                auto b = s.getBounds();
                g.setColour (C::text); g.setFont (FontOptions (13.0f, Font::bold));
                g.drawText (value, b.withSizeKeepingCentre (b.getWidth(), 18), Justification::centred);
                g.setColour (Colour (0xffd2d2dc)); g.setFont (FontOptions (12.0f));
                g.drawText (name, b.getX() - 20, b.getBottom() + 2, b.getWidth() + 40, 15, Justification::centred);
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (sub, b.getX() - 30, b.getBottom() + 17, b.getWidth() + 60, 13, Justification::centred);
            };
            knobText (howFar, String (roundToInt (howFar.getValue() * 100)) + " %", "How far", "onto the note");
            knobText (steady, String (roundToInt (steady.getValue() * 100)) + " %", "Steady", "drift out");
            knobText (nola, String (roundToInt (nola.getValue() * 100)) + " %", "Nola", hasResult() ? String ((int) an.ornamentSpans.size()) + " places" : String ("ornaments"));
            knobText (feel, String (roundToInt (feel.getValue() * 100)) + " %", "Feel", "vibrato " + String (roundToInt (43.0 * feel.getValue())) + " %");
            g.setColour (Colour (0xffd2d2dc)); g.setFont (FontOptions (12.0f));
            g.drawText ("Timing", timingBtn[0].getX(), timingBtn[0].getY() - 19, 120, 16, Justification::left);
            g.drawText ("Your own way", wayBtn[0].getX(), wayBtn[0].getY() - 19, 120, 16, Justification::left);
            auto sub = [&] (Component& c, const String& t)
            {
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (t, c.getX() + 46, c.getBottom() - 2, 180, 13, Justification::left);
            };
            sub (onScale, "onto its notes"); sub (harmonies, "+ harmony to the key"); sub (formants, "own colour");
            if (refKey.isVisible()) sub (refKey, String (roundToInt (std::abs (an.keyShiftCents) / 100.0)) + " semitone(s)");
            // the Rebuild card
            auto rc = rebuildCard.toFloat();
            g.setGradientFill (ColourGradient (Colour (0xff281860), rc.getX(), rc.getY(), Colour (0xff004060), rc.getRight(), rc.getBottom(), false));
            g.fillRoundedRectangle (rc, 12.0f);
            g.setColour (C::cyan.withAlpha (rebuild.getToggleState() ? 0.6f : 0.2f)); g.drawRoundedRectangle (rc, 12.0f, 1.4f);
            spark (g, rc.getX() + 20, rc.getY() + 22, 8.0f, Colours::white);
            g.setColour (Colours::white); g.setFont (FontOptions (15.0f, Font::bold));
            g.drawText ("Rebuild", (int) rc.getX() + 34, (int) rc.getY() + 12, 100, 20, Justification::left);
            g.setColour (Colour (0xffc8d2e6)); g.setFont (FontOptions (11.0f));
            g.drawFittedText (NeuralModels::haveContentVec() ? "Badly sung places take your own timbre from where you sing that sound well"
                                                             : "Needs the ContentVec model (contentvec_l9.onnx in AI models)",
                              rc.reduced (14, 0).toNearestInt().withTrimmedTop (38).withHeight (30), Justification::topLeft, 2);
            // its places along the clip
            auto strip = Rectangle<float> (rc.getX() + 96, rc.getBottom() - 20, rc.getWidth() - 112, 6);
            g.setColour (Colour (0xff141420)); g.fillRoundedRectangle (strip, 3.0f);
            int places = 0;
            if (timbre != nullptr && rebuild.getToggleState() && vocal->length > 0)
                for (size_t k = 0; k < timbre->mix.size();)
                {
                    if (timbre->mix[k] <= 0.5f) { ++k; continue; }
                    size_t e = k; while (e < timbre->mix.size() && timbre->mix[e] > 0.5f) ++e;
                    const double a = (double) k * an.user.hopSeconds, b = (double) e * an.user.hopSeconds;
                    if (b - a >= 0.15) ++places;
                    g.setColour (C::cyan);
                    g.fillRoundedRectangle (strip.getX() + strip.getWidth() * (float) (a / vocal->length), strip.getY() - 2,
                                            std::max (2.0f, strip.getWidth() * (float) ((b - a) / vocal->length)), 10.0f, 3.0f);
                    k = e;
                }
            g.setColour (C::cyan); g.setFont (FontOptions (12.5f, Font::bold));
            g.drawText (rebuiltPlaces >= 0 && rebuild.getToggleState() ? String (rebuiltPlaces) + (rebuiltPlaces == 1 ? " place" : " places") : String (CharPointer_UTF8 ("\xe2\x80\x94")),
                        (int) rc.getX() + 14, (int) strip.getY() - 7, 80, 18, Justification::left);
            (void) places;
        }

        void paintFooter (Graphics& g)
        {
            g.setColour (C::line); g.fillRect (footR.getX(), footR.getY(), footR.getWidth(), 1);
            auto f = footR.reduced (18, 0).withTrimmedRight (renderBtn.getWidth() + 24);
            String t = stats;
            if (job != nullptr && (job->kind == 2)) t = String (CharPointer_UTF8 ("Rendering the take\xe2\x80\xa6"));
            else if (message.isNotEmpty() && hasResult()) t = message;
            if (hasResult())
            {
                spark (g, (float) f.getX() + 6, (float) f.getCentreY(), 7.0f, C::cyan);
                g.setColour (C::text); g.setFont (FontOptions (13.0f, Font::bold));
                const String h = "AI listened to both voices:";
                const int hw = GlyphArrangement::getStringWidthInt (FontOptions (13.0f, Font::bold), h);
                g.drawText (h, f.getX() + 18, f.getY(), hw + 4, f.getHeight(), Justification::centredLeft);
                g.setColour (C::text2); g.setFont (FontOptions (12.0f));
                g.drawFittedText (t, f.withTrimmedLeft (hw + 28), Justification::centredLeft, 2);
            }
            else { g.setColour (C::text2); g.setFont (FontOptions (12.0f)); g.drawFittedText (t, f, Justification::centredLeft, 2); }
        }

        static String timeText (double s, bool fine = false)
        {
            const int m = (int) (s / 60.0);
            if (fine) return String (m) + ":" + String (s - m * 60, 2).paddedLeft ('0', 5);
            return String (m) + ":" + String ((int) s - m * 60).paddedLeft ('0', 2);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (18, 16);
            footR = getLocalBounds().removeFromBottom (58);
            r.removeFromBottom (58);
            auto top = r.removeFromTop (58);
            vocalR = top.removeFromLeft ((top.getWidth() - 12) / 2);
            top.removeFromLeft (12);
            refR = top;
            refBox.setBounds (refR.reduced (12, 0).removeFromRight (220).withSizeKeepingCentre (220, 26));
            r.removeFromTop (12);
            ctrlR = r.removeFromBottom (166);
            r.removeFromBottom (4);
            legendR = r.removeFromBottom (28);
            transportR = r.removeFromTop (46);
            rulerR = r.removeFromTop (18);
            keysR = r.removeFromLeft (52); rulerR.removeFromLeft (52);
            laneR = r;
            // the transport
            {
                auto t = transportR.reduced (10, 5);
                playBtn.setBounds (t.removeFromLeft (38).withSizeKeepingCentre (38, 38)); t.removeFromLeft (8);
                stopBtn.setBounds (t.removeFromLeft (30).withSizeKeepingCentre (30, 30)); t.removeFromLeft (170);
                srcBtn[0].setBounds (t.removeFromLeft (78).withSizeKeepingCentre (78, 28)); t.removeFromLeft (4);
                srcBtn[1].setBounds (t.removeFromLeft (82).withSizeKeepingCentre (82, 28));
                auto right = transportR.reduced (14, 5);
                right.removeFromRight (120);
                live.setBounds (right.removeFromRight (150).withSizeKeepingCentre (150, 26));
                right.removeFromRight (30);
                zoom.setBounds (right.removeFromRight (110).withSizeKeepingCentre (110, 20));
            }
            // the controls panel: PITCH · AI (36 %), FEEL (28 %), VOICE · AI (36 %)
            {
                auto c = ctrlR;
                secPitch = c.removeFromLeft ((int) (c.getWidth() * 0.36));
                secFeel = c.removeFromLeft ((int) (ctrlR.getWidth() * 0.28));
                secVoice = c;
                const int ks = 70;
                auto kp = secPitch.reduced (16, 0).withTrimmedTop (38).withHeight (ks);
                const int kw = (kp.getWidth() - 190) / 3;
                for (auto* s : { &howFar, &steady, &nola }) { s->setBounds (kp.removeFromLeft (kw).withSizeKeepingCentre (ks, ks)); }
                auto tg = kp.reduced (4, 0);
                onScale.setBounds (tg.removeFromTop (30).withTrimmedTop (4)); tg.removeFromTop (12);
                harmonies.setBounds (tg.removeFromTop (30).withTrimmedTop (4));
                auto kf = secFeel.reduced (16, 0).withTrimmedTop (38);
                feel.setBounds (kf.removeFromLeft (100).withHeight (ks).withSizeKeepingCentre (ks, ks));
                auto pf = kf.reduced (8, 0);
                pf.removeFromTop (14);
                auto row1 = pf.removeFromTop (28); pf.removeFromTop (30);
                auto row2 = pf.removeFromTop (28);
                const int pw1 = std::min (66, row1.getWidth() / 3 - 4);
                for (auto& b : timingBtn) { b.setBounds (row1.removeFromLeft (pw1)); row1.removeFromLeft (5); }
                const int pw2 = std::min (78, row2.getWidth() / 3 - 4);
                for (auto& b : wayBtn) { b.setBounds (row2.removeFromLeft (pw2)); row2.removeFromLeft (5); }
                auto v = secVoice.reduced (16, 0).withTrimmedTop (34).withTrimmedBottom (14);
                rebuildCard = v.removeFromLeft ((int) (v.getWidth() * 0.6));
                rebuild.setBounds (rebuildCard.getRight() - 56, rebuildCard.getY() + 10, 46, 24);
                v.removeFromLeft (16);
                formants.setBounds (v.removeFromTop (30).withTrimmedTop (4)); v.removeFromTop (14);
                refKey.setBounds (v.removeFromTop (30).withTrimmedTop (4));
            }
            auto f = footR.reduced (18, 11);
            renderBtn.setBounds (f.removeFromRight (230));
        }

        // ------------------------------------------------------------------ the mouse: drag a note, click, seek
        int noteAt (Point<float> p, double lo, double hi) const
        {
            const float rh = rowH (lo, hi);
            for (int i = 0; i < (int) an.notes.size(); ++i)
            {
                const auto& n = an.notes[(size_t) i];
                const float x0 = xOf (n.note.start), x1 = std::max (x0 + 3.0f, xOf (n.note.end)), y = yOf (n.targetCents, lo, hi);
                if (p.x >= x0 - 2 && p.x <= x1 + 2 && std::abs (p.y - y) <= rh * 0.5f + 3) return i;
            }
            return -1;
        }
        void mouseDown (const MouseEvent& e) override
        {
            grabKeyboardFocus();
            if ((rulerR.contains (e.getPosition()) || laneR.contains (e.getPosition())) && hasResult())
            {
                double lo, hi; range (lo, hi);
                const int i = laneR.contains (e.getPosition()) ? noteAt (e.position, lo, hi) : -1;
                if (i >= 0 && job == nullptr || (i >= 0 && job != nullptr && job->kind != 0))
                {
                    dragNote = i; dragY0 = e.position.y; dragCents0 = dragCents = an.notes[(size_t) i].targetCents; dragMoved = false;
                    return;
                }
                // elsewhere: Play starts here
                playPos = std::clamp (secOf (e.position.x), 0.0, vocal->length);
                if (playerOn) transport.setPosition (playPos);
                repaint();
            }
        }
        void mouseDrag (const MouseEvent& e) override
        {
            if (dragNote < 0) return;
            double lo, hi; range (lo, hi);
            const double dc = (dragY0 - e.position.y) / rowH (lo, hi) * 100.0;
            if (std::abs (e.position.y - dragY0) > 3) dragMoved = true;
            if (! dragMoved) return;
            const auto& n = an.notes[(size_t) dragNote];
            dragCents = e.mods.isAltDown() ? dragCents0 + dc
                                           : std::round ((dragCents0 + dc - n.userCents) / 100.0) * 100.0 + n.userCents;
            // on a semitone of the song's tuning rather than of the sung note, when that note was tuned
            if (! e.mods.isAltDown() && n.decision != mv::MatchDecision::kept)
            {
                const double tune = std::remainder (an.tuningCents, 100.0);
                dragCents = std::round ((dragCents0 + dc - tune) / 100.0) * 100.0 + tune;
            }
            repaint();
        }
        void mouseUp (const MouseEvent&) override
        {
            if (dragNote < 0) return;
            const int i = dragNote; dragNote = -1;
            if (dragMoved) { if (std::abs (dragCents - an.notes[(size_t) i].targetCents) > 0.5) dragNoteTo (i, dragCents); }
            else toggleNote (i);
            repaint();
        }
        void mouseDoubleClick (const MouseEvent& e) override
        {
            if (! laneR.contains (e.getPosition()) || ! hasResult()) return;
            double lo, hi; range (lo, hi);
            const int i = noteAt (e.position, lo, hi);
            if (i < 0) return;
            dragNote = -1;
            mv::clearMatchNoteTarget (an, i, settings);
            updateStats(); editChanged (i); repaint();
        }
        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            if (! laneR.contains (e.getPosition())) return;
            if (e.mods.isCommandDown() || e.mods.isCtrlDown())
            {
                zoom.setValue (std::clamp (zoom.getValue() * (w.deltaY > 0 ? 1.15 : 1.0 / 1.15), 1.0, 24.0));
                return;
            }
            viewStart -= (w.deltaX != 0 ? w.deltaX : w.deltaY) * viewLen() * 0.25;
            clampView(); repaint();
        }
    };
}
