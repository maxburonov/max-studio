#pragma once
// Match to Reference (user 2026-11-09 14:46 / 14:57): a vocal clip tuned toward a reference vocal - smart, not 1:1:
// a note sung as the reference's note but out of tune moves toward it; a note sung another way on purpose (another
// note held, a run, a harmony line, another octave) stays. Only the note centres move, so the vibrato, the slides and
// the breaths stay the singer's own. One render command, no pitch editor (CLAUDE.md). The hand-drag exception of
// 2026-11-10 ended on 2026-11-23: the window has no editor of its own, the user cleans the result by hand in Melodyne.
// The engine is maxdsp/vocal (VocalMatch.h); the result is checked by MatchCheck.h (false notes, crackles, robot steps).
// Design (2026-11-23): design/match_reference_v2.html - the AI at work (stages, a live notes feed, an animated overview),
// then the result (what was measured) and "Open in Melodyne - to fix by hand" with the places to look at as markers.
#include "maxdsp/vocal/VocalMatch.h"
#include "maxdsp/vocal/MatchCheck.h"
#include "maxdsp/vocal/Rebuild.h"
#include "maxdsp/vocal/PYin.h"
#include "maxdsp/vocal/Synth.h"       // the self-test (synthetic singers)
#include <atomic>
#include <thread>
#include "AiLook.h"

namespace MatchRef
{
    namespace mv = maxdsp::vocal;
    using namespace AiLook;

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

    // what the dialog works on: the clip's part of its file (all channels) and a mono copy for the analysis
    struct Vocal
    {
        String clipName, trackName;
        String note;                                // (2026-12-26, ideas-A 4) shown under the name in place of the track and the time: only one of the selected clips is tuned
        double rate = 44100.0;
        double editStart = 0.0, length = 0.0;       // the clip on the timeline (seconds)
        int64 fileStart = 0;                        // the clip's first sample in its file
        AudioBuffer<float> channels;                // the clip's part of the file
        mv::Signal mono;
    };

    // (none: no reference vocal at all - the vocal is cleaned by the song's key alone, 2026-11-23)
    struct ReferenceChoice { String name; te::EditItemID track; File file; bool none = false; };       // (2026-12-26, main-36: an id, not the track)

    class Panel : public Component, private Timer
    {
    public:
        // readTrack: a track's sound over a timeline range at a rate (mono); render: the result goes to the clip (live:
        // the clip's live take is replaced, not a new take made)
        std::function<std::optional<AudioBuffer<float>> (te::EditItemID, te::TimeRange, double)> readTrack;
        std::function<void (const AudioBuffer<float>&, bool live)> onRender;
        // the song's key and tuning from the backing track (Max Guide), when the project has one
        std::function<mv::MatchExtras::Song()> songKey;
        // "Open in Melodyne - to fix by hand": the take is rendered, then this is called with the places to look at
        std::function<void (const std::vector<mv::CheckMark>&)> onMelodyne;
        std::function<bool()> melodyneAvailable;
        // (2026-12-26, tools-66) "With the song": the project plays from here with the vocal's own track quiet and this sound in its place;
        // songPos: where it is in the clip (seconds), < 0 = it is not playing (any more)
        std::function<void (std::shared_ptr<AudioBuffer<float>> stereo, double rate, double from)> onSongPlay;
        std::function<void()> onSongStop;
        std::function<double()> songPos;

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
            rebuild.setButtonText ("Rebuild from your own voice");
            rebuild.getProperties().set ("on", (int64) C::cyan.getARGB());
            rebuild.setToggleState (NeuralModels::haveContentVec(), dontSendNotification);
            rebuild.setEnabled (NeuralModels::haveContentVec());
            rebuild.onClick = [this] { settingsChanged(); };          // (2026-12-26, tools-51: the voice is made again, as with every other setting)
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
            withSong.setButtonText ("With the song");
            withSong.setToggleState (Settings::get().getBoolValue ("match.withSong", false), dontSendNotification);
            withSong.onClick = [this] { Settings::get().setValue ("match.withSong", withSong.getToggleState()); if (playerOn) jumpTo (nowPos()); };
            addAndMakeVisible (withSong);
            live.onClick = [this] { if (live.getToggleState()) { liveDue = Time::getMillisecondCounter() + 200; startTimerHz (15); } };   // (no control: the tests and the old projects)
            viewLenSec = std::max (0.5, vocal->length);

            renderBtn.setButtonText ("Render as a new take");
            renderBtn.getProperties().set ("gradient", true); renderBtn.getProperties().set ("big", true); renderBtn.getProperties().set ("spark", true);
            renderBtn.onClick = [this] { renderTake(); };
            addAndMakeVisible (renderBtn);
            melodyneBtn.setButtonText ("Open in Melodyne - to fix by hand");
            melodyneBtn.getProperties().set ("gradient", true); melodyneBtn.getProperties().set ("big", true); melodyneBtn.getProperties().set ("spark", true);
            melodyneBtn.onClick = [this] { openInMelodyne(); };
            addAndMakeVisible (melodyneBtn);
            stopWorkBtn.setButtonText ("Stop");
            stopWorkBtn.getProperties().set ("big", true);
            stopWorkBtn.onClick = [this] { stopWork(); };
            addAndMakeVisible (stopWorkBtn);
            // the net the strip shows while the AI works: 8 layers of 6 nodes
            {
                Random rnd (77);
                for (int l = 0; l < 8; ++l)
                    for (int k = 0; k < 6; ++k)
                        netNodes.push_back ({ (l + 0.5f + 0.25f * (rnd.nextFloat() - 0.5f)) / 8.0f, (k + 0.6f + 0.5f * (rnd.nextFloat() - 0.5f)) / 6.6f });
                for (int l = 0; l + 1 < 8; ++l)
                    for (int a = 0; a < 6; ++a)
                        for (int b = 0; b < 6; ++b)
                            if (rnd.nextFloat() < 0.55f) netEdges.push_back ({ l * 6 + a, (l + 1) * 6 + b });
            }
            setSize (1360, 830);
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
            // (2026-12-26, tools-32) the window does not wait for the work: it runs out on its own (all it needs is in the job), and a take
            // that was ordered still lands on the clip
            if (worker.joinable())
            {
                if (job != nullptr && job->kind == 2 && onRender)
                    std::thread ([w = std::move (worker), j = job, deliver = onRender]() mutable
                    {
                        w.join();
                        MessageManager::callAsync ([j, deliver] { if (j->rendered.getNumSamples() > 0) deliver (j->rendered, false); });
                    }).detach();
                else worker.detach();
            }
            setLookAndFeel (nullptr);
        }

        // tests
        bool analysing() const { return job != nullptr && ! job->done; }
        bool hasResult() const { return ! an.notes.empty(); }
        const mv::MatchAnalysis& analysis() const { return an; }
        mv::MatchSettings& currentSettings() { return settings; }
        String statsText() const { return stats; }
        void chooseReference (int i) { refBox.setSelectedId (i + 1, sendNotificationSync); }
        const mv::MatchCheck& checkResult() const { return check; }
        bool checked() const { return haveCheck; }
        void pressRender() { renderTake(); }
        void pressMelodyne() { openInMelodyne(); }
        void setTiming (int i) { timingBtn[(size_t) std::clamp (i, 0, 2)].setToggleState (true, sendNotificationSync); }
        void setLive (bool on) { live.setToggleState (on, sendNotificationSync); }
        void waitForWork() { if (worker.joinable()) worker.join(); timerCallback(); }
        void waitUntilIdle (int ms = 60000)
        {
            const auto end = Time::getMillisecondCounter() + (uint32) ms;
            while (Time::getMillisecondCounter() < end)
            {
                waitForWork();
                if (job == nullptr && ! pendingRegion && ! pendingFull && ! autoFlow && autoDue == 0 && (! live.getToggleState() || liveDue == 0)) break;
                if (live.getToggleState() && liveDue != 0) liveDue = 1;          // (tests: no waiting for the idle time)
                if (autoDue != 0) autoDue = 1;
                timerCallback();
            }
        }
        const AudioBuffer<float>& previewBuffer() const { return matchedPreview; }
        int liveRenders() const { return liveCount; }

