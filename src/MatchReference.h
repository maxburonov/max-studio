#pragma once
// Match to Reference (user 2026-11-09 14:46 / 14:57): a vocal clip tuned toward a reference vocal - smart, not 1:1:
// a note sung as the reference's note but out of tune moves toward it; a note sung another way on purpose (another
// note held, a run, a harmony line, another octave) stays. Only the note centres move, so the vibrato, the slides and
// the breaths stay the singer's own. One render command, no pitch editor (CLAUDE.md): the notes can only be switched
// between "tuned" and "kept". The engine is maxdsp/vocal (VocalMatch.h); design: design/match_reference.png.
#include "maxdsp/vocal/VocalMatch.h"
#include "maxdsp/vocal/Rebuild.h"
#include "maxdsp/vocal/PYin.h"
#include "maxdsp/vocal/Synth.h"       // the self-test (synthetic singers)
#include <atomic>
#include <thread>

namespace MatchRef
{
    namespace mv = maxdsp::vocal;

    inline Colour decisionColour (mv::MatchDecision d)
    {
        switch (d)
        {
            case mv::MatchDecision::tuned:   return Colour (0xff1f6bff);
            case mv::MatchDecision::kept:    return Colour (0xffe0249f);
            case mv::MatchDecision::harmony: return Colour (0xff8b3dff);
            case mv::MatchDecision::inTune:  return Colour (0xff00c853);
            default:                         return Colour (0xff6b6f7a);
        }
    }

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

    class Panel : public Component, private Timer
    {
    public:
        // readTrack: a track's sound over a timeline range at a rate (mono); render: the result goes to the clip
        std::function<std::optional<AudioBuffer<float>> (te::Track&, te::TimeRange, double)> readTrack;
        std::function<void (const AudioBuffer<float>&)> onRender;

        Panel (te::Engine& e, std::shared_ptr<Vocal> v, std::vector<ReferenceChoice> choices, int preselect)
            : engine (e), vocal (std::move (v)), refs (std::move (choices))
        {
            addAndMakeVisible (refBox);
            for (int i = 0; i < (int) refs.size(); ++i) refBox.addItem (refs[(size_t) i].name, i + 1);
            refBox.addSeparator();
            refBox.addItem (String (CharPointer_UTF8 ("Choose a file\xe2\x80\xa6")), 1000);
            refBox.setTextWhenNothingSelected ("Pick the reference vocal");
            refBox.onChange = [this] { referenceChosen(); };

            auto slider = [this] (Slider& s, double v)
            {
                s.setSliderStyle (Slider::LinearHorizontal);
                s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
                s.setRange (0.0, 1.0, 0.01);
                s.setValue (v, dontSendNotification);
                s.setColour (Slider::trackColourId, P().accent);
                s.onValueChange = [this] { settingsChanged(); };
                addAndMakeVisible (s);
            };
            slider (howFar, settings.amount);
            slider (ownWay, settings.ownWay);
            slider (steady, settings.steady);
            slider (nola, settings.nola);
            slider (feel, settings.expression);
            harmonies.setButtonText ("Put them in tune");
            harmonies.setToggleState (settings.tuneHarmonies, dontSendNotification);
            harmonies.onClick = [this] { settingsChanged(); };
            formants.setButtonText ("Keep the formants");
            formants.setToggleState (settings.keepFormants, dontSendNotification);
            formants.onClick = [this] { settingsChanged(); };
            // the vocal sung in another key than the reference: it keeps its own (the beat it was sung to) unless asked
            onScale.setButtonText ("Onto the song's scale");
            onScale.setToggleState (settings.onScale, dontSendNotification);
            onScale.onClick = [this] { settingsChanged(); };
            addAndMakeVisible (onScale);
            // Max Rebuild (2026-11-10): the badly sung places from the singer's own voice (needs ContentVec)
            rebuild.setButtonText ("Rebuild");
            rebuild.setToggleState (NeuralModels::haveContentVec(), dontSendNotification);
            rebuild.setEnabled (NeuralModels::haveContentVec());
            rebuild.onClick = [this] { previewStale = true; repaint(); };
            addAndMakeVisible (rebuild);
            refKey.setButtonText ("Move to the reference's key");
            refKey.setToggleState (settings.toReferenceKey, dontSendNotification);
            refKey.onClick = [this] { settingsChanged(); };
            for (auto* b : { &harmonies, &formants, &refKey }) addAndMakeVisible (*b);
            const char* tn[3] = { "Off", "Gentle", "Tight" };
            for (int i = 0; i < 3; ++i)
            {
                auto& b = timingBtn[(size_t) i];
                b.setButtonText (tn[i]);
                b.setClickingTogglesState (true);
                b.setRadioGroupId (7731);
                b.setColour (TextButton::buttonOnColourId, P().accent);
                b.setConnectedEdges ((i > 0 ? Button::ConnectedOnLeft : 0) | (i < 2 ? Button::ConnectedOnRight : 0));
                b.setToggleState (i == settings.timing, dontSendNotification);
                b.onClick = [this, i] { if (timingBtn[(size_t) i].getToggleState()) settingsChanged(); };
                addAndMakeVisible (b);
            }

            for (auto* b : { &listenOrig, &listenMatched, &renderBtn }) addAndMakeVisible (*b);
            listenOrig.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xb6 Listen: Original")));
            listenMatched.setButtonText (String (CharPointer_UTF8 ("\xe2\x96\xb6 Matched")));
            renderBtn.setButtonText ("Render as a new take");
            renderBtn.setColour (TextButton::buttonColourId, P().accent);
            listenOrig.onClick = [this] { listen (false); };
            listenMatched.onClick = [this] { listen (true); };
            renderBtn.onClick = [this] { renderTake(); };
            setSize (1360, 700);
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
        }

