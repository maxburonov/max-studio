#pragma once
// Max Guide (built-in plug-in, user 2026-11-23): put on the backing track ("minus"), it reads the song's key, the
// notes the song uses, its tuning and its tempo off that track - for cleaning a vocal by them (Match to Reference
// takes the key and tuning when it has no reference vocal) and for the project's key, which a hosted ARA plug-in is
// given too. The sound passes through untouched. The work is maxdsp/KeyFinder.h and maxdsp/BeatTrack.h; this file
// is the Tracktion plug-in and its window (the approved mockup design/max_guide_plugin.png, 2026-11-23 01:12).
//
// What it never does by itself (user 2026-11-23 01:12: "if I set the BPM in the project myself, does the plug-in obey
// it?"): the project's tempo is the one in force. The tempo found on the track is shown beside it; it goes into the
// project only by the button here. The same for the key.
#include "Common.h"
#include "ClipRate.h"
#include "maxdsp/KeyFinder.h"
#include "maxdsp/BeatTrack.h"

class MaxGuidePlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Max Guide"; }
    static const char* xmlTypeName;

    MaxGuidePlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        keyToMatchV.referTo (state, "keyToMatch", getUndoManager(), true);
    }
    ~MaxGuidePlugin() override
    {
        alive->store (false);
        run->cancel.store (true);
        notifyListenersOfDeletion();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getShortName (int) override                  { return "Guide"; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }
    bool needsConstantBufferSize() override             { return false; }
    void initialise (const te::PluginInitialisationInfo&) override {}
    void deinitialise() override {}
    void applyToBuffer (const te::PluginRenderContext&) override {}      // (it only listens to the track's files)
    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, keyToMatchV);
        static const char* ids[] = { "kValid", "kRoot", "kMinor", "kTune", "kConf", "kRoot2", "kMinor2", "kChroma", "kSecs", "kTotal",
                                     "bpm", "steady", "beats", "tValid" };
        for (auto* id : ids) if (v.hasProperty (id)) state.setProperty (id, v.getProperty (id), nullptr);
    }

    // what was found on the track (kept in the project)
    struct Found
    {
        bool keyValid = false; int root = 0; bool minor = false; double tuningCents = 0, confidence = 0;
        int root2 = 0; bool minor2 = false;
        std::array<double, 12> chroma {};
        double seconds = 0, total = 0;          // pitched sound heard / the clips' length
        bool tempoValid = false; double bpm = 0; bool steady = false; int beats = 0;
        String keyName() const  { return String (maxdsp::key::keyName (root, minor)); }
        String key2Name() const { return String (maxdsp::key::keyName (root2, minor2)); }
        // the seven notes of the key (the natural minor / the major scale), for the display and the project's key
        bool inKey (int pc) const
        {
            static const int maj[7] = { 0, 2, 4, 5, 7, 9, 11 }, mnr[7] = { 0, 2, 3, 5, 7, 8, 10 };
            for (int s : (minor ? mnr : maj)) if ((root + s) % 12 == ((pc % 12) + 12) % 12) return true;
            return false;
        }
        // how sure, in words: the finder's margin over the next key (measured only on test progressions so far)
        const char* sureness() const { return confidence >= 0.15 ? "sure" : confidence >= 0.06 ? "likely" : "not sure"; }
    };
    Found found() const
    {
        Found f;
        f.keyValid = (bool) state.getProperty ("kValid", false);
        f.root = (int) state.getProperty ("kRoot", 0); f.minor = (bool) state.getProperty ("kMinor", false);
        f.tuningCents = (double) state.getProperty ("kTune", 0.0); f.confidence = (double) state.getProperty ("kConf", 0.0);
        f.root2 = (int) state.getProperty ("kRoot2", 0); f.minor2 = (bool) state.getProperty ("kMinor2", false);
        StringArray c; c.addTokens (state.getProperty ("kChroma", "").toString(), ",", "");
        for (int i = 0; i < 12 && i < c.size(); ++i) f.chroma[(size_t) i] = c[i].getDoubleValue();
        f.seconds = (double) state.getProperty ("kSecs", 0.0); f.total = (double) state.getProperty ("kTotal", 0.0);
        f.tempoValid = (bool) state.getProperty ("tValid", false);
        f.bpm = (double) state.getProperty ("bpm", 0.0); f.steady = (bool) state.getProperty ("steady", false); f.beats = (int) state.getProperty ("beats", 0);
        return f;
    }
    void store (const Found& f)
    {
        state.setProperty ("kValid", f.keyValid, nullptr);
        state.setProperty ("kRoot", f.root, nullptr); state.setProperty ("kMinor", f.minor, nullptr);
        state.setProperty ("kTune", f.tuningCents, nullptr); state.setProperty ("kConf", f.confidence, nullptr);
        state.setProperty ("kRoot2", f.root2, nullptr); state.setProperty ("kMinor2", f.minor2, nullptr);
        StringArray c; for (double v : f.chroma) c.add (String (v, 4));
        state.setProperty ("kChroma", c.joinIntoString (","), nullptr);
        state.setProperty ("kSecs", f.seconds, nullptr); state.setProperty ("kTotal", f.total, nullptr);
        state.setProperty ("tValid", f.tempoValid, nullptr);
        state.setProperty ("bpm", f.bpm, nullptr); state.setProperty ("steady", f.steady, nullptr); state.setProperty ("beats", f.beats, nullptr);
    }

    // one clip's part of its file, as the analysis reads it (gathered on the message thread, read on the worker)
    struct Piece { File file; double offset = 0, length = 0; };
    static std::vector<Piece> piecesOf (te::Track& t)
    {
        std::vector<Piece> out;
        if (auto* at = dynamic_cast<te::AudioTrack*> (&t))
            for (auto* c : at->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && ! w->isMuted())
                {
                    const auto pos = w->getPosition();
                    // (a stretched clip is read at the file's own speed: the key does not care, and the tempo found is
                    // then the FILE's - said in the window through the project's tempo beside it)
                    const double rate = Tools::fileRate (*w);           // (2026-12-26, c10-6: also of a clip that follows the tempo)
                    out.push_back ({ w->getOriginalFile(), pos.getOffset().inSeconds() * rate, pos.getLength().inSeconds() * rate });
                }
        return out;
    }
    // the whole analysis of those pieces (any thread): the key over all of them, the tempo on the longest
    static Found analyse (const std::vector<Piece>& pieces, AudioFormatManager& fm, double projectBpm, std::atomic<float>* progress, const std::atomic<bool>* cancel)
    {
        Found f;
        maxdsp::key::Finder all (48000.0);
        double total = 0; for (auto& p : pieces) total += p.length;
        f.total = total;
        double done = 0;
        int longest = -1;
        for (int i = 0; i < (int) pieces.size(); ++i) if (longest < 0 || pieces[(size_t) i].length > pieces[(size_t) longest].length) longest = i;
        std::vector<float> tempoMono; double tempoRate = 0;
        for (int i = 0; i < (int) pieces.size(); ++i)
        {
            const auto& p = pieces[(size_t) i];
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (p.file));
            if (r == nullptr || r->sampleRate <= 0) { done += p.length; continue; }
            maxdsp::key::Finder one (r->sampleRate);
            const int64 a = std::clamp ((int64) std::llround (p.offset * r->sampleRate), (int64) 0, (int64) r->lengthInSamples);
            const int64 b = std::clamp (a + (int64) std::llround (p.length * r->sampleRate), a, (int64) r->lengthInSamples);
            const bool forTempo = i == longest;
            if (forTempo) { tempoRate = r->sampleRate; tempoMono.reserve ((size_t) std::min ((int64) (b - a), (int64) (r->sampleRate * 480.0))); }
            AudioBuffer<float> buf ((int) jmax (1u, r->numChannels), 1 << 15);
            std::vector<float> mono ((size_t) (1 << 15));
            for (int64 at = a; at < b; at += buf.getNumSamples())
            {
                if (cancel != nullptr && cancel->load()) return {};
                const int n = (int) std::min ((int64) buf.getNumSamples(), (int64) (b - at));
                r->read (&buf, 0, n, at, true, true);
                for (int k = 0; k < n; ++k)
                {
                    float v = 0; for (int ch = 0; ch < buf.getNumChannels(); ++ch) v += buf.getSample (ch, k);
                    mono[(size_t) k] = v / (float) buf.getNumChannels();
                }
                one.push (mono.data(), (size_t) n);
                if (forTempo && (double) tempoMono.size() < r->sampleRate * 480.0) tempoMono.insert (tempoMono.end(), mono.begin(), mono.begin() + n);     // (the first 8 minutes)
                if (progress != nullptr && total > 0) progress->store ((float) (0.8 * (done + (double) (at - a) / r->sampleRate) / total));
            }
            all.add (one);
            done += p.length;
        }
        const auto k = all.result();
        f.keyValid = k.valid; f.root = k.root; f.minor = k.minor; f.tuningCents = k.tuningCents; f.confidence = k.confidence;
        f.root2 = k.secondRoot; f.minor2 = k.secondMinor; f.chroma = k.chroma; f.seconds = k.seconds;
        if (progress != nullptr) progress->store (0.8f);
        if (tempoMono.size() > (size_t) (tempoRate * 4.0))
        {
            // (the project's tempo as the preference: of two readings an octave apart the one near the project's wins)
            const auto beats = maxdsp::beat::placeBeats (tempoMono.data(), tempoMono.size(), tempoRate, projectBpm > 20.0 ? 60.0 / projectBpm : 0.0);
            if (beats.periodSec > 0.1 && beats.beats.size() >= 8)
            { f.tempoValid = true; f.bpm = 60.0 / beats.periodSec; f.steady = beats.steady; f.beats = (int) beats.beats.size(); }
        }
        if (progress != nullptr) progress->store (1.0f);
        return f;
    }

    // "Analyse the track": the track this plug-in is on, on a worker; the result is stored here on the message thread
    bool isBusy() const { return run->busy.load(); }
    float progressNow() const { return run->progress.load(); }
    void analyseTrack()
    {
        auto* t = getOwnerTrack();
        if (t == nullptr || run->busy.load()) return;
        auto pieces = piecesOf (*t);
        if (pieces.empty()) { Found none; store (none); message = "No audio clips on this track"; return; }
        message = {};
        run->busy.store (true); run->progress.store (0.0f);
        const double bpm = edit.tempoSequence.getTempo (0) != nullptr ? edit.tempoSequence.getTempo (0)->getBpm() : 0.0;
        // (2026-12-24) the worker holds only `run`, never the plug-in: its project may be closed meanwhile
        auto live = alive;
        std::thread ([this, live, r = run, pieces = std::move (pieces), bpm]
        {
            AudioFormatManager own; own.registerBasicFormats();        // (its own: the engine's is the message thread's)
            const auto f = analyse (pieces, own, bpm, &r->progress, &r->cancel);
            MessageManager::callAsync ([this, live, r, f]
            {
                if (! live->load()) return;              // (the plug-in goes on the message thread, as this)
                if (! r->cancel.load()) store (f);
                r->busy.store (false);
                if (onChange) onChange();
            });
        }).detach();
    }
    // the same, waited for (the Action List on a track without the plug-in's window, the tests)
    void analyseTrackNow()
    {
        auto* t = getOwnerTrack();
        if (t == nullptr) return;
        const auto pieces = piecesOf (*t);
        if (pieces.empty()) { Found none; store (none); message = "No audio clips on this track"; return; }
        AudioFormatManager own; own.registerBasicFormats();
        const double bpm = edit.tempoSequence.getTempo (0) != nullptr ? edit.tempoSequence.getTempo (0)->getBpm() : 0.0;
        store (analyse (pieces, own, bpm, nullptr, nullptr));
        message = {};
        if (onChange) onChange();
    }

    // the found key into the project (its first key: a hosted ARA plug-in is given the project's key)
    bool setProjectKey()
    {
        const auto f = found();
        if (! f.keyValid) return false;
        // (2026-12-24) the key the whole program uses; the key a hosted ARA plug-in is given follows it (Main.cpp)
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };
        edit.getUndoManager().beginNewTransaction ("Project Key from Max Guide");
        edit.state.setProperty ("maxKey", String (names[((f.root % 12) + 12) % 12]) + (f.minor ? "m" : ""), &edit.getUndoManager());
        return true;
    }
    // the found tempo into the project: through the app's own tempo edit (set by Main; it rounds nothing)
    static inline std::function<void (te::Edit&, double)> setProjectTempoHook;
    bool setProjectTempo()
    {
        const auto f = found();
        if (! f.tempoValid || ! setProjectTempoHook) return false;
        setProjectTempoHook (edit, f.bpm);
        return true;
    }
    double projectBpm() const { return edit.tempoSequence.getTempo (0) != nullptr ? edit.tempoSequence.getTempo (0)->getBpm() : 0.0; }
    String projectKeyName() const
    {
        // (2026-12-26, tools-57) a project with no key has "Cm" in its pitch sequence all the same
        if (edit.state.getProperty ("maxKey").toString().trim().isEmpty()) return "not set";
        if (auto ps = edit.pitchSequence.getPitch (0))
        {
            const auto sc = ps->getScale();
            const bool minorish = sc == te::Scale::minor || sc == te::Scale::aeolian || sc == te::Scale::dorian || sc == te::Scale::phrygian
                               || sc == te::Scale::melodicMinor || sc == te::Scale::harmonicMinor;
            return String (maxdsp::key::keyName (((ps->getPitch() % 12) + 12) % 12, minorish));
        }
        return {};
    }

    // the first Max Guide of a project that has a key and gives it to Match to Reference
    static MaxGuidePlugin* guideOf (te::Edit& e)
    {
        for (auto* pl : te::getAllPlugins (e, false))
            if (auto* g = dynamic_cast<MaxGuidePlugin*> (pl); g != nullptr && g->isEnabled() && g->keyToMatchV.get() && g->found().keyValid) return g;
        return nullptr;
    }

    std::unique_ptr<EditorComponent> createEditor() override;

    CachedValue<bool> keyToMatchV;
    std::function<void()> onChange;
    String message;