    private:
        struct Job
        {
            std::atomic<double> progress { 0.0 };
            std::atomic<int> stage { 0 };                      // (kind 0) what is really running: 0 the two voices, 1 lining up, 2 notes and key
            std::atomic<double> listenEnd { 0.7 };             // (kind 0) the progress at which stage 0 ends
            std::atomic<bool> cancel { false }, done { false };
            mv::MatchAnalysis result;
            AudioBuffer<float> rendered;
            String error;
            int kind = 0;               // 0 analysis, 1 the preview (mono, whole), 2 the take, 3 a stretch of the preview, 4 the live take, 5 the check
            bool neural = false;        // the reference's pitch came from the neural model
            std::shared_ptr<mv::ContentFeatures> content;     // the vocal's content features (Rebuild)
            std::vector<double> vocalConf;                     // RMVPE's confidence on the vocal, per 10 ms
            int rebuiltPlaces = -1;                            // (a render with Rebuild)
            std::shared_ptr<mv::TimbreTrack> timbre;           // (a whole render: kept for the stretches)
            double from = 0.0;                                 // (a stretch: where it starts, seconds)
            mv::MatchCheck check;                              // (kind 5)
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
        Slider howFar, steady, nola, feel;
        ToggleButton harmonies, formants, refKey, onScale, rebuild, live, withSong;
        bool songOn = false;            // it plays with the project (onSongPlay), not by itself
        std::array<TextButton, 3> timingBtn, wayBtn;
        std::array<TextButton, 2> srcBtn;
        PlayButton playBtn; StopButton stopBtn;
        TextButton renderBtn, melodyneBtn, stopWorkBtn;
        // the flow: analysis -> the preview render -> the check, by itself (autoFlow); a change of a setting does the last two again
        mv::MatchCheck check, firstCheck; bool haveCheck = false, autoFlow = false, melodyneAfter = false;
        // the AI's own repair (2026-11-23): the places the check found are fixed in a second render, at most two rounds
        std::shared_ptr<std::vector<mv::MatchSettings::Patch>> patches;
        int repairRound = 0;
        // (2026-12-26, c10-7) the version before a repair, to go back to when the check finds the repair no better
        struct Kept { bool on = false; AudioBuffer<float> preview; mv::MatchCheck check; std::shared_ptr<std::vector<mv::MatchSettings::Patch>> patches; std::shared_ptr<mv::TimbreTrack> timbre; int rebuiltPlaces = -1; } kept;
        uint32 autoDue = 0;
        double workStart = 0.0;
        StringArray feed; size_t feedShown = 0; int lastStage = -2;
        Path curveUser, curveRef, curveMatch; double lo = 5500, hi = 7500;
        struct Particle { float x, y, vx, vy, life; Colour c; };
        struct Wave { float x, r; };
        std::vector<Particle> particles; std::vector<Wave> waves;
        std::vector<Point<float>> netNodes; std::vector<std::pair<int, int>> netEdges;
        Random fxRandom { 4242 };
        std::shared_ptr<mv::ContentFeatures> content;
        std::vector<double> vocalConf;
        std::shared_ptr<mv::TimbreTrack> timbre;                // from the last whole render (the AI marks; the stretches)
        int rebuiltPlaces = -1;
        bool neuralPitch = false;
        Rectangle<int> transportR, stripR, plotR, stagesR, ctrlR, resultR, footR, vocalR, refR, keyR;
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

        double viewLen() const { return std::max (0.25, viewLenSec); }
        void clampView() { viewStart = std::clamp (viewStart, 0.0, std::max (0.0, vocal->length - viewLen())); }

        void enableButtons()
        {
            const bool busy = working();
            const bool ready = hasResult() && ! busy;
            for (auto& b : timingBtn) b.setEnabled (! busy && (! hasResult() || an.timingAvailable()));
            for (auto& b : wayBtn) b.setEnabled (! busy);
            for (auto* s : { &howFar, &steady, &nola, &feel }) s->setEnabled (! busy);
            for (auto* b : { &onScale, &harmonies, &formants, &refKey }) b->setEnabled (! busy);
            rebuild.setEnabled (! busy && NeuralModels::haveContentVec());
            refBox.setEnabled (! busy && ! (job != nullptr && job->kind == 2));      // (a take being rendered is not thrown away)
            refKey.setVisible (hasResult() && an.keyShiftCents != 0.0);
            playBtn.setEnabled (vocal->mono.samples.size() > 0 && ! busy);
            stopBtn.setEnabled (! busy); withSong.setEnabled (! busy);
            srcBtn[0].setEnabled (! busy);
            srcBtn[1].setEnabled (ready);
            renderBtn.setVisible (ready); melodyneBtn.setVisible (ready);
            stopWorkBtn.setVisible (busy);
            renderBtn.setEnabled (ready && job == nullptr);
            melodyneBtn.setEnabled (ready && job == nullptr && onMelodyne != nullptr);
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
                        safe->refs.push_back ({ fc.getResult().getFileName(), {}, fc.getResult() });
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
            if (c.none) { s.samples.assign (vocal->mono.samples.size(), 0.0f); return s; }      // silence: no reference
            if (c.track.isValid())
            {
                if (! readTrack) return {};
                const double a = std::max (0.0, vocal->editStart - 3.0), b = vocal->editStart + vocal->length + 3.0;
                auto buf = readTrack (c.track, { te::TimePosition::fromSeconds (a), te::TimePosition::fromSeconds (b) }, vocal->rate);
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
            haveCheck = false; check = {}; autoFlow = false; autoDue = 0; melodyneAfter = false; clearRepair();
            feed.clear(); feedShown = 0; lastStage = -2; particles.clear(); waves.clear();
            curveUser.clear(); curveRef.clear(); curveMatch.clear();
            workStart = nowSec();
            feedPush ("reading your take: " + vocal->clipName + " (" + timeText (vocal->length) + ")");
            feedPush ("reference: " + c.name);
            auto ref = referenceSignal (c);
            if (! ref) { message = "The reference could not be read (" + c.name + ")"; job = nullptr; forgetReference(); enableButtons(); repaint(); return; }
            message = {};
            job = std::make_shared<Job>();
            auto j = job;
            auto v = vocal;
            const double refStart = c.track.isValid() ? std::max (0.0, vocal->editStart - 3.0) - vocal->editStart
                                                       : std::numeric_limits<double>::quiet_NaN();
            const auto song = songKey ? songKey() : mv::MatchExtras::Song();
            const bool none = c.none;
            worker = std::thread ([j, v, refStart, song, none, r = std::move (*ref)]
            {
                std::vector<double> refHz;
                mv::MatchExtras ex;
                ex.song = song;
                if (! none)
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
                // (analyseMatch: 0 - 0.70 the pitch of both voices, 0.70 - 0.95 lining up, then the notes and the key)
                j->listenEnd = base + (1.0 - base) * 0.70;
                j->result = mv::analyseMatch (v->mono, r, [j, base] (double x) { j->progress = base + (1.0 - base) * x; j->stage = x < 0.70 ? 0 : x < 0.95 ? 1 : 2; return ! j->cancel.load(); }, ex);
                j->result.refStartInVocal = refStart;
                j->done = true;
            });
            startTimerHz (30);
            enableButtons();
            repaint();
        }

        // (2026-12-26, tools-31) nothing is chosen in the box, so the same reference can be picked again (a box is silent when its own item is picked)
        void forgetReference() { lastRef = -1; refBox.setSelectedId (0, dontSendNotification); }
        void clearRepair() { patches.reset(); repairRound = 0; firstCheck = {}; check = {}; kept = {}; }

        void settingsChanged()
        {
            if (job == nullptr || job->kind != 0) clearRepair();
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
            if (hasResult() && ! working()) { autoDue = Time::getMillisecondCounter() + 900; haveCheck = false; pendingFull = false; startTimerHz (30); }
            enableButtons();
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
            buildCurves();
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
                const double at = nowPos();
                const bool over = songOn ? (at < 0.0 || at >= vocal->length) : ! transport.isPlaying();
                if (at >= 0.0) playPos = at;
                if (over) { stopPlayer(); if (playPos >= vocal->length - 0.05) playPos = 0.0; }
            }
            playBtn.playing = playerOn; playBtn.repaint();
            if (working()) animate();
            if (job == nullptr && ! playerOn && ! pendingFull && ! pendingRegion && liveDue == 0 && autoDue == 0 && ! working()) stopTimer();
            repaint();
        }