        // tests
        bool analysing() const { return job != nullptr && ! job->done; }
        bool hasResult() const { return ! an.notes.empty(); }
        const mv::MatchAnalysis& analysis() const { return an; }
        mv::MatchSettings& currentSettings() { return settings; }
        String statsText() const { return stats; }
        void chooseReference (int i) { refBox.setSelectedId (i + 1, sendNotificationSync); }
        void toggleNote (int i) { mv::toggleMatchNote (an, i, settings); updateStats(); repaint(); }
        void pressRender() { renderTake(); }
        void setTiming (int i) { timingBtn[(size_t) std::clamp (i, 0, 2)].setToggleState (true, sendNotificationSync); }
        void waitForWork() { if (worker.joinable()) worker.join(); timerCallback(); }

    private:
        struct Job
        {
            std::atomic<double> progress { 0.0 };
            std::atomic<bool> cancel { false }, done { false };
            mv::MatchAnalysis result;
            AudioBuffer<float> rendered;
            String error;
            int kind = 0;               // 0 = analysis, 1 = the preview render, 2 = the take render
            bool neural = false;        // the reference's pitch came from the neural model
            std::shared_ptr<mv::ContentFeatures> content;     // the vocal's content features (Rebuild)
            std::vector<double> vocalConf;                     // RMVPE's confidence on the vocal, per 10 ms
            int rebuiltPlaces = -1;                            // (a render with Rebuild)
        };

        te::Engine& engine;
        std::shared_ptr<Vocal> vocal;
        std::vector<ReferenceChoice> refs;
        mv::MatchAnalysis an;
        mv::MatchSettings settings;
        std::shared_ptr<Job> job;
        std::vector<mv::TimingAnchor> anchors;
        std::thread worker;
        String stats, message;
        ComboBox refBox;
        Slider howFar, ownWay, steady, nola, feel;
        ToggleButton harmonies, formants, refKey, onScale, rebuild;
        std::shared_ptr<mv::ContentFeatures> content;
        std::vector<double> vocalConf;
        int rebuiltPlaces = -1;
        bool neuralPitch = false;
        std::array<TextButton, 3> timingBtn;
        TextButton listenOrig, listenMatched, renderBtn;
        Rectangle<int> laneR, legendR, ctrlR, footR, vocalR, refR;
        int lastRef = -1, firstChoice = -1;
        // the preview player
        AudioBuffer<float> previewBuf;
        std::unique_ptr<MemoryAudioSource> previewSrc;
        AudioTransportSource transport;
        AudioSourcePlayer player;
        bool playerOn = false;
        int playingWhich = -1;          // 0 = original, 1 = matched
        bool previewStale = true;
        AudioBuffer<float> matchedPreview;