private:
    struct Run { std::atomic<bool> busy { false }, cancel { false }; std::atomic<float> progress { 0.0f }; };
    std::shared_ptr<Run> run = std::make_shared<Run>();
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MaxGuidePlugin)
};

inline const char* MaxGuidePlugin::xmlTypeName = "MaxGuide";


//==============================================================================
// The window (design/max_guide_plugin.png): the key with the notes the song uses, the tempo beside the project's, and
// what is handed on. Flat, the app's dark greys; blue for the key's notes, green for what is in force.
class MaxGuideEditor : public te::Plugin::EditorComponent, private Timer
{
public:
    explicit MaxGuideEditor (MaxGuidePlugin& p) : plugin (p)
    {
        setSize (720, 430);
        plugin.onChange = [safe = Component::SafePointer<MaxGuideEditor> (this)] { if (safe != nullptr) safe->repaint(); };
        // a new plug-in on a track with clips listens once by itself (the finding only; nothing in the project changes)
        if (! plugin.found().keyValid && ! plugin.isBusy() && plugin.message.isEmpty()) plugin.analyseTrack();
        startTimerHz (15);
    }
    ~MaxGuideEditor() override { plugin.onChange = nullptr; }
    bool allowWindowResizing() override                         { return false; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override
    {
        const Colour back (0xff202020), card (0xff171717), line (0xff363636), dim (0xff8a8a8a), mid (0xff9a9a9a), text (0xffeeeeee);
        const Colour blue (0xff2f8cff), green (0xff1fd16a);
        g.fillAll (back);
        auto bold = [] (float s) { return Font (FontOptions (s, Font::bold)); };
        auto plain = [] (float s) { return Font (FontOptions (s)); };
        const auto f = plugin.found();
        g.setColour (text); g.setFont (bold (17.0f)); g.drawText ("Max Guide", 24, 16, 300, 22, Justification::centredLeft);
        g.setColour (dim); g.setFont (plain (12.0f));
        g.drawText ("Listens to the backing track: the song's key and tempo, for cleaning the vocal by them", 24, 40, 660, 16, Justification::centredLeft);

        auto cardBox = [&] (Rectangle<float> r) { g.setColour (card); g.fillRoundedRectangle (r, 10.0f); g.setColour (line); g.drawRoundedRectangle (r, 10.0f, 1.0f); };
        // the key
        cardBox (keyCard);
        g.setColour (dim); g.setFont (plain (11.0f)); g.drawText ("KEY", 44, 72, 100, 14, Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (bold (40.0f));
        g.drawText (f.keyValid ? f.keyName() : String (plugin.isBusy() ? "listening..." : "-"), 44, 92, 250, 46, Justification::centredLeft);
        g.setFont (plain (12.0f)); g.setColour (mid);
        if (f.keyValid)
        {
            g.drawText ("next nearest: " + f.key2Name(), 44, 142, 240, 16, Justification::centredLeft);
            const double hz = 440.0 * std::pow (2.0, f.tuningCents / 1200.0);
            g.drawText ("A = " + String (hz, 1) + " Hz  (" + (f.tuningCents >= 0 ? "+" : "") + String (roundToInt (f.tuningCents)) + " c)", 286, 142, 130, 16, Justification::centredLeft);
            const bool sure = f.confidence >= 0.15;
            g.setColour (sure ? Colour (0xff12331f) : Colour (0xff2a2a2a)); g.fillRoundedRectangle (sureR, 12.0f);
            g.setColour (sure ? green : Colour (0xff5a5a5a)); g.drawRoundedRectangle (sureR, 12.0f, 1.0f);
            g.setColour (sure ? Colour (0xff39e58a) : Colour (0xffbdbdbd)); g.setFont (bold (12.0f)); g.drawText (f.sureness(), sureR, Justification::centred);
        }
        else if (plugin.message.isNotEmpty()) g.drawText (plugin.message, 44, 142, 360, 16, Justification::centredLeft);
        // the twelve notes: how much of each was heard; the key's own notes in blue
        static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        double top = 0.0001; for (double v : f.chroma) top = jmax (top, v);
        for (int i = 0; i < 12; ++i)
        {
            const bool in = f.keyValid && f.inKey (i);
            const float h = 4.0f + (f.keyValid ? (float) (f.chroma[(size_t) i] / top) * 58.0f : 0.0f);
            const float x = 44.0f + (float) i * 30.0f;
            g.setColour (in ? blue : Colour (0xff3a3a3a)); g.fillRoundedRectangle (x, 246.0f - h, 24.0f, h, 3.0f);
            g.setColour (in ? Colour (0xffdfe9ff) : Colour (0xff7a7a7a)); g.setFont (plain (11.0f)); g.drawText (names[i], (int) x - 3, 250, 30, 14, Justification::centred);
        }
        g.setColour (Colour (0xff7a7a7a)); g.setFont (plain (11.0f)); g.drawText ("the notes the song uses", 250, 168, 154, 14, Justification::centredRight);
        // the project's key beside it, and the button that sets it
        {
            const auto pk = plugin.projectKeyName();
            const bool same = f.keyValid && pk == f.keyName();
            g.setColour (mid); g.setFont (plain (11.0f));
            g.drawText ("Project's key: " + pk + (same ? "  (the same)" : ""), 44, 270, 210, 14, Justification::centredLeft);
            button (g, setKeyR, "Set as the project's key", f.keyValid && ! same, false);
        }

        // the tempo
        cardBox (tempoCard);
        g.setColour (dim); g.setFont (plain (11.0f)); g.drawText ("TEMPO", 460, 72, 100, 14, Justification::centredLeft);
        g.setColour (Colours::white); g.setFont (bold (40.0f));
        g.drawText (f.tempoValid ? String (f.bpm, 1) : String ("-"), 460, 92, 140, 46, Justification::centredLeft);
        g.setColour (mid); g.setFont (plain (14.0f)); g.drawText ("BPM", 600, 112, 60, 18, Justification::centredLeft);
        g.setFont (plain (12.0f));
        if (f.tempoValid) g.drawText (String (f.steady ? "steady" : "moving") + String (CharPointer_UTF8 (" \xc2\xb7 ")) + String (f.beats) + " beats found on the track", 460, 142, 230, 16, Justification::centredLeft);
        // the project's tempo: the one in force
        {
            const double pb = plugin.projectBpm();
            g.setColour (Colour (0xff12331f)); g.fillRoundedRectangle (projR, 8.0f);
            g.setColour (green); g.drawRoundedRectangle (projR, 8.0f, 1.0f);
            g.setColour (Colour (0xff39e58a)); g.setFont (bold (13.0f));
            g.drawText ("Project: " + String (pb, 2) + " BPM", projR.reduced (12, 0).withHeight (22).translated (0, 4), Justification::centredLeft);
            g.setColour (Colour (0xff9fd9b8)); g.setFont (plain (11.0f));
            g.drawText ("in force - the cleaning's timing follows it", projR.reduced (12, 0).withTrimmedTop (24).withHeight (16), Justification::centredLeft);
            const bool differs = f.tempoValid && std::abs (f.bpm - pb) > 0.05;
            button (g, setTempoR, "Set the project's tempo to this", differs, false);
        }

        // the bottom row
        g.setColour (Colour (0xff1a1a1a)); g.fillRoundedRectangle (bottom, 10.0f); g.setColour (Colour (0xff333333)); g.drawRoundedRectangle (bottom, 10.0f, 1.0f);
        button (g, analyseR, plugin.isBusy() ? "Listening " + String (roundToInt (plugin.progressNow() * 100.0f)) + " %" : String ("Analyse the track"), ! plugin.isBusy(), true);
        g.setColour (Colour (0xffcfcfcf)); g.setFont (plain (12.0f));
        auto mmss = [] (double s) { const int t = roundToInt (s); return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2); };
        g.drawText (f.total > 0 ? "Pitched sound " + mmss (f.seconds) + " of " + mmss (f.total) : String ("Not analysed yet"), 226, 361, 210, 16, Justification::centredLeft);
        g.setColour (Colour (0xff7a7a7a)); g.setFont (plain (11.0f)); g.drawText ("all of this track's clips", 226, 379, 210, 14, Justification::centredLeft);
        toggle (g, keySwitchR, "Key to Match to Reference", plugin.keyToMatchV.get());
    }

    void mouseDown (const MouseEvent& e) override
    {
        const auto pos = e.position;
        if (analyseR.contains (pos) && ! plugin.isBusy()) { plugin.analyseTrack(); repaint(); return; }
        if (keySwitchR.withWidth (220).contains (pos))
        {
            plugin.edit.getUndoManager().beginNewTransaction ("Max Guide: Key to Match to Reference");
            plugin.keyToMatchV = ! plugin.keyToMatchV.get(); repaint(); return;
        }
        if (setKeyR.contains (pos)) { plugin.setProjectKey(); repaint(); return; }
        if (setTempoR.contains (pos)) { plugin.setProjectTempo(); repaint(); return; }
    }

private:
    void timerCallback() override { if (plugin.isBusy() || wasBusy) repaint(); wasBusy = plugin.isBusy(); }
    static void button (Graphics& g, Rectangle<float> r, const String& label, bool enabled, bool primary)
    {
        g.setColour (primary ? (enabled ? Colour (0xff2f8cff) : Colour (0xff274a78)) : Colour (0xff2a2a2a));
        g.fillRoundedRectangle (r, 7.0f);
        if (! primary) { g.setColour (enabled ? Colour (0xff4a4a4a) : Colour (0xff333333)); g.drawRoundedRectangle (r, 7.0f, 1.0f); }
        g.setColour (enabled ? Colours::white : Colour (0xff6e6e6e));
        g.setFont (Font (FontOptions (primary ? 13.0f : 11.5f, primary ? Font::bold : Font::plain)));
        g.drawText (label, r, Justification::centred);
    }
    static void toggle (Graphics& g, Rectangle<float> r, const String& label, bool on)
    {
        g.setColour (on ? Colour (0xff1fd16a) : Colour (0xff3a3a3a)); g.fillRoundedRectangle (r, 9.0f);
        g.setColour (Colours::white); g.fillEllipse (on ? r.getRight() - 16.0f : r.getX() + 2.0f, r.getY() + 2.0f, 14.0f, 14.0f);
        g.setColour (Colour (0xffdddddd)); g.setFont (Font (FontOptions (12.0f)));
        g.drawText (label, (int) r.getRight() + 8, (int) r.getY() - 1, 190, 20, Justification::centredLeft);
    }

    MaxGuidePlugin& plugin;
    bool wasBusy = false;
    const Rectangle<float> keyCard { 24, 56, 400, 240 }, tempoCard { 440, 56, 256, 240 }, bottom { 24, 344, 672, 62 };
    const Rectangle<float> sureR { 286, 104, 118, 24 }, setKeyR { 262, 266, 150, 22 };
    const Rectangle<float> projR { 456, 172, 224, 46 }, setTempoR { 456, 228, 224, 24 };
    const Rectangle<float> analyseR { 40, 362, 170, 28 }, keySwitchR { 452, 366, 34, 18 };
};

inline std::unique_ptr<te::Plugin::EditorComponent> MaxGuidePlugin::createEditor() { return std::make_unique<MaxGuideEditor> (*this); }