        // the strip's life and the notes feed (one step, 30 per second)
        void animate()
        {
            double f; const int st = stageNow (f);
            if (st != lastStage)
            {
                if (st >= 0 && st < numStages) feedPush (String (st + 1) + " / 6  " + stageTitle (st));
                if (lastStage >= -1) waves.push_back ({ beamPos(), 0.0f });
                lastStage = st;
            }
            // the decisions, in time order, one after another once the AI knows them
            if (hasResult() && feedShown < an.notes.size()) { for (int k = 0; k < 2 && feedShown < an.notes.size(); ++k) feedPush (noteLine (an.notes[feedShown++])); }
            const float bx = beamPos();
            const auto r = stripR.toFloat();
            for (int k = 0; k < 4; ++k)
                particles.push_back ({ bx, r.getY() + 40 + fxRandom.nextFloat() * (r.getHeight() - 80), (fxRandom.nextFloat() - 0.2f) * 2.4f, (fxRandom.nextFloat() - 0.5f) * 2.0f, 1.0f,
                                       fxRandom.nextBool() ? C::cyan : C::violet });
            for (auto& p : particles) { p.x += p.vx; p.y += p.vy; p.life -= 0.035f; }
            particles.erase (std::remove_if (particles.begin(), particles.end(), [] (const Particle& p) { return p.life <= 0.0f; }), particles.end());
            for (auto& w : waves) w.r += 9.0f;
            waves.erase (std::remove_if (waves.begin(), waves.end(), [] (const Wave& w) { return w.r > 420.0f; }), waves.end());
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
                else { autoFlow = true; feedShown = 0; feedPush ("notes found: " + String ((int) an.notes.size()) + " - deciding each one"); startRender (1); return; }
            }
            else if (j.kind == 1)
            {
                matchedPreview = std::move (j.rendered);
                previewStale = pendingFull;          // (an edit came in meanwhile: again)
                if (j.timbre != nullptr) timbre = j.timbre;
                if (j.rebuiltPlaces >= 0) { rebuiltPlaces = j.rebuiltPlaces; updateStats(); }
                if (playWhenReady || (playerOn && playingWhich == 1)) { playWhenReady = false; play (matchedPreview, 1, playerOn ? nowPos() : playPos); }
                if (autoFlow)
                {
                    if (autoDue == 0 && matchedPreview.getNumSamples() > 0) { feedPush ("the new voice is ready - checking it"); startCheck(); return; }
                    if (autoDue != 0) { enableButtons(); repaint(); return; }       // (a setting changed meanwhile: rendered again first)
                    autoFlow = false;
                }
            }
            else if (j.kind == 5)
            {
                autoFlow = false;
                if (j.check.ok)
                {
                    const int before = check.ok ? check.falshStretches + check.crackles : 1 << 30;
                    if (repairRound == 0) firstCheck = j.check;
                    check = std::move (j.check); haveCheck = true;
                    const int now = check.falshStretches + check.crackles;
                    // (2026-12-26, c10-7) the repair made it no better: back to the version before it, for the preview and for the take
                    if (kept.on && now >= before)
                    {
                        matchedPreview = std::move (kept.preview); check = std::move (kept.check); patches = kept.patches; timbre = kept.timbre;
                        if (rebuiltPlaces != kept.rebuiltPlaces) { rebuiltPlaces = kept.rebuiltPlaces; updateStats(); }
                        --repairRound;
                        feedPush ("the last fixing made it no better (" + String (now) + " places, before it " + String (before) + ") - the version before it is kept");
                        if (playerOn && playingWhich == 1) play (matchedPreview, 1, nowPos());
                    }
                    kept = {};
                    feedPush ("checked: " + String ((int) check.marks.size()) + " places to look at");
                    // a false note or a crackle found: fixed in a second render, then checked again (two rounds at most, only while it helps)
                    if (now > 0 && repairRound < 2 && now < before)
                    {
                        kept.on = true; kept.preview.makeCopyOf (matchedPreview); kept.check = check; kept.patches = patches; kept.timbre = timbre; kept.rebuiltPlaces = rebuiltPlaces;
                        patches = patches == nullptr ? std::make_shared<std::vector<mv::MatchSettings::Patch>>() : std::make_shared<std::vector<mv::MatchSettings::Patch>> (*patches);      // (a new list: the kept one stays)
                        for (auto& m : check.marks)
                        {
                            if (m.kind == mv::CheckMark::falsh) patches->push_back ({ m.time, m.time + 0.2, -m.value, 0 });
                            else if (m.kind == mv::CheckMark::crackle) patches->push_back ({ m.time - 0.05, m.time + 0.05, 0.0, 1 });
                        }
                        ++repairRound; autoFlow = true; haveCheck = false;
                        feedPush ("fixing " + String (now) + " places by itself - round " + String (repairRound));
                        startRender (1);
                        return;
                    }
                }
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
                if (j.kind == 2 && melodyneAfter)
                {
                    melodyneAfter = false;
                    if (j.rendered.getNumSamples() > 0 && onMelodyne) onMelodyne (haveCheck ? check.marks : std::vector<mv::CheckMark>());
                }
                else if (j.kind == 4) message = "Live: the track plays the matched voice";
                if (j.rebuiltPlaces >= 0) { rebuiltPlaces = j.rebuiltPlaces; updateStats(); }
            }
            enableButtons();
            repaint();
        }