        void enableButtons()
        {
            const bool ready = hasResult() && job == nullptr;
            for (auto& b : timingBtn) b.setEnabled (! hasResult() || an.timingAvailable());
            refKey.setVisible (hasResult() && an.keyShiftCents != 0.0);
            listenOrig.setEnabled (vocal->mono.samples.size() > 0);
            listenMatched.setEnabled (ready);
            renderBtn.setEnabled (ready);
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
            // to the vocal's rate (linear: the analysis looks at pitch and sound, not at the top octave)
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
            previewStale = true;
            auto ref = referenceSignal (c);
            if (! ref) { message = "The reference could not be read (" + c.name + ")"; job = nullptr; enableButtons(); repaint(); return; }
            message = {};
            job = std::make_shared<Job>();
            auto j = job;
            auto v = vocal;
            // a reference track was read from 3 s before the clip (the same timeline): Timing can line the starts up
            const double refStart = c.track != nullptr ? std::max (0.0, vocal->editStart - 3.0) - vocal->editStart
                                                       : std::numeric_limits<double>::quiet_NaN();
            worker = std::thread ([j, v, refStart, r = std::move (*ref)]
            {
                // the reference's pitch by the neural model when it is there (RMVPE: steadier under reverb and a backing)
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
                // the vocal's neural pitch too, used only where our tracker hears no voice ("Move to the reference's
                // key" then moves every sung bit)
                std::vector<double> vocHz;
                std::vector<float> vs (v->mono.samples.begin(), v->mono.samples.end());
                if (j->neural)
                {
                    if (NeuralModels::vocalPitch (vs, v->mono.sampleRate, vocHz, [j] (float x) { j->progress = 0.05 + 0.05 * x; return ! j->cancel.load(); }, &j->vocalConf) && ! vocHz.empty())
                        ex.vocalFillHz = &vocHz;
                }
                // what is sung, for Rebuild (ContentVec)
                double base = j->neural ? 0.1 : 0.0;     // (the neural models take the first part)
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
            settings.ownWay = ownWay.getValue();
            settings.tuneHarmonies = harmonies.getToggleState();
            settings.tuneOwnNotes = harmonies.getToggleState();
            settings.steady = steady.getValue();
            settings.nola = nola.getValue();
            settings.keepFormants = formants.getToggleState();
            settings.toReferenceKey = refKey.getToggleState();
            settings.onScale = onScale.getToggleState();
            settings.expression = feel.getValue();
            settings.expressionPitch = 0.43 * feel.getValue();     // the vibrato part: 30 % at 70 % (the user's W)
            for (int i = 0; i < 3; ++i) if (timingBtn[(size_t) i].getToggleState()) settings.timing = i;
            if (hasResult() && ! an.timingAvailable()) settings.timing = 0;
            mv::decideMatch (an, settings);
            previewStale = true;
            updateStats();
            repaint();
        }

        void updateStats()
        {
            int c[5] = {}; double off = 0; int nOff = 0;
            for (auto& n : an.notes)
            {
                ++c[(int) n.decision];
                if (n.decision == mv::MatchDecision::tuned) { off += std::abs (n.refCents - n.userCents); ++nOff; }
            }
            if (an.notes.empty()) { stats = {}; return; }
            stats = String ((int) an.notes.size()) + " notes: " + String (c[0]) + " tuned"
                  + (nOff > 0 ? " (they were " + String (CharPointer_UTF8 ("\xc2\xb1")) + String (roundToInt (off / nOff)) + " cents off on average)" : String())
                  + ", " + String (c[1]) + " kept as your own"
                  + (c[2] > 0 ? ", " + String (c[2]) + " in a harmony line" : String())
                  + ", " + String (c[3]) + " already in tune"
                  + (c[4] > 0 ? ", " + String (c[4]) + " without a reference" : String());
            anchors = mv::matchTiming (an, settings, vocal->length);
            double ms = 0; int moved = 0;
            for (auto& a : anchors) if (std::abs (a.to - a.from) > 0.002) { ms += std::abs (a.to - a.from) * 1000.0; ++moved; }
            if (moved > 0) stats << "; " << moved << " note starts moved (" << roundToInt (ms / moved) << " ms on average)";
        }

        void timerCallback() override
        {
            if (job == nullptr)
            {
                if (playerOn && ! transport.isPlaying()) stopPlayer();
                if (! playerOn) stopTimer();
                repaint();
                return;
            }
            if (! job->done) { repaint(); return; }
            if (worker.joinable()) worker.join();
            auto j = job;
            job = nullptr;
            stopTimer();
            if (j->kind == 0)
            {
                an = std::move (j->result);
                neuralPitch = j->neural;
                content = j->content;
                vocalConf = std::move (j->vocalConf);
                rebuiltPlaces = -1;
                mv::decideMatch (an, settings);
                updateStats();
                if (an.notes.empty()) message = "No sung notes were found in this clip";
            }
            if (j->kind != 0 && j->rebuiltPlaces >= 0) rebuiltPlaces = j->rebuiltPlaces;
            if (j->kind == 1)
            {
                matchedPreview = std::move (j->rendered);
                previewStale = false;
                play (matchedPreview, 1);
            }
            else if (j->kind == 2)
            {
                if (j->rendered.getNumSamples() > 0 && onRender) onRender (j->rendered);
                message = j->rendered.getNumSamples() > 0 ? "Rendered: the clip plays the matched take (Takes in the clip menu go back)" : "The render failed";
            }
            enableButtons();
            repaint();
        }

        // the render of every channel with the analysis' edit (on the worker)
        void startRender (int kind)
        {
            if (job != nullptr || an.notes.empty()) return;
            job = std::make_shared<Job>();
            job->kind = kind;
            auto j = job; auto v = vocal; auto a = an; auto s = settings;
            const bool mono = kind == 1;
            auto cf = rebuild.getToggleState() ? content : nullptr;
            auto conf10 = vocalConf;
            worker = std::thread ([j, v, a, s, mono, cf, conf10]() mutable
            {
                // Rebuild: the timbre track from the singer's own well sung places (Rebuild.h)
                mv::TimbreTrack timbre;
                if (cf != nullptr)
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
                    timbre = mv::buildTimbre (v->mono, e0, conf, *cf, {}, &rep);
                    j->rebuiltPlaces = (int) rep.places.size();
                    if (rep.rebuiltFrames > 0) s.timbre = &timbre;
                }
                std::vector<mv::Signal> chans;
                if (mono) chans.push_back (v->mono);
                else
                    for (int ch = 0; ch < v->channels.getNumChannels(); ++ch)
                    {
                        mv::Signal x; x.sampleRate = v->rate;
                        x.samples.assign (v->channels.getReadPointer (ch), v->channels.getReadPointer (ch) + v->channels.getNumSamples());
                        chans.push_back (std::move (x));
                    }
                const auto out = mv::renderMatchChannels (v->mono, chans, a, s);
                const int n = mono ? (int) v->mono.samples.size() : v->channels.getNumSamples();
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

        void renderTake() { stopPlayer(); startRender (2); }

        void listen (bool matched)
        {
            const int which = matched ? 1 : 0;
            if (playerOn && playingWhich == which) { stopPlayer(); return; }
            if (! matched)
            {
                AudioBuffer<float> b (1, (int) vocal->mono.samples.size());
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, vocal->mono.samples[(size_t) i]);
                play (b, 0);
                return;
            }
            if (previewStale) { stopPlayer(); startRender (1); return; }
            play (matchedPreview, 1);
        }

        void play (const AudioBuffer<float>& b, int which)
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
            transport.setPosition (0.0);
            transport.start();
            startTimerHz (15);
        }

        void stopPlayer()
        {
            if (playerOn) { transport.stop(); engine.getDeviceManager().deviceManager.removeAudioCallback (&player); player.setSource (nullptr); playerOn = false; }
            transport.setSource (nullptr);
            previewSrc.reset();
            playingWhich = -1;
        }

        // ------------------------------------------------------------------ drawing
        float xOf (double sec) const { return (float) laneR.getX() + 44.0f + (float) (sec / std::max (0.1, vocal->length)) * (float) (laneR.getWidth() - 52); }
        double secOf (float x) const { return (x - laneR.getX() - 44.0f) / std::max (1.0f, (float) (laneR.getWidth() - 52)) * vocal->length; }
        void range (double& lo, double& hi) const
        {
            lo = 1e9; hi = -1e9;
            for (auto& n : an.notes) { lo = std::min ({ lo, n.userCents, n.refCents }); hi = std::max ({ hi, n.userCents, n.refCents }); }
            if (lo > hi) { lo = 5500; hi = 7500; }
            lo -= 250; hi += 250;
        }
        float yOf (double c, double lo, double hi) const
        {
            return (float) laneR.getBottom() - 6.0f - (float) ((c - lo) / std::max (1.0, hi - lo)) * (float) (laneR.getHeight() - 12);
        }

        void paint (Graphics& g) override
        {
            const auto& p = P();
            g.fillAll (p.bg1);
            auto box = [&] (Rectangle<int> r) { g.setColour (p.bg2); g.fillRoundedRectangle (r.toFloat(), 9.0f); };
            box (vocalR); box (refR);
            g.setColour (p.text3); g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("YOUR VOCAL", vocalR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.drawText ("REFERENCE", refR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.setColour (p.text); g.setFont (FontOptions (13.5f, Font::bold));
            auto vr = vocalR.reduced (12, 8); vr.removeFromTop (16);
            g.drawText (vocal->clipName, vr.removeFromLeft (vr.getWidth() / 2), Justification::left);
            g.setColour (p.text3); g.setFont (FontOptions (11.5f));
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

            // the lane
            g.setColour (Colour (0xff101013)); g.fillRoundedRectangle (laneR.toFloat(), 9.0f);
            g.setColour (Colour (0xff18181c)); g.fillRect (laneR.withWidth (44).reduced (0, 1).withTrimmedLeft (1));
            double lo, hi; range (lo, hi);
            {
                Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (laneR.reduced (1));
                g.setFont (FontOptions (9.5f));
                static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                for (int c = (int) std::ceil (lo / 100.0); c * 100 <= hi; ++c)
                {
                    const int pc = ((c % 12) + 12) % 12;
                    const float y = yOf (c * 100.0, lo, hi);
                    const bool inKey = hasResult() && an.scale[(size_t) ((pc - (int) std::lround (an.tuningCents / 100.0) + 12) % 12)];
                    g.setColour (Colour (inKey ? 0xff1f1f25 : 0xff17171b));
                    g.fillRect ((float) laneR.getX() + 44, y, (float) laneR.getWidth() - 45, 1.0f);
                    if (pc == 0 || pc == 7)
                    {
                        g.setColour (p.text3);
                        g.drawText (String (names[pc]) + String (c / 12 - 1), laneR.getX() + 6, (int) y - 7, 36, 14, Justification::left);
                    }
                }
                if (job != nullptr && job->kind == 0)
                {
                    g.setColour (p.text2); g.setFont (FontOptions (13.0f));
                    g.drawText ("Listening " + String (roundToInt (job->progress.load() * 100)) + " %", laneR, Justification::centred);
                    auto bar = laneR.withSizeKeepingCentre (260, 4).translated (0, 20).toFloat();
                    g.setColour (p.bg3); g.fillRoundedRectangle (bar, 2.0f);
                    g.setColour (p.accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) job->progress.load()), 2.0f);
                }
                else if (! hasResult())
                {
                    g.setColour (p.text3); g.setFont (FontOptions (13.0f));
                    g.drawText (message.isNotEmpty() ? message : String ("Pick the reference vocal above"), laneR, Justification::centred);
                }
                else { paintOrnaments (g, lo, hi); paintNotes (g, lo, hi); paintTiming (g, lo, hi); }
                if (playerOn)
                {
                    const float x = xOf (transport.getCurrentPosition());
                    g.setColour (Colours::white.withAlpha (0.7f)); g.fillRect (x, (float) laneR.getY(), 1.0f, (float) laneR.getHeight());
                }
            }

            // the legend
            auto lg = legendR;
            g.setFont (FontOptions (11.5f));
            auto key = [&] (Colour c, const String& t)
            {
                auto r = lg.removeFromLeft (GlyphArrangement::getStringWidthInt (FontOptions (11.5f), t) + 40);
                g.setColour (c); g.fillRoundedRectangle (r.removeFromLeft (22).withSizeKeepingCentre (22, 9).toFloat(), 3.0f);
                r.removeFromLeft (6);
                g.setColour (p.text2); g.drawText (t, r, Justification::left);
            };
            key (Colour (0xff3d3d46), "reference");
            key (decisionColour (mv::MatchDecision::tuned), "tuned toward the reference");
            key (decisionColour (mv::MatchDecision::kept), "your own note: kept, put in tune");
            key (decisionColour (mv::MatchDecision::harmony), "harmony line: tuned to the key");
            key (decisionColour (mv::MatchDecision::inTune), "already in tune");
            key (Colour (0xff00b8d4), "nola: the reference's ornament");
            g.setColour (p.text3);
            g.drawText ("Click a note to switch tuned / kept", lg, Justification::right);

            // the control cards
            const char* titles[8] = { "HOW FAR", "NOLA", "STEADY", "YOUR OWN WAY", "FEEL", "TIMING", "OWN NOTES, HARMONY", "VOICE" };
            const String values[8] = { String (roundToInt (howFar.getValue() * 100)) + " %",
                                       String (roundToInt (nola.getValue() * 100)) + " %"
                                         + (hasResult() ? String (CharPointer_UTF8 (" \xc2\xb7 ")) + String ((int) an.ornamentSpans.size()) + " places" : String()),
                                       String (roundToInt (steady.getValue() * 100)) + " %",
                                       ownWay.getValue() < 0.34 ? "Strict: tune most notes" : ownWay.getValue() > 0.66 ? "Loose: keep what differs" : "Balanced",
                                       String (roundToInt (feel.getValue() * 100)) + " %" + String (CharPointer_UTF8 (" \xc2\xb7 vibrato ")) + String (roundToInt (43.0 * feel.getValue())) + " %",
                                       "", "", "" };
            const String rebuildHelp = ! NeuralModels::haveContentVec() ? String ("Rebuild needs the ContentVec model (contentvec_l9.onnx in AI models)")
                                     : String ("Rebuild: badly sung places take your own timbre from where you sing that sound well")
                                       + (rebuiltPlaces >= 0 && rebuild.getToggleState() ? " (" + String (rebuiltPlaces) + " places)" : String());
            const String helps[8] = { "Toward the reference's note (100 % = onto it; the vibrato stays yours)",
                                      "The reference's ornaments (turns, runs) taken over; your fine detail stays",
                                      "The slow wander inside a note taken out (sagging, drifting); vibrato and scoops stay",
                                      "How readily a difference counts as sung on purpose (its note stays, in tune)",
                                      "The reference's dynamics and a little of its vibrato in the matched notes",
                                      hasResult() && ! an.timingAvailable() ? String ("Only with a reference track of this project (a file has no common timeline)")
                                                                            : String ("Note starts toward the reference's (gentle: half way; off: only the pitch)"),
                                      "Notes sung your own way go to their nearest note; a harmony line to the key",
                                      rebuildHelp };
            for (int i = 0; i < 8; ++i)
            {
                auto r = cardR (i);
                box (r);
                auto in = r.reduced (12, 9);
                g.setColour (p.text3); g.setFont (FontOptions (10.0f, Font::bold));
                g.drawText (titles[i], in.removeFromTop (12), Justification::left);
                g.setColour (p.text); g.setFont (FontOptions (12.5f, Font::bold));
                g.drawText (values[i], in.removeFromTop (17), Justification::left);
                g.setColour (p.text3); g.setFont (FontOptions (10.5f));
                g.drawFittedText (helps[i], in.removeFromBottom (40), Justification::topLeft, 3, 1.0f);
            }
            // the "AI" tag after Rebuild
            if (rebuild.isVisible())
            {
                const int tw = GlyphArrangement::getStringWidthInt (FontOptions (jmin (15.0f, (float) rebuild.getHeight() * 0.75f)), rebuild.getButtonText());
                auto tag = Rectangle<int> (rebuild.getX() + (int) (jmin (15.0f, (float) rebuild.getHeight() * 0.75f) * 1.1f) + 14 + tw, rebuild.getY() + 3, 22, rebuild.getHeight() - 6);
                g.setColour (Colour (0xff8b3dff).withAlpha (rebuild.isEnabled() ? 1.0f : 0.4f)); g.fillRoundedRectangle (tag.toFloat(), 4.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (9.5f, Font::bold));
                g.drawText ("AI", tag, Justification::centred);
            }

            // the footer
            g.setColour (p.line); g.fillRect (footR.getX(), footR.getY(), footR.getWidth(), 1);
            g.setColour (p.text2); g.setFont (FontOptions (12.0f));
            String f = stats;
            if (job != nullptr && job->kind != 0) f = job->kind == 1 ? String (CharPointer_UTF8 ("Rendering the preview\xe2\x80\xa6")) : String (CharPointer_UTF8 ("Rendering the take\xe2\x80\xa6"));
            else if (message.isNotEmpty() && hasResult()) f = message;
            g.drawFittedText (f, footR.reduced (18, 0).withTrimmedRight (480), Justification::centredLeft, 2);
        }

        void paintNotes (Graphics& g, double lo, double hi)
        {
            const double hop = an.user.hopSeconds;
            // the reference, in the vocal's time and octave
            {
                Path ref; bool pen = false;
                for (size_t k = 0; k < an.user.frames.size(); k += 2)
                {
                    const long rk = std::lround (an.refFrameOfUser.empty() ? (double) k : an.refFrameOfUser[k]);
                    const bool v = rk >= 0 && rk < (long) an.ref.frames.size() && an.ref.frames[(size_t) rk].voiced;
                    if (! v) { pen = false; continue; }
                    const float x = xOf (k * hop), y = yOf (an.ref.frames[(size_t) rk].cents + an.octaveCents, lo, hi);
                    if (! pen) ref.startNewSubPath (x, y); else ref.lineTo (x, y);
                    pen = true;
                }
                g.setColour (Colour (0xff3d3d46));
                g.strokePath (ref, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
            for (auto& n : an.notes)
            {
                const auto col = decisionColour (n.decision);
                const double shift = n.shiftCents();
                Path before, after;
                bool pen = false;
                for (int k = n.note.firstFrame; k <= n.note.lastFrame; ++k)
                {
                    const auto& fr = an.user.frames[(size_t) k];
                    if (! fr.voiced) { pen = false; continue; }
                    const float x = xOf (k * hop);
                    if (! pen) { before.startNewSubPath (x, yOf (fr.cents, lo, hi)); after.startNewSubPath (x, yOf (fr.cents + shift, lo, hi)); }
                    else { before.lineTo (x, yOf (fr.cents, lo, hi)); after.lineTo (x, yOf (fr.cents + shift, lo, hi)); }
                    pen = true;
                }
                const bool moves = std::abs (shift) >= 1.0;
                if (moves) { g.setColour (col.withAlpha (0.35f)); g.strokePath (before, PathStrokeType (2.0f)); }
                g.setColour (col);
                g.strokePath (moves ? after : before, PathStrokeType (2.6f));
                // the label over the note
                String label;
                if (n.decision == mv::MatchDecision::tuned)
                    label = String (roundToInt (n.userCents - n.refCents)) + "c " + String (CharPointer_UTF8 ("\xe2\x86\x92 ")) + String (roundToInt (n.targetCents - n.refCents)) + "c";
                else if (n.decision == mv::MatchDecision::kept)
                    label = n.userChoice ? "kept (you)" : std::abs (n.shiftCents()) >= 1.0 ? "own note, in tune" : n.note.end - n.note.start < 0.2 ? "run, kept" : "own note, kept";
                else if (n.decision == mv::MatchDecision::harmony) label = "harmony";
                if (label.isNotEmpty() && xOf (n.note.end) - xOf (n.note.start) > 26)
                {
                    g.setFont (FontOptions (10.0f, Font::bold));
                    g.setColour (col.brighter (0.5f));
                    g.drawText (label, (int) xOf (n.note.start), (int) yOf (n.userCents, lo, hi) - 22, 120, 12, Justification::left);
                }
            }
        }

        // Nola: the reference's ornament shape the vocal takes over (a band behind the curves)
        void paintOrnaments (Graphics& g, double lo, double hi)
        {
            if (settings.nola <= 0.0) return;
            for (auto [s0, e0] : an.ornamentSpans)
            {
                g.setColour (Colour (0xff00b8d4).withAlpha (0.08f));
                g.fillRect (Rectangle<float>::leftTopRightBottom (xOf (s0 * an.user.hopSeconds), (float) laneR.getY() + 1, xOf (e0 * an.user.hopSeconds), (float) laneR.getBottom() - 1));
                Path p; bool pen = false;
                for (int k = s0; k <= e0; ++k)
                {
                    const double c = an.ornament[(size_t) k];
                    if (std::isnan (c)) { pen = false; continue; }
                    const float x = xOf (k * an.user.hopSeconds), y = yOf (c, lo, hi);
                    if (! pen) p.startNewSubPath (x, y); else p.lineTo (x, y);
                    pen = true;
                }
                g.setColour (Colour (0xff00b8d4));
                g.strokePath (p, PathStrokeType (1.6f));
            }
        }

        // Timing: where each moved note start goes (a short arrow on the note's line)
        void paintTiming (Graphics& g, double lo, double hi)
        {
            for (auto& a : anchors)
            {
                if (std::abs (a.to - a.from) < 0.003 || a.note < 0 || a.note >= (int) an.notes.size()) continue;
                const auto& n = an.notes[(size_t) a.note];
                const float y = yOf (n.targetCents, lo, hi) + 9.0f, x0 = xOf (a.from), x1 = xOf (a.to);
                g.setColour (Colours::white.withAlpha (0.85f));
                g.drawArrow ({ x0, y, x1, y }, 1.4f, 6.0f, 5.0f);
                g.fillRect (x1 - 0.5f, y - 7.0f, 1.0f, 14.0f);
            }
        }

        static String timeText (double s)
        {
            const int m = (int) (s / 60.0);
            return String (m) + ":" + String ((int) s - m * 60).paddedLeft ('0', 2);
        }

        Rectangle<int> cardR (int i) const
        {
            const int gap = 10, w = (ctrlR.getWidth() - 7 * gap) / 8;
            return { ctrlR.getX() + i * (w + gap), ctrlR.getY(), w, ctrlR.getHeight() };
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
            ctrlR = r.removeFromBottom (150);
            r.removeFromBottom (6);
            legendR = r.removeFromBottom (30);
            laneR = r;
            for (int i = 0; i < 8; ++i)
            {
                auto in = cardR (i).reduced (12, 9);
                in.removeFromTop (30);
                auto row = in.removeFromTop (22);
                if (i == 0) { howFar.setBounds (row); onScale.setBounds (in.removeFromTop (24).withTrimmedTop (2)); }
                if (i == 1) nola.setBounds (row);
                if (i == 2) steady.setBounds (row);
                if (i == 3) ownWay.setBounds (row);
                if (i == 4) feel.setBounds (row);
                if (i == 5)
                {
                    auto seg = row.withWidth (std::min (row.getWidth(), 186));
                    const int bw = seg.getWidth() / 3;
                    for (int k = 0; k < 3; ++k) timingBtn[(size_t) k].setBounds (seg.removeFromLeft (k < 2 ? bw : seg.getWidth()));
                }
                if (i == 6) harmonies.setBounds (row);
                if (i == 7)
                {
                    formants.setBounds (row);
                    rebuild.setBounds (in.removeFromTop (24).withTrimmedTop (2));
                    refKey.setBounds (in.removeFromTop (24).withTrimmedTop (2));
                }
            }
            auto f = footR.reduced (18, 13);
            renderBtn.setBounds (f.removeFromRight (190));
            f.removeFromRight (10);
            listenMatched.setBounds (f.removeFromRight (110));
            f.removeFromRight (10);
            listenOrig.setBounds (f.removeFromRight (150));
        }

        void mouseDown (const MouseEvent& e) override
        {
            if (! laneR.contains (e.getPosition()) || ! hasResult() || job != nullptr) return;
            const double t = secOf ((float) e.x);
            double lo, hi; range (lo, hi);
            int best = -1; float bd = 18.0f;
            for (int i = 0; i < (int) an.notes.size(); ++i)
            {
                const auto& n = an.notes[(size_t) i];
                if (t < n.note.start - 0.03 || t > n.note.end + 0.03) continue;
                const float d = std::min (std::abs (yOf (n.userCents, lo, hi) - (float) e.y), std::abs (yOf (n.targetCents, lo, hi) - (float) e.y));
                if (d < bd) { bd = d; best = i; }
            }
            if (best < 0) return;
            toggleNote (best);
            previewStale = true;
        }
    };
}