        // the next piece of work, when the worker is free: a stretch, the whole preview (when wanted), the live take
        void pumpWork()
        {
            if (job != nullptr || ! hasResult()) return;
            if (autoDue != 0 && Time::getMillisecondCounter() >= autoDue)
            {
                autoDue = 0; pendingFull = false; pendingRegion = false; previewStale = true; clearRepair();
                autoFlow = true; haveCheck = false; workStart = nowSec(); lastStage = -2; feedPush ("a setting changed - the voice again");
                startRender (1);
                return;
            }
            if (autoFlow || autoDue != 0) return;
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
            auto pat = patches;
            const bool mono = kind == 1 || kind == 3;
            auto cf = rebuild.getToggleState() ? content : nullptr;
            auto conf10 = vocalConf;
            auto keepTimbre = rebuild.getToggleState() ? timbre : nullptr;
            worker = std::thread ([j, v, a, s, mono, cf, conf10, keepTimbre, kind, t0, t1, pat]() mutable
            {
                s.patches = pat != nullptr ? pat.get() : nullptr;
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

        void renderTake() { if (! working() && hasResult()) startRender (2); }

        // the check: the render measured (false notes, crackles, robot steps), on the worker
        void startCheck()
        {
            if (job != nullptr || matchedPreview.getNumSamples() == 0) return;
            job = std::make_shared<Job>();
            job->kind = 5;
            auto j = job; auto v = vocal;
            mv::Signal r; r.sampleRate = vocal->rate;
            r.samples.assign (matchedPreview.getReadPointer (0), matchedPreview.getReadPointer (0) + matchedPreview.getNumSamples());
            const double tuning = an.tuningCents;
            worker = std::thread ([j, v, r = std::move (r), tuning]
            {
                j->check = mv::checkMatch (v->mono, r, tuning, [j] (double x) { j->progress = x; return ! j->cancel.load(); });
                j->done = true;
            });
            startTimerHz (30);
            enableButtons();
            repaint();
        }

        // Stop: the analysis or the check is cancelled; a render in work is let finish (it cannot be cut) and not followed
        void stopWork()
        {
            if (job != nullptr && (job->kind == 0 || job->kind == 5))
            {
                job->cancel = true;
                if (worker.joinable()) worker.join();
                const bool wasAnalysis = job->kind == 0;
                job = nullptr;
                if (wasAnalysis) { an = {}; forgetReference(); message = "Stopped - pick the reference again to start"; }
                else message = "Stopped - the voice was not checked";
            }
            else message = "Stopped - the render in work is let finish";
            autoFlow = false; autoDue = 0;
            enableButtons(); repaint();
        }

        // "Open in Melodyne - to fix by hand": the take is rendered as a new take, then the app opens it in Melodyne and marks the places
        void openInMelodyne()
        {
            if (working() || ! hasResult() || ! onMelodyne) return;
            melodyneAfter = true;
            startRender (2);
        }

        // ------------------------------------------------------------------ playing
        void togglePlay()
        {
            if (playerOn) { playPos = std::max (0.0, nowPos()); stopPlayer(); return; }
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
        // where it plays now (seconds into the clip)
        double nowPos() const { return ! playerOn ? playPos : songOn ? (songPos ? songPos() : -1.0) : transport.getCurrentPosition(); }
        void jumpTo (double at)
        {
            at = std::clamp (at, 0.0, std::max (0.0, vocal->length - 0.05));
            playPos = at;
            if (! playerOn) { repaint(); return; }
            if (! songOn && ! withSong.getToggleState()) { transport.setPosition (at); return; }
            if (playingWhich == 0) playOriginal (at); else play (matchedPreview, 1, at);
        }
        // the next (or the last) place the check marked, heard from one second before it
        void jumpToMark (int dir)
        {
            if (working() || ! haveCheck || check.marks.empty()) return;
            const double from = std::max (0.0, nowPos()) + 1.0;            // (a jump goes 1 s before the mark: that one is the current one)
            const mv::CheckMark* best = nullptr;
            for (auto& m : check.marks)
                if (dir > 0 ? m.time > from + 0.02 : m.time < from - 0.5)
                    if (best == nullptr || (dir > 0 ? m.time < best->time : m.time > best->time)) best = &m;
            if (best != nullptr) jumpTo (best->time - 1.0);
        }
        void sourceChanged()
        {
            if (! playerOn) { repaint(); return; }
            const double at = std::max (0.0, nowPos());
            if (srcBtn[0].getToggleState()) playOriginal (at);
            else if (previewStale || matchedPreview.getNumSamples() == 0) { stopPlayer(); playPos = at; playWhenReady = true; pendingFull = true; pumpWork(); }
            else play (matchedPreview, 1, at);
        }
        void play (const AudioBuffer<float>& b, int which, double at)
        {
            stopPlayer();
            if (b.getNumSamples() == 0) return;
            if (withSong.getToggleState() && onSongPlay && songPos)
            {
                auto st = std::make_shared<AudioBuffer<float>> (2, b.getNumSamples());
                for (int ch = 0; ch < 2; ++ch) st->copyFrom (ch, 0, b, std::min (ch, b.getNumChannels() - 1), 0, b.getNumSamples());
                playerOn = songOn = true; playingWhich = which;
                onSongPlay (st, vocal->rate, std::clamp (at, 0.0, std::max (0.0, vocal->length - 0.01)));
                startTimerHz (30);
                return;
            }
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
            if (songOn) { songOn = playerOn = false; if (onSongStop) onSongStop(); }
            if (playerOn) { transport.stop(); engine.getDeviceManager().deviceManager.removeAudioCallback (&player); player.setSource (nullptr); playerOn = false; }
            transport.setSource (nullptr);
            previewSrc.reset();
            playingWhich = -1;
            playBtn.playing = false; playBtn.repaint();
        }
        bool keyPressed (const KeyPress& k) override
        {
            if (k == KeyPress::spaceKey) { togglePlay(); return true; }
            if (k == KeyPress::rightKey) { jumpToMark (1); return true; }
            if (k == KeyPress::leftKey) { jumpToMark (-1); return true; }
            return false;
        }
        // (2026-12-26, tools-66) a click on the overview: from there; on a marked place: from one second before it
        void mouseDown (const MouseEvent& e) override
        {
            if (! stripR.contains (e.getPosition()) || working() || ! hasResult() || plotR.getWidth() < 10) return;
            auto xOf = [this] (double t) { return (float) plotR.getX() + (float) (t / std::max (0.1, vocal->length)) * (float) plotR.getWidth(); };
            double at = (e.position.x - (float) plotR.getX()) / (double) plotR.getWidth() * vocal->length;
            if (haveCheck && e.position.y > (float) stripR.getBottom() - 34.0f)
            {
                float best = 7.0f;
                for (auto& m : check.marks) if (const float d = std::abs (xOf (m.time) - e.position.x); d < best) { best = d; at = m.time - 1.0; }
            }
            jumpTo (at);
        }
        void mouseMove (const MouseEvent& e) override
        {
            setMouseCursor (stripR.contains (e.getPosition()) && ! working() && hasResult() ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
        }

        // ------------------------------------------------------------------ what the AI is doing now (the stages)
        static constexpr int numStages = 6;
        static const char* stageTitle (int i)
        {
            static const char* t[numStages] = { "Listening to both voices", "Lining the take up", "Notes and key", "Deciding each note", "Rebuilding the voice", "Checking the result" };
            return t[i];
        }
        static const char* stageDoes (int i)
        {
            static const char* t[numStages] = { "the pitch and the voice of both singers", "your words against the reference's, in time", "every sung note, and the song's key",
                                                "tune it, keep it, or leave it as a harmony", "a new sound from your own timbre", "false notes, crackles, robot-like steps" };
            return t[i];
        }
        bool working() const { return autoFlow || (job != nullptr && job->kind == 0); }
        static double nowSec() { return Time::getMillisecondCounterHiRes() * 0.001; }

        // the stage in work (0..5), 6 = all done, -1 = nothing yet; frac: its progress (-1 = not measurable)
        int stageNow (double& frac) const
        {
            frac = -1.0;
            if (job != nullptr && job->kind == 0)
            {
                // (2026-12-26, tools-33) the step the job says it is in; lining up and the notes have no measurable progress
                const int s = job->stage.load();
                if (s == 0) frac = std::clamp (job->progress.load() / std::max (0.01, job->listenEnd.load()), 0.0, 1.0);
                return s;
            }
            if (autoFlow)
            {
                if (job != nullptr && job->kind == 5) { frac = job->progress.load(); return 5; }
                return 4;
            }
            return hasResult() ? 6 : -1;
        }
        double overallProgress() const
        {
            double f; const int s = stageNow (f);
            if (s < 0) return 0.0;
            return s >= numStages ? 1.0 : (s + std::max (0.0, f)) / (double) numStages;
        }

        String stageDone (int i) const
        {
            const auto dot = String (CharPointer_UTF8 (" \xc2\xb7 "));
            int c[5] = {}; for (auto& n : an.notes) ++c[(int) n.decision];
            switch (i)
            {
                case 0: return String ((int) an.user.frames.size()) + " frames of your voice" + (neuralPitch ? dot + "AI pitch" : String());
                case 1: return an.timingAvailable() ? String ("your take follows the reference in time") : String ("lined up by the sound");
                case 2: return String ((int) an.notes.size()) + " notes" + dot + an.keyName();
                case 3: return String (c[0]) + " tuned" + dot + String (c[1]) + " kept" + (c[2] > 0 ? dot + String (c[2]) + " harmony" : String());
                case 4: return rebuiltPlaces > 0 && rebuild.getToggleState() ? String (rebuiltPlaces) + " places rebuilt from your own voice" : String ("the voice is sung again, still yours");
                default: return haveCheck ? String (check.marks.size()) + " places to look at" : String ("not checked");
            }
        }

        // what the AI notes feed says (real decisions, in time order, shown one after another)
        void feedPush (const String& s) { feed.add (s); }
        static String noteLine (const mv::MatchNote& n)
        {
            const double d = n.targetCents - n.userCents;
            String what;
            switch (n.decision)
            {
                case mv::MatchDecision::tuned:   what = "tuned " + String (d >= 0 ? "+" : "") + String (roundToInt (d)) + " c"; break;
                case mv::MatchDecision::kept:    what = "your own note, kept"; break;
                case mv::MatchDecision::harmony: what = "harmony line"; break;
                case mv::MatchDecision::inTune:  what = "already in tune"; break;
                default:                         what = "no reference"; break;
            }
            return timeText (n.note.start, true) + "   " + noteName (n.userCents) + (std::abs (d) >= 50 ? String (CharPointer_UTF8 (" \xe2\x86\x92 ")) + noteName (n.targetCents) : String ("  ")) + "   " + what;
        }

        // ------------------------------------------------------------------ the overview strip's curves
        void buildCurves()
        {
            curveUser.clear(); curveRef.clear(); curveMatch.clear();
            if (! hasResult() || plotR.getWidth() < 10) return;
            std::vector<double> v;
            for (auto& f : an.user.frames) if (f.voiced) v.push_back (f.cents);
            if (v.size() < 10) return;
            std::sort (v.begin(), v.end());
            lo = v[v.size() / 50] - 160.0; hi = v[v.size() - 1 - v.size() / 50] + 160.0;
            if (hi - lo < 800) { const double c = (lo + hi) / 2; lo = c - 400; hi = c + 400; }
            const double hop = an.user.hopSeconds;
            const size_t n = an.user.frames.size();
            const size_t stride = std::max<size_t> (1, (size_t) std::floor ((double) n / std::max (1, plotR.getWidth())));
            auto X = [&] (size_t k) { return (float) plotR.getX() + (float) ((double) k * hop / std::max (0.1, vocal->length)) * (float) plotR.getWidth(); };
            auto Y = [&] (double c) { return (float) plotR.getBottom() - (float) ((std::clamp (c, lo, hi) - lo) / (hi - lo)) * (float) plotR.getHeight(); };
            bool p0 = false, p1 = false, p2 = false;
            for (size_t k = 0; k < n; k += stride)
            {
                const auto& f = an.user.frames[k];
                if (f.voiced)
                {
                    const float x = X (k);
                    if (! p0) curveUser.startNewSubPath (x, Y (f.cents)); else curveUser.lineTo (x, Y (f.cents));
                    p0 = true;
                    const double sh = k < editCache.shiftCents.size() ? editCache.shiftCents[k] : 0.0;
                    if (! p2) curveMatch.startNewSubPath (x, Y (f.cents + sh)); else curveMatch.lineTo (x, Y (f.cents + sh));
                    p2 = true;
                }
                else { p0 = false; p2 = false; }
                const long rk = std::lround (an.refFrameOfUser.empty() ? (double) k : an.refFrameOfUser[k]);
                const bool rv = rk >= 0 && rk < (long) an.ref.frames.size() && an.ref.frames[(size_t) rk].voiced;
                if (rv)
                {
                    const float x = X (k), y = Y (an.ref.frames[(size_t) rk].cents + an.octaveCents);
                    if (! p1) curveRef.startNewSubPath (x, y); else curveRef.lineTo (x, y);
                    p1 = true;
                }
                else p1 = false;
            }
        }

        // ------------------------------------------------------------------ drawing
        static Colour markColour (mv::CheckMark::Kind k) { return k == mv::CheckMark::robot ? C::magenta : k == mv::CheckMark::crackle ? C::blue : C::violet; }

        void card (Graphics& g, Rectangle<int> r, bool top = true)
        {
            auto f = r.toFloat();
            g.setColour (C::panel); g.fillRoundedRectangle (f, 12.0f);
            g.setColour (C::line); g.drawRoundedRectangle (f, 12.0f, 1.0f);
            if (top) { g.setGradientFill (ColourGradient (C::violet, f.getX() + 14, 0, C::cyan, f.getRight() - 14, 0, false)); g.fillRect (f.getX() + 14, f.getY(), f.getWidth() - 28, 2.0f); }
        }
        void heading (Graphics& g, Rectangle<int> r, const String& t, bool ai)
        {
            g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
            String spaced; for (int i = 0; i < t.length(); ++i) spaced << t[i] << (i + 1 < t.length() ? " " : "");
            const int w = GlyphArrangement::getStringWidthInt (FontOptions (10.5f, Font::bold), spaced);
            g.drawText (spaced, r.getX() + 16, r.getY() + 12, w + 4, 14, Justification::left);
            if (ai) aiTag (g, Rectangle<float> ((float) r.getX() + 24 + (float) w, (float) r.getY() + 11, 22, 15));
        }

        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff1d1d1d));
            auto box = [&] (Rectangle<int> r) { g.setColour (Colour (0xff262626)); g.fillRoundedRectangle (r.toFloat(), 9.0f); };
            box (vocalR); box (refR); box (keyR);
            g.setColour (C::text3); g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("YOUR VOCAL", vocalR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.drawText ("REFERENCE", refR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.drawText ("SONG KEY", keyR.reduced (12, 8).removeFromTop (12), Justification::left);
            g.setColour (C::text); g.setFont (FontOptions (13.5f, Font::bold));
            auto vr = vocalR.reduced (12, 8); vr.removeFromTop (16);
            g.drawText (vocal->clipName, vr.removeFromTop (18), Justification::left);
            g.setColour (vocal->note.isNotEmpty() ? C::text : C::text3); g.setFont (FontOptions (11.5f));
            if (vocal->note.isNotEmpty()) g.drawText (vocal->note, vr, Justification::left);
            else g.drawText (vocal->trackName + String (CharPointer_UTF8 (" \xc2\xb7 ")) + timeText (vocal->editStart) + String (CharPointer_UTF8 (" \xe2\x80\x93 "))
                        + timeText (vocal->editStart + vocal->length), vr, Justification::left);
            // the song's key and where it came from
            {
                auto kr = keyR.reduced (12, 8); kr.removeFromTop (16);
                g.setColour (C::text); g.setFont (FontOptions (13.5f, Font::bold));
                g.drawText (hasResult() ? an.keyName() : String (CharPointer_UTF8 ("\xe2\x80\x94")), kr.removeFromTop (18), Justification::left);
                g.setColour (C::text3); g.setFont (FontOptions (11.5f));
                const double tune = std::remainder (an.tuningCents, 100.0);
                String sub = ! hasResult() ? String() : an.keyFromVocal ? (an.keyFromSong ? "from the backing track (Max Guide)" : "found on the voice") : "from the reference";
                if (hasResult() && std::abs (tune) >= 3) sub << String (CharPointer_UTF8 (" \xc2\xb7 tuned ")) << (tune >= 0 ? "+" : "") << roundToInt (tune) << " c";
                if (hasResult() && an.octaveCents - an.keyShiftCents != 0) sub << String (CharPointer_UTF8 (" \xc2\xb7 you sing an octave ")) << (an.octaveCents - an.keyShiftCents > 0 ? "higher" : "lower");
                g.drawText (sub, kr, Justification::left);
            }
            paintTransport (g);
            paintStrip (g);
            paintStages (g);
            paintControls (g);
            paintResult (g);
            paintFooter (g);
        }

        void paintTransport (Graphics& g)
        {
            auto r = transportR;
            const int cy = r.getCentreY();
            g.setColour (Colour (0xff161616)); g.fillRoundedRectangle (r.toFloat(), 12.0f);
            g.setColour (C::line); g.drawRoundedRectangle (r.toFloat(), 12.0f, 1.0f);
            const double t = std::max (0.0, nowPos());
            g.setColour (C::text); g.setFont (FontOptions (15.0f, Font::bold));
            const int tx = stopBtn.getRight() + 14;
            g.drawText (timeText (t, true), tx, cy - 10, 80, 20, Justification::left);
            g.setColour (C::text2); g.setFont (FontOptions (11.5f));
            g.drawText ("/ " + timeText (vocal->length, true), tx + 74, cy - 9, 80, 18, Justification::left);
            auto chip = Rectangle<float> ((float) srcBtn[1].getRight() + 14, (float) cy - 13, 210, 26);
            g.setGradientFill (ColourGradient (Colour (0xff0b63b5), chip.getX(), 0, Colour (0xff0b63b5), chip.getRight(), 0, false));
            g.fillRoundedRectangle (chip, 13.0f);
            spark (g, chip.getX() + 15, chip.getCentreY(), 6.5f, Colours::white);
            g.setColour (Colours::white); g.setFont (FontOptions (12.0f, Font::bold));
            g.drawText ("AI match", chip.withTrimmedLeft (28).toNearestInt(), Justification::centredLeft);
            g.setFont (FontOptions (12.0f));
            g.drawText (String (CharPointer_UTF8 ("pitch \xc2\xb7 timbre \xc2\xb7 feel")), chip.withTrimmedLeft (90).toNearestInt(), Justification::centredLeft);
            g.setColour (C::text3); g.setFont (FontOptions (11.5f));
            g.drawText (working() ? String ("listening is off while the AI works") : String (CharPointer_UTF8 ("Space: play / stop \xc2\xb7 click the picture to jump \xc2\xb7 \xe2\x86\x90 \xe2\x86\x92 the marked places")), r.withTrimmedRight (16), Justification::centredRight);
        }

        // the overview: both voices and the result as curves. While the AI works it is alive (a net of nodes lit by the
        // beam, the beam itself, sparks, shock waves at every new stage); when it is done it carries the places to look at.
        void paintStrip (Graphics& g)
        {
            const auto r = stripR.toFloat();
            const bool wk = working();
            const double t = nowSec();
            const double prog = overallProgress();
            Path clipP; clipP.addRoundedRectangle (r, 12.0f);
            g.setColour (Colour (0xff0c0c0c)); g.fillRoundedRectangle (r, 12.0f);
            g.saveState();
            g.reduceClipRegion (clipP, {});
            // the aurora
            {
                const float a = wk ? 0.34f : 0.10f;
                const Colour cs[3] = { C::violet, C::cyan, C::magenta };
                for (int i = 0; i < 3; ++i)
                {
                    const float cx = r.getX() + r.getWidth() * (0.5f + 0.42f * (float) std::sin (t * (0.35 + 0.17 * i) + i * 2.1));
                    const float cy = r.getCentreY() + r.getHeight() * 0.25f * (float) std::sin (t * (0.5 + 0.11 * i) + i);
                    g.setGradientFill (ColourGradient (cs[i].withAlpha (a), cx, cy, cs[i].withAlpha (0.0f), cx + r.getWidth() * 0.32f, cy, true));
                    g.fillRect (r);
                }
            }
            const float beamX = beamPos();
            // the neural net
            if (wk)
            {
                for (size_t e = 0; e < netEdges.size(); ++e)
                {
                    const auto a = netNodes[(size_t) netEdges[e].first], b = netNodes[(size_t) netEdges[e].second];
                    const float ax = r.getX() + a.x * r.getWidth(), ay = r.getY() + a.y * r.getHeight(), bx = r.getX() + b.x * r.getWidth(), by = r.getY() + b.y * r.getHeight();
                    const float near = std::max (0.0f, 1.0f - std::abs (ax - beamX) / 140.0f);
                    g.setColour (C::cyan.withAlpha (0.05f + 0.55f * near * near));
                    g.drawLine (ax, ay, bx, by, 0.8f + near);
                }
                for (size_t i = 0; i < netNodes.size(); ++i)
                {
                    const float x = r.getX() + netNodes[i].x * r.getWidth(), y = r.getY() + netNodes[i].y * r.getHeight();
                    const float near = std::max (0.0f, 1.0f - std::abs (x - beamX) / 140.0f);
                    const float pulse = 0.5f + 0.5f * (float) std::sin (t * 3.0 + (double) i);
                    g.setColour (C::violet.interpolatedWith (C::cyan, near).withAlpha (0.25f + 0.6f * near + 0.15f * pulse));
                    g.fillEllipse (x - 2.5f - 2.5f * near, y - 2.5f - 2.5f * near, 5.0f + 5.0f * near, 5.0f + 5.0f * near);
                }
            }
            // the curves
            const float revealUser = wk ? (stageIsAnalysis() ? beamX : r.getRight()) : r.getRight();
            const float revealMatch = wk ? (stageIsAnalysis() ? r.getX() : beamX) : r.getRight();
            auto strokeClipped = [&] (const Path& p, float xMax, PathStrokeType st, Colour c, bool dashed)
            {
                if (p.isEmpty() || xMax <= r.getX()) return;
                g.saveState();
                g.reduceClipRegion (Rectangle<int> ((int) r.getX(), (int) r.getY(), (int) std::ceil (xMax - r.getX()), (int) r.getHeight()));
                g.setColour (c);
                if (dashed) { Path d; const float dl[] = { 5.0f, 5.0f }; st.createDashedStroke (d, p, dl, 2); g.fillPath (d); }
                else g.strokePath (p, st);
                g.restoreState();
            };
            if (hasResult())
            {
                strokeClipped (curveRef, revealUser, PathStrokeType (1.8f), Colour (0xff6c6c6c), true);
                strokeClipped (curveUser, revealUser, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded), Colours::white.withAlpha (wk ? 0.55f : 0.45f), false);
                if (! curveMatch.isEmpty())
                {
                    g.saveState();
                    g.reduceClipRegion (Rectangle<int> ((int) r.getX(), (int) r.getY(), (int) std::ceil (std::max (1.0f, revealMatch - r.getX())), (int) r.getHeight()));
                    g.setGradientFill (ColourGradient (C::violet, r.getX(), 0, C::cyan, r.getRight(), 0, false));
                    g.strokePath (curveMatch, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
                    g.restoreState();
                }
            }
            if (wk)
            {
                // the beam
                g.setGradientFill (ColourGradient (C::cyan.withAlpha (0.0f), beamX - 60, 0, C::cyan.withAlpha (0.28f), beamX, 0, false));
                g.fillRect (beamX - 60, r.getY(), 60.0f, r.getHeight());
                g.setColour (Colours::white.withAlpha (0.9f)); g.fillRect (beamX - 1.0f, r.getY(), 2.0f, r.getHeight());
                for (auto& w : waves)
                {
                    g.setColour (C::violet.withAlpha (std::max (0.0f, 0.55f * (1.0f - w.r / 420.0f))));
                    g.drawEllipse (w.x - w.r, r.getCentreY() - w.r * 0.5f, w.r * 2.0f, w.r, 2.0f);
                }
                for (auto& p : particles)
                {
                    g.setColour (p.c.withAlpha (std::clamp (p.life, 0.0f, 1.0f)));
                    g.fillEllipse (p.x - 1.8f, p.y - 1.8f, 3.6f, 3.6f);
                }
                // the banner
                const float pulse = 0.75f + 0.25f * (float) std::sin (t * 4.0);
                g.setColour (Colours::white.withAlpha (pulse)); g.setFont (FontOptions (17.0f, Font::bold));
                const String ban ("A I   I S   R E B U I L D I N G   Y O U R   V O I C E");
                g.drawText (ban, stripR.withHeight (34).withTrimmedLeft (22), Justification::centredLeft);
                double f; const int s = stageNow (f);
                g.setColour (C::cyan); g.setFont (FontOptions (12.0f, Font::bold));
                if (s >= 0 && s < numStages) g.drawText (String (s + 1) + " / 6   " + String (stageTitle (s)) + (f >= 0 ? "   " + String (roundToInt (f * 100)) + " %" : String (CharPointer_UTF8 ("\xe2\x80\xa6"))),
                                                        stripR.withTrimmedTop (30).withHeight (20).withTrimmedLeft (22), Justification::centredLeft);
                // the HUD: a ring with the whole work's share, and three real counters
                {
                    const float cx = r.getRight() - 64, cy = r.getY() + 62, rr = 34.0f;
                    Path bg; bg.addCentredArc (cx, cy, rr, rr, 0.0f, 0.0f, MathConstants<float>::twoPi, true);
                    g.setColour (Colour (0xff282828)); g.strokePath (bg, PathStrokeType (5.0f));
                    Path arc; arc.addCentredArc (cx, cy, rr, rr, 0.0f, 0.0f, (float) prog * MathConstants<float>::twoPi, true);
                    g.setGradientFill (ColourGradient (C::violet, cx - rr, cy, C::cyan, cx + rr, cy, false));
                    g.strokePath (arc, PathStrokeType (5.0f, PathStrokeType::curved, PathStrokeType::rounded));
                    g.setColour (Colours::white); g.setFont (FontOptions (16.0f, Font::bold));
                    g.drawText (String (roundToInt (prog * 100)) + "%", Rectangle<float> (cx - 30, cy - 10, 60, 20), Justification::centred);
                    g.setFont (FontOptions (10.5f, Font::bold));
                    auto stat = [&] (int row, const String& k, const String& v)
                    {
                        g.setColour (C::text3); g.drawText (k, Rectangle<float> (cx - 156, cy - 26 + (float) row * 17, 76, 15), Justification::centredRight);
                        g.setColour (C::cyan); g.drawText (v, Rectangle<float> (cx - 154 + 80, cy - 26 + (float) row * 17, 70, 15), Justification::centredLeft);
                    };
                    stat (0, "LENGTH", timeText (vocal->length));
                    stat (1, "NOTES", hasResult() ? String ((int) an.notes.size()) : String (CharPointer_UTF8 ("\xe2\x80\x94")));
                    stat (2, "TIME", timeText (nowSec() - workStart));
                }
            }
            else if (hasResult())
            {
                // the result: the places to look at, as ticks along the bottom
                const float y1 = r.getBottom() - 8.0f, y0 = y1 - 18.0f;
                g.setColour (Colour (0xff161616)); g.fillRect (r.getX(), y0 - 4, r.getWidth(), r.getBottom() - y0 + 4);
                if (haveCheck)
                {
                    for (auto& m : check.marks)
                    {
                        const float x = (float) plotR.getX() + (float) (m.time / std::max (0.1, vocal->length)) * (float) plotR.getWidth();
                        g.setColour (markColour (m.kind).withAlpha (0.9f)); g.fillRect (x - 1.0f, y0, 2.0f, y1 - y0);
                        g.fillEllipse (x - 3.0f, y0 - 3.0f, 6.0f, 6.0f);
                    }
                    int k[3] = {};
                    for (auto& m : check.marks) ++k[(int) m.kind];
                    String s;
                    g.setFont (FontOptions (11.5f));
                    float x = r.getRight() - 16.0f;
                    const String labels[3] = { "false note", "crackle", "robot-like step" };
                    for (int i = 2; i >= 0; --i)
                    {
                        const String t2 = String (k[i]) + " " + labels[i] + (k[i] == 1 ? "" : "s");
                        const int w = GlyphArrangement::getStringWidthInt (FontOptions (11.5f), t2);
                        g.setColour (C::text2); g.drawText (t2, Rectangle<float> (x - (float) w, r.getY() + 10, (float) w, 16), Justification::centredRight);
                        g.setColour (markColour ((mv::CheckMark::Kind) i)); g.fillEllipse (x - (float) w - 14, r.getY() + 14, 8, 8);
                        x -= (float) w + 30;
                    }
                }
                g.setColour (C::text); g.setFont (FontOptions (13.0f, Font::bold));
                g.drawText (haveCheck ? "Done. The AI checked its own work - these are the places to look at." : "Done.", stripR.withHeight (34).withTrimmedLeft (22), Justification::centredLeft);
                // the playhead
                const float px = (float) plotR.getX() + (float) (std::max (0.0, nowPos()) / std::max (0.1, vocal->length)) * (float) plotR.getWidth();
                g.setColour (Colours::white.withAlpha (0.85f)); g.fillRect (px - 0.5f, r.getY() + 36, 1.5f, r.getHeight() - 36);
            }
            else
            {
                g.setColour (C::text3); g.setFont (FontOptions (13.0f));
                g.drawText (message.isNotEmpty() ? message : String ("Pick the reference vocal above - the AI starts at once"), stripR, Justification::centred);
            }
            g.restoreState();
            // the rim
            {
                const float k = wk ? 0.5f + 0.5f * (float) std::sin (t * 2.0) : 0.0f;
                g.setGradientFill (ColourGradient (C::violet.interpolatedWith (C::magenta, k), r.getX(), 0, C::cyan.interpolatedWith (C::violet, k), r.getRight(), 0, false));
                g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, wk ? 2.0f : 1.2f);
            }
        }
        bool stageIsAnalysis() const { return job != nullptr && job->kind == 0; }
        float beamPos() const
        {
            const auto r = stripR.toFloat();
            if (stageIsAnalysis()) return r.getX() + r.getWidth() * (float) std::clamp (job->progress.load(), 0.0, 1.0);
            // the render has no measurable progress: the beam sweeps over the voice again and again
            double f; const int s = stageNow (f);
            if (s == 5 && f >= 0) return r.getX() + r.getWidth() * (float) f;
            return r.getX() + r.getWidth() * (float) std::fmod ((nowSec() - workStart) * 0.22, 1.0);
        }

        void paintStages (Graphics& g)
        {
            card (g, stagesR);
            heading (g, stagesR, "WHAT THE AI IS DOING", true);
            double f; const int now = stageNow (f);
            const double t = nowSec();
            const int rowH = (stagesR.getHeight() - 46) / numStages;
            for (int i = 0; i < numStages; ++i)
            {
                auto row = Rectangle<int> (stagesR.getX() + 16, stagesR.getY() + 40 + i * rowH, stagesR.getWidth() - 32, rowH);
                const bool done = now > i, act = now == i;
                const float cx = (float) row.getX() + 15, cy = (float) row.getY() + 21;
                if (i + 1 < numStages) { g.setColour (done ? C::green.withAlpha (0.5f) : C::line); g.fillRect (cx - 0.5f, cy + 15, 1.5f, (float) rowH - 30); }
                if (done)
                {
                    g.setColour (C::green); g.fillEllipse (cx - 13, cy - 13, 26, 26);
                    Path ck; ck.startNewSubPath (cx - 6, cy); ck.lineTo (cx - 1.5f, cy + 5); ck.lineTo (cx + 7, cy - 5);
                    g.setColour (Colours::white); g.strokePath (ck, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
                }
                else if (act)
                {
                    g.setColour (C::violet.withAlpha (0.25f)); g.fillEllipse (cx - 16, cy - 16, 32, 32);
                    Path arc; arc.addCentredArc (cx, cy, 12.0f, 12.0f, 0.0f, (float) t * 4.0f, (float) t * 4.0f + 4.2f, true);
                    g.setGradientFill (ColourGradient (C::violet, cx - 12, cy, C::cyan, cx + 12, cy, false));
                    g.strokePath (arc, PathStrokeType (3.2f, PathStrokeType::curved, PathStrokeType::rounded));
                }
                else
                {
                    g.setColour (C::line); g.drawEllipse (cx - 12, cy - 12, 24, 24, 1.6f);
                    g.setColour (C::text3); g.setFont (FontOptions (11.5f, Font::bold)); g.drawText (String (i + 1), Rectangle<float> (cx - 12, cy - 12, 24, 24), Justification::centred);
                }
                auto tx = row.withTrimmedLeft (44);
                g.setColour (act ? Colours::white : done ? C::text : C::text3); g.setFont (FontOptions (14.0f, Font::bold));
                g.drawText (stageTitle (i), tx.getX(), row.getY() + 6, tx.getWidth() - 70, 18, Justification::left);
                g.setFont (FontOptions (11.5f));
                const String sub = act ? String (stageDoes (i)) + (f >= 0 ? String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (roundToInt (f * 100)) + " %" : String (CharPointer_UTF8 ("\xe2\x80\xa6")))
                                       : done ? stageDone (i) : String (stageDoes (i));
                g.setColour (act ? C::cyan : done ? C::text2 : C::text3);
                g.drawText (sub, tx.getX(), row.getY() + 26, tx.getWidth() - 4, 16, Justification::left);
                if (act)
                {
                    auto bar = Rectangle<float> ((float) tx.getX(), (float) row.getY() + 46, (float) tx.getWidth() - 4, 4.0f);
                    g.setColour (Colour (0xff1b1b1b)); g.fillRoundedRectangle (bar, 2.0f);
                    g.setGradientFill (ColourGradient (C::violet, bar.getX(), 0, C::cyan, bar.getRight(), 0, false));
                    if (f >= 0) g.fillRoundedRectangle (bar.withWidth (std::max (4.0f, bar.getWidth() * (float) f)), 2.0f);
                    else
                    {
                        const float ph = (float) std::fmod (t * 0.9, 1.0), w = bar.getWidth() * 0.28f;
                        g.fillRoundedRectangle (bar.withX (bar.getX() + (bar.getWidth() - w) * ph).withWidth (w), 2.0f);
                    }
                }
                if (done || ! (act || done))
                {
                    g.setColour (done ? C::green : C::text3); g.setFont (FontOptions (10.5f, Font::bold));
                    if (done) g.drawText ("DONE", tx.getRight() - 62, row.getY() + 8, 58, 14, Justification::right);
                }
            }
        }

        void paintControls (Graphics& g)
        {
            card (g, ctrlR);
            const bool locked = working();
            heading (g, ctrlR, "SETTINGS", false);
            g.setColour (C::text3); g.setFont (FontOptions (11.0f));
            g.drawText (locked ? "locked while the AI works" : hasResult() ? "a change makes the AI do the last two stages again" : String(), ctrlR.getX() + 110, ctrlR.getY() + 10, ctrlR.getWidth() - 130, 18, Justification::left);
            auto knobText = [&] (Slider& s, const String& value, const String& name, const String& sub)
            {
                auto b = s.getBounds();
                g.setColour (C::text.withAlpha (locked ? 0.5f : 1.0f)); g.setFont (FontOptions (13.0f, Font::bold));
                g.drawText (value, b.withSizeKeepingCentre (b.getWidth(), 18), Justification::centred);
                g.setColour (Colour (0xffd3d3d3).withAlpha (locked ? 0.5f : 1.0f)); g.setFont (FontOptions (12.0f));
                g.drawText (name, b.getX() - 20, b.getBottom() + 2, b.getWidth() + 40, 15, Justification::centred);
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (sub, b.getX() - 24, b.getBottom() + 17, b.getWidth() + 48, 13, Justification::centred);
            };
            knobText (howFar, String (roundToInt (howFar.getValue() * 100)) + " %", "How far", "onto the note");
            knobText (steady, String (roundToInt (steady.getValue() * 100)) + " %", "Steady", "drift out");
            knobText (nola, String (roundToInt (nola.getValue() * 100)) + " %", "Nola", hasResult() ? String ((int) an.ornamentSpans.size()) + " places" : String ("ornaments"));
            knobText (feel, String (roundToInt (feel.getValue() * 100)) + " %", "Feel", "vibrato " + String (roundToInt (43.0 * feel.getValue())) + " %");
            g.setColour (Colour (0xffd3d3d3)); g.setFont (FontOptions (12.0f));
            g.drawText ("Timing", timingBtn[0].getX(), timingBtn[0].getY() - 19, 120, 16, Justification::left);
            g.drawText ("Your own way", wayBtn[0].getX(), wayBtn[0].getY() - 19, 120, 16, Justification::left);
            if (! NeuralModels::haveContentVec())
            {
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText ("needs contentvec_l9.onnx", rebuild.getX() + 44, rebuild.getBottom() - 4, 200, 12, Justification::left);
            }
        }

        void paintResult (Graphics& g)
        {
            card (g, resultR);
            if (working())
            {
                heading (g, resultR, "AI NOTES", true);
                g.setColour (C::cyan); g.setFont (FontOptions (10.5f, Font::bold));
                g.drawText ("LIVE", resultR.getRight() - 60, resultR.getY() + 12, 44, 14, Justification::right);
                const int lineH = 19, maxLines = (resultR.getHeight() - 44) / lineH;
                const int total = feed.size();
                for (int i = 0; i < std::min (total, maxLines); ++i)
                {
                    const int idx = total - 1 - i;
                    const float a = i == 0 ? 1.0f : std::max (0.25f, 1.0f - 0.1f * (float) i);
                    g.setColour ((i == 0 ? C::cyan : C::text2).withAlpha (a)); g.setFont (FontOptions (12.0f, i == 0 ? Font::bold : Font::plain).withName (Font::getDefaultMonospacedFontName()));
                    g.drawText (feed[idx], resultR.getX() + 18, resultR.getY() + 36 + (maxLines - 1 - i) * lineH, resultR.getWidth() - 36, lineH, Justification::left);
                }
                return;
            }
            if (! hasResult())
            {
                g.setColour (C::text3); g.setFont (FontOptions (13.0f));
                g.drawText (message.isNotEmpty() ? message : String ("The result appears here"), resultR, Justification::centred);
                return;
            }
            heading (g, resultR, "RESULT", true);
            struct Tile { String big, name, sub; Colour c; };
            int tuned = 0; for (auto& n : an.notes) if (n.decision == mv::MatchDecision::tuned) ++tuned;
            const double mins = std::max (0.05, vocal->length / 60.0);
            int moved = 0; for (auto& a : anchors) if (std::abs (a.to - a.from) > 0.002) ++moved;
            const String dash (CharPointer_UTF8 ("\xe2\x80\x94"));
            const Tile tiles[6] = {
                { haveCheck ? String (check.falshShare * 100.0, 1) + " %" : dash, "False notes left", haveCheck ? (firstCheck.ok && repairRound > 0 ? "was " + String (firstCheck.falshShare * 100.0, 1) + " % before the AI's own fixing" : String (check.falshStretches) + " of " + String (check.steadyStretches) + " held stretches off the scale") : String ("not checked"), C::violet },
                { String (tuned), "Notes tuned", "of " + String ((int) an.notes.size()), C::green },
                { haveCheck ? String (check.crackles) : dash, "Crackles", haveCheck ? (firstCheck.ok && repairRound > 0 ? "was " + String (firstCheck.crackles) + " before the AI's own fixing" : String (check.crackles / mins, 1) + " per minute") : String ("not checked"), C::blue },
                { haveCheck ? String (check.robots) : dash, "Robot-like steps", haveCheck ? "of " + String (check.steps) + " note-to-note steps" : String ("not checked"), C::magenta },
                { String ((int) an.ornamentSpans.size()), "Melismas", "taken from the reference", C::cyan },
                { settings.timing == 0 ? String ("kept") : String (moved), "Timing", settings.timing == 0 ? String ("your own") : "note starts moved", C::grey.brighter (0.3f) } };
            const int gap = 10, tw = (resultR.getWidth() - 32 - 2 * gap) / 3, th = 58;
            for (int i = 0; i < 6; ++i)
            {
                auto tr = Rectangle<float> ((float) resultR.getX() + 16 + (float) (i % 3) * (float) (tw + gap), (float) resultR.getY() + 36 + (float) (i / 3) * (float) (th + gap), (float) tw, (float) th);
                g.setColour (Colour (0xff151515)); g.fillRoundedRectangle (tr, 9.0f);
                g.setColour (tiles[i].c); g.fillRoundedRectangle (tr.withWidth (3.0f).reduced (0, 8), 1.5f);
                g.setColour (tiles[i].c.brighter (0.3f)); g.setFont (FontOptions (22.0f, Font::bold));
                g.drawText (tiles[i].big, tr.withTrimmedLeft (14).withHeight (30).withTrimmedRight (4).toNearestInt(), Justification::centredLeft);
                g.setColour (C::text); g.setFont (FontOptions (11.5f, Font::bold));
                g.drawText (tiles[i].name, (int) tr.getX() + 14, (int) tr.getY() + 29, tw - 18, 14, Justification::left);
                g.setColour (C::text3); g.setFont (FontOptions (10.5f));
                g.drawText (tiles[i].sub, (int) tr.getX() + 14, (int) tr.getY() + 42, tw - 18, 13, Justification::left);
            }
            // then, by hand
            const int y = resultR.getY() + 36 + 2 * (th + gap) + 2;
            g.setColour (C::text2); g.setFont (FontOptions (10.5f, Font::bold));
            g.drawText ("T H E N ,   B Y   H A N D", resultR.getX() + 16, y, 200, 14, Justification::left);
            wrapText (g, haveCheck ? "The AI marks the places above on the timeline. Open the take in Melodyne and clean them there by hand - Melodyne does not clean by itself."
                                   : "Open the take in Melodyne and clean what you hear by hand - Melodyne does not clean by itself.",
                      Rectangle<float> ((float) resultR.getX() + 16, (float) y + 16, (float) resultR.getWidth() - 270, 32), FontOptions (12.0f), C::text2, 2);
            auto chip = [&] (float x, const String& t, Colour c)
            {
                const int w = GlyphArrangement::getStringWidthInt (FontOptions (11.0f), t) + 28;
                auto cr = Rectangle<float> (x - (float) w, (float) y + 18, (float) w, 22);
                g.setColour (c.withAlpha (0.18f)); g.fillRoundedRectangle (cr, 11.0f);
                g.setColour (c); g.fillEllipse (cr.getX() + 9, cr.getCentreY() - 3, 6, 6);
                g.setColour (C::text); g.setFont (FontOptions (11.0f)); g.drawText (t, cr.withTrimmedLeft (20).toNearestInt(), Justification::centredLeft);
                return cr.getX() - 8;
            };
            float x = (float) resultR.getRight() - 16;
            x = chip (x, melodyneAvailable && melodyneAvailable() ? "Melodyne found" : "Melodyne not found", melodyneAvailable && melodyneAvailable() ? C::green : C::magenta);
            if (haveCheck) chip (x, "Markers on the timeline", C::violet);
        }

        void paintFooter (Graphics& g)
        {
            g.setColour (C::line); g.fillRect (footR.getX(), footR.getY(), footR.getWidth(), 1);
            auto f = footR.reduced (18, 0).withTrimmedRight (melodyneBtn.isVisible() ? melodyneBtn.getWidth() + renderBtn.getWidth() + 40 : stopWorkBtn.getWidth() + 24);
            String t = stats;
            if (job != nullptr && job->kind == 2) t = String (CharPointer_UTF8 ("Rendering the take\xe2\x80\xa6"));
            else if (working()) { double fr; const int s = stageNow (fr); t = s >= 0 && s < numStages ? String (stageTitle (s)) + String (CharPointer_UTF8 ("\xe2\x80\xa6 ")) + stageDoes (s) : String(); }
            else if (message.isNotEmpty()) t = message;
            if (hasResult() && ! working()) spark (g, (float) f.getX() + 6, (float) f.getCentreY(), 7.0f, C::cyan);
            wrapText (g, t, f.withTrimmedLeft (hasResult() && ! working() ? 22 : 0).toFloat().withSizeKeepingCentre ((float) f.getWidth() - (hasResult() && ! working() ? 22 : 0), 32), FontOptions (12.0f), C::text2, 2, Justification::centredLeft);
        }

        static String timeText (double s, bool fine = false)
        {
            const int m = (int) (s / 60.0);
            if (fine) return String (m) + ":" + String (s - m * 60, 2).paddedLeft ('0', 5);
            return String (m) + ":" + String ((int) s - m * 60).paddedLeft ('0', 2);
        }
        static String noteName (double cents)
        {
            static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int m = (int) std::lround (cents / 100.0);
            return String (names[((m % 12) + 12) % 12]) + String (m / 12 - 5 + Prefs::middleC());
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (18, 16);
            footR = getLocalBounds().removeFromBottom (58);
            r.removeFromBottom (58);
            auto top = r.removeFromTop (58);
            const int bw = (top.getWidth() - 24) / 3;
            vocalR = top.removeFromLeft (bw); top.removeFromLeft (12);
            refR = top.removeFromLeft (bw); top.removeFromLeft (12);
            keyR = top;
            refBox.setBounds (refR.reduced (12, 0).removeFromBottom (30).withTrimmedBottom (6).withSizeKeepingCentre (refR.getWidth() - 24, 26).translated (0, 6));
            r.removeFromTop (10);
            transportR = r.removeFromTop (46);
            r.removeFromTop (8);
            stripR = r.removeFromTop (200);
            plotR = stripR.reduced (18, 0).withTrimmedTop (62).withTrimmedBottom (36);
            r.removeFromTop (12);
            stagesR = r.removeFromLeft (500); r.removeFromLeft (14);
            ctrlR = r.removeFromTop (196); r.removeFromTop (12);
            resultR = r;
            {
                auto t = transportR.reduced (10, 5);
                playBtn.setBounds (t.removeFromLeft (38).withSizeKeepingCentre (38, 38)); t.removeFromLeft (8);
                stopBtn.setBounds (t.removeFromLeft (30).withSizeKeepingCentre (30, 30)); t.removeFromLeft (170);
                srcBtn[0].setBounds (t.removeFromLeft (78).withSizeKeepingCentre (78, 28)); t.removeFromLeft (4);
                srcBtn[1].setBounds (t.removeFromLeft (82).withSizeKeepingCentre (82, 28)); t.removeFromLeft (14 + 210 + 16);
                withSong.setBounds (t.removeFromLeft (140).withSizeKeepingCentre (140, 28));
            }
            {
                const int ks = 66;
                int x = ctrlR.getX() + 22;
                for (auto* s : { &howFar, &steady, &nola, &feel }) { s->setBounds (x, ctrlR.getY() + 40, ks, ks); x += 98; }
                auto tg = Rectangle<int> (ctrlR.getX() + 428, ctrlR.getY() + 36, 196, 150);
                onScale.setBounds (tg.removeFromTop (28)); harmonies.setBounds (tg.removeFromTop (28)); formants.setBounds (tg.removeFromTop (28));
                refKey.setBounds (tg.removeFromTop (28)); rebuild.setBounds (tg.removeFromTop (28));
                auto pr = Rectangle<int> (ctrlR.getX() + 636, ctrlR.getY() + 52, ctrlR.getWidth() - 636 - 14, 28);
                {
                    auto row = pr; const int w[3] = { 42, 60, 46 };
                    for (int i = 0; i < 3; ++i) { timingBtn[(size_t) i].setBounds (row.removeFromLeft (w[i])); row.removeFromLeft (3); }
                }
                {
                    auto row = pr.translated (0, 66); const int w[3] = { 44, 62, 42 };
                    for (int i = 0; i < 3; ++i) { wayBtn[(size_t) i].setBounds (row.removeFromLeft (w[i])); row.removeFromLeft (3); }
                }
            }
            auto f = footR.reduced (18, 11);
            renderBtn.setBounds (f.removeFromRight (200)); f.removeFromRight (10);
            melodyneBtn.setBounds (f.removeFromRight (290));
            stopWorkBtn.setBounds (footR.reduced (18, 11).removeFromRight (120));
            buildCurves();
        }
    };
}
