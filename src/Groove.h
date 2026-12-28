#pragma once
#include "Project.h"
#include "Tools.h"

//==============================================================================
// Grooves: the built-in 6/8 groove plus grooves read from an existing file
// (audio or MIDI) or from a clip in the project. Applied to every MIDI clip
// (patterns included) with an adjustable strength.
namespace Groove
{
    inline const String sixEightName = "6/8";

    inline te::GrooveTemplateManager& manager (te::Engine& e)
    {
        auto& m = e.getGrooveTemplateManager();
        m.useParameterizedGrooves (true);
        return m;
    }

    inline void addTemplate (te::Engine& e, const String& name, int notesPerBeat, const Array<float>& latenesses)
    {
        XmlElement x ("GROOVETEMPLATE");
        x.setAttribute ("name", name);
        x.setAttribute ("numberOfNotes", latenesses.size());
        x.setAttribute ("notesPerBeat", notesPerBeat);
        x.setAttribute ("parameterized", 1);
        for (auto l : latenesses)
            x.createNewChildElement ("SHIFT")->setAttribute ("delta", jlimit (-1.0f, 1.0f, l));
        te::GrooveTemplate gt (&x);
        auto& m = manager (e);
        // replace an older template with the same name
        for (int i = m.getNumTemplates(); --i >= 0;)
            if (m.getTemplateName (i) == name) m.deleteTemplate (i);
        m.updateTemplate (-1, gt);
    }

    // (2026-12-24) the templates are written in 16ths (or 8ths) of a quarter, the engine counts in its own beat, an eighth in
    // 6/8: the notes per beat follow the song's signature (the "6/8" groove was on 32nds there)
    inline bool eighths (const String& name) { return name.startsWith ("MPC 8 "); }
    inline int notesPerBeat (te::Edit& edit, bool eighthSteps)
    {
        return jmax (1, (eighthSteps ? 8 : 16) / jmax (1, edit.tempoSequence.getTimeSig (0)->denominator.get()));
    }
    // (2026-12-26, app3-3) the song's swing travels with the song: the list of grooves is in the settings of one computer, on another Mac the
    // song played straight. "maxGrooveData" = notes per beat : latenesses
    inline const Identifier dataID ("maxGrooveData");
    inline String current (te::Edit& edit)        { return edit.state.getProperty ("maxGroove", {}).toString(); }
    inline String dataOf (te::Engine& e, const String& name)
    {
        auto* t = name.isEmpty() ? nullptr : manager (e).getTemplateByName (name);
        if (t == nullptr || t->isEmpty()) return {};
        StringArray v;
        for (int i = 0; i < t->getNumberOfNotes(); ++i) v.add (String (t->getLatenessProportion (i, 1.0f), 5));
        return String (t->getNotesPerBeat()) + ":" + v.joinIntoString (" ");
    }
    inline void ensureBuiltIns (te::Engine&);
    inline bool parseMpc (const String&, bool&, double&);
    inline String makeMpc (te::Engine&, bool, double);
    // the groove the song names is made known here; false = it is nowhere (the song plays straight)
    inline bool ensureKnown (te::Edit& edit)
    {
        const auto name = current (edit);
        if (name.isEmpty()) return true;
        auto& m = manager (edit.engine);
        bool sixteenths; double percent;
        if (name == sixEightName) ensureBuiltIns (edit.engine);
        else if (parseMpc (name, sixteenths, percent)) { if (m.getTemplateByName (name) == nullptr) makeMpc (edit.engine, sixteenths, percent); }
        else if (const auto data = edit.state[dataID].toString(); data.isNotEmpty())
        {
            // (the song's own copy wins over another groove of the same name; the notes per beat may differ, fitToSignature sees to them)
            const auto known = dataOf (edit.engine, name);
            if (known.fromFirstOccurrenceOf (":", false, false) != data.fromFirstOccurrenceOf (":", false, false))
            {
                Array<float> lat;
                for (auto& t : StringArray::fromTokens (data.fromFirstOccurrenceOf (":", false, false), " ", {})) lat.add (t.getFloatValue());
                if (! lat.isEmpty()) addTemplate (edit.engine, name, jmax (1, data.getIntValue()), lat);
            }
        }
        return m.getTemplateByName (name) != nullptr;
    }

    // (a song from before gets its own copy with its next save)
    inline void keepCopy (te::Edit& edit)
    {
        if (current (edit).isNotEmpty() && ! edit.state.hasProperty (dataID))
            if (const auto data = dataOf (edit.engine, current (edit)); data.isNotEmpty()) edit.state.setProperty (dataID, data, nullptr);
    }

    inline void fitToSignature (te::Edit& edit)
    {
        auto& m = manager (edit.engine);
        ensureKnown (edit);
        for (auto& name : m.getTemplateNames())
        {
            if (name.startsWith ("Basic ")) continue;
            auto* t = m.getTemplateByName (name);
            const int want = notesPerBeat (edit, eighths (name));
            if (t == nullptr || t->getNotesPerBeat() == want) continue;
            Array<float> lat;
            for (int i = 0; i < t->getNumberOfNotes(); ++i) lat.add (t->getLatenessProportion (i, 1.0f));
            addTemplate (edit.engine, name, want, lat);
        }
    }

    inline void ensureBuiltIns (te::Engine& e)
    {
        auto& m = manager (e);
        if (m.getTemplateByName (sixEightName) != nullptr) return;
        // 12 sixteenths per 6/8 bar. Lateness: +1 = half a 16th late.
        // Eighths: 1 on time, 2 pushed late, 3 slightly early (the lilting 6/8 feel); off-16ths late.
        addTemplate (e, sixEightName, 4, { 0.0f, 0.25f, 0.35f, 0.25f, -0.15f, 0.2f,
                                           0.0f, 0.25f, 0.35f, 0.25f, -0.15f, 0.2f });
    }

    inline StringArray names (te::Engine& e)
    {
        StringArray out;
        auto& m = manager (e);
        for (int i = 0; i < m.getNumTemplates(); ++i)
        {
            auto n = m.getTemplateName (i);
            if (n.startsWith ("Basic ")) continue;   // engine defaults are hidden
            if (n.startsWith ("MPC ")) continue;     // shown in their own folder
            out.add (n);
        }
        return out;
    }

    //==============================================================================
    // MPC-style swing: the off-beat 16th (or 8th) lands at `percent` of the pair
    // (50% = straight, 66% = triplet feel, 75% = hard swing).
    inline String mpcName (bool sixteenths, double percent)
    {
        return "MPC " + String (sixteenths ? "16" : "8") + " Swing " + String (percent, std::abs (percent - std::round (percent)) < 0.01 ? 0 : 1) + "%";
    }

    inline String makeMpc (te::Engine& e, bool sixteenths, double percent)
    {
        percent = jlimit (50.0, 75.0, percent);
        auto d = (float) jlimit (-1.0, 1.0, (percent / 100.0 - 0.5) * 4.0);   // +1 = half a step late
        auto name = mpcName (sixteenths, percent);
        if (manager (e).getTemplateByName (name) == nullptr)
            addTemplate (e, name, sixteenths ? 4 : 2, sixteenths ? Array<float> { 0.0f, d, 0.0f, d } : Array<float> { 0.0f, d });
        return name;
    }

    inline const Array<double>& mpcPresets() { static Array<double> p { 50, 54, 58, 62, 66, 71, 75 }; return p; }

    // parses "MPC 16 Swing 58%" -> {true, 58}
    inline bool parseMpc (const String& name, bool& sixteenths, double& percent)
    {
        if (! name.startsWith ("MPC ")) return false;
        sixteenths = name.startsWith ("MPC 16");
        percent = name.fromLastOccurrenceOf (" ", false, false).getDoubleValue();
        return true;
    }

    inline float strength (te::Edit& edit)        { return (float) (double) edit.state.getProperty ("maxGrooveStrength", 1.0); }

    inline void applyToClips (te::Edit& edit)
    {
        fitToSignature (edit);
        auto name = current (edit);
        auto s = strength (edit);
        for (auto t : te::getAudioTracks (edit))
            for (auto c : t->getClips())
                if (auto mc = dynamic_cast<te::MidiClip*> (c))
                {
                    // (2026-12-26, app3-5) the swing is written into its notes already: never a second time on top
                    if (mc->state.hasProperty ("maxOwnGroove")) { if (mc->getGrooveTemplate().isNotEmpty()) mc->setGrooveTemplate ({}); continue; }
                    if (mc->getGrooveTemplate() != name) mc->setGrooveTemplate (name);
                    if (std::abs (mc->getGrooveStrength() - s) > 0.001f) mc->setGrooveStrength (s);
                }
    }

    inline void set (te::Edit& edit, const String& name, float s)
    {
        edit.state.setProperty ("maxGroove", name, &edit.getUndoManager());
        edit.state.setProperty ("maxGrooveStrength", s, &edit.getUndoManager());
        if (const auto data = dataOf (edit.engine, name); data.isNotEmpty()) edit.state.setProperty (dataID, data, &edit.getUndoManager());       // (app3-3)
        else edit.state.removeProperty (dataID, &edit.getUndoManager());
        applyToClips (edit);
    }

    // (2026-12-26, midi-23) the chosen swing for MIDI clips made afterwards (recorded, drawn, dropped, pasted): they played straight.
    // In the same undo step, a message later. An older song where some clips are straight already is left as it sounds: there
    // only choosing the swing again takes them all.
    class Watcher : private ValueTree::Listener, private AsyncUpdater
    {
    public:
        ~Watcher() override { follow (nullptr); }
        void follow (te::Edit* e)
        {
            if (edit != nullptr) tree.removeListener (this);
            cancelPendingUpdate(); added.clear();
            edit = e; tree = e != nullptr ? e->state : ValueTree();
            if (edit != nullptr) tree.addListener (this);
        }
        te::Edit* following() const { return edit; }
    private:
        te::Edit* edit = nullptr;
        ValueTree tree;
        std::vector<ValueTree> added;
        void valueTreeChildAdded (ValueTree&, ValueTree& child) override
        {
            if (edit == nullptr || edit->getUndoManager().isPerformingUndoRedo() || ! tree.hasProperty ("maxGroove")) return;
            if (child.hasType (te::IDs::MIDICLIP)) added.push_back (child);
            else if (child.hasType (te::IDs::TRACK)) { for (auto c : child) if (c.hasType (te::IDs::MIDICLIP)) added.push_back (c); }
            else return;
            if (! added.empty()) triggerAsyncUpdate();
        }
        void handleAsyncUpdate() override
        {
            auto fresh = std::exchange (added, {});
            if (edit == nullptr || fresh.empty() || current (*edit).isEmpty()) return;
            const auto name = current (*edit); const float s = strength (*edit);
            std::vector<te::MidiClip*> todo;
            for (auto t : te::getAudioTracks (*edit))
                for (auto c : t->getClips())
                    if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                    {
                        if (mc->state.hasProperty ("maxOwnGroove")) continue;                 // (glued: the swing is in its notes)
                        if (std::find (fresh.begin(), fresh.end(), mc->state) != fresh.end()) todo.push_back (mc);
                        else if (mc->getGrooveTemplate() != name) return;
                    }
            for (auto* mc : todo)
            {
                if (mc->getGrooveTemplate() != name) mc->setGrooveTemplate (name);
                if (std::abs (mc->getGrooveStrength() - s) > 0.001f) mc->setGrooveStrength (s);
            }
        }
    };

    //==============================================================================
    // onsets (in beats, quarter = 1) -> per-16th latenesses over one bar
    inline bool latenessesFromOnsets (const Array<double>& onsetBeats, int sixteenthsPerBar, Array<float>& out)
    {
        if (onsetBeats.size() < 4) return false;
        Array<double> sum; Array<int> count;
        sum.insertMultiple (0, 0.0, sixteenthsPerBar); count.insertMultiple (0, 0, sixteenthsPerBar);
        for (auto b : onsetBeats)
        {
            auto pos = b * 4.0;
            auto idx = (int) std::round (pos);
            auto off = pos - idx;                                // -0.5 .. 0.5 of a 16th
            auto slot = ((idx % sixteenthsPerBar) + sixteenthsPerBar) % sixteenthsPerBar;
            sum.set (slot, sum[slot] + off);
            count.set (slot, count[slot] + 1);
        }
        out.clear();
        for (int i = 0; i < sixteenthsPerBar; ++i)
            out.add (count[i] > 0 ? (float) jlimit (-1.0, 1.0, 2.0 * sum[i] / count[i]) : 0.0f);
        // remove an overall offset so the downbeat stays on the grid
        auto d = out[0];
        for (auto& v : out) v = jlimit (-1.0f, 1.0f, v - d);
        return true;
    }

    inline int sixteenthsPerBar (te::Edit& edit)
    {
        auto& sig = *edit.tempoSequence.getTimeSig (0);
        return jmax (2, sig.numerator.get() * 16 / jmax (1, sig.denominator.get()));
    }

    inline double bpmFromName (const String& fileName, double seconds, double fallback)
    {
        bool says; const double b = Tools::tempoInName (fileName, seconds, says);      // (2026-12-26, dsp-24: one rule for names)
        return b > 0 ? b : fallback;
    }

    // simple energy-flux onset detector
    inline Array<double> detectOnsetsSeconds (AudioFormatReader& reader)
    {
        Array<double> onsets;
        const int hop = 256;
        auto total = (int) std::min<int64> (reader.lengthInSamples, (int64) (reader.sampleRate * 600.0));
        AudioBuffer<float> buf ((int) reader.numChannels, total);
        reader.read (&buf, 0, total, 0, true, true);
        std::vector<float> env;
        for (int s = 0; s + hop <= total; s += hop)
        {
            float e = 0;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                auto* d = buf.getReadPointer (ch, s);
                for (int i = 0; i < hop; ++i) e += d[i] * d[i];
            }
            env.push_back (std::log10 (1.0e-9f + e / (float) hop));
        }
        std::vector<float> flux (env.size(), 0.0f);
        for (size_t i = 1; i < env.size(); ++i) flux[i] = jmax (0.0f, env[i] - env[i - 1]);
        const int win = 16;
        double lastOnset = -1.0;
        for (size_t i = 1; i + 1 < flux.size(); ++i)
        {
            float mean = 0; int n = 0;
            for (int k = -win; k <= win; ++k)
                if (auto j = (int) i + k; j >= 0 && j < (int) flux.size()) { mean += flux[(size_t) j]; ++n; }
            mean /= (float) jmax (1, n);
            auto thr = mean * 1.6f + 0.15f;
            if (flux[i] > thr && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1] && env[i] > -4.5f)
            {
                auto t = (double) i * hop / reader.sampleRate;
                if (t - lastOnset > 0.06) { onsets.add (t); lastOnset = t; }
            }
        }
        return onsets;
    }

    // Reads a groove from an audio or MIDI file. Returns the template name or an error.
    inline Result extractFromFile (Project& project, const File& f, String& nameOut)
    {
        auto& edit = project.getEdit();
        Array<double> beats;
        auto ext = f.getFileExtension().toLowerCase();

        if (ext == ".mid" || ext == ".midi")
        {
            FileInputStream in (f);
            MidiFile mf;
            if (! in.openedOk() || ! mf.readFrom (in)) return Result::fail ("Can't read this MIDI file");
            auto tpq = (double) mf.getTimeFormat();
            if (tpq <= 0) return Result::fail ("SMPTE-timed MIDI files aren't supported");
            for (int t = 0; t < mf.getNumTracks(); ++t)
                for (auto* ev : *mf.getTrack (t))
                    if (ev->message.isNoteOn()) beats.add (ev->message.getTimeStamp() / tpq);
        }
        else
        {
            std::unique_ptr<AudioFormatReader> reader (project.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
            if (reader == nullptr) return Result::fail ("Can't read this audio file");
            auto onsets = detectOnsetsSeconds (*reader);
            if (onsets.size() < 4) return Result::fail ("Not enough hits found in this file");
            auto bpm = bpmFromName (f.getFileNameWithoutExtension(), (double) reader->lengthInSamples / jmax (1.0, reader->sampleRate), edit.tempoSequence.getTempo (0)->getBpm());
            auto t0 = onsets.getFirst();     // first hit = downbeat
            for (auto t : onsets) beats.add ((t - t0) * bpm / 60.0);
        }

        Array<float> lat;
        if (! latenessesFromOnsets (beats, sixteenthsPerBar (edit), lat))
            return Result::fail ("Not enough notes to read a groove");

        nameOut = f.getFileNameWithoutExtension().substring (0, 24);
        addTemplate (project.engine, nameOut, notesPerBeat (edit, false), lat);
        return Result::ok();
    }

    inline Result extractFromClip (Project& project, te::Clip& clip, String& nameOut)
    {
        auto& edit = project.getEdit();
        if (auto mc = dynamic_cast<te::MidiClip*> (&clip))
        {
            Array<double> beats;
            auto b0 = edit.tempoSequence.toBeats (mc->getTimeOfContentBeat (tracktion::core::BeatPosition())).inBeats();
            const double q = 4.0 / jmax (1, edit.tempoSequence.getTimeSig (0)->denominator.get());      // engine beats -> quarters
            for (auto n : mc->getSequence().getNotes()) beats.add ((b0 + n->getStartBeat().inBeats()) * q);
            Array<float> lat;
            if (! latenessesFromOnsets (beats, sixteenthsPerBar (edit), lat))
                return Result::fail ("Not enough notes to read a groove");
            nameOut = clip.getName().substring (0, 24);
            addTemplate (project.engine, nameOut, notesPerBeat (edit, false), lat);
            return Result::ok();
        }
        if (auto wc = dynamic_cast<te::WaveAudioClip*> (&clip))
        {
            // (2026-12-26, midi-40) the hits of the CLIP, where they play in the song (its trims, stretch and place were ignored, and the
            // tempo came from a number in the file's name)
            Array<double> beats;
            auto& ts = edit.tempoSequence;
            const double q = 4.0 / jmax (1, ts.getTimeSig (0)->denominator.get());
            for (auto h : Tools::clipTransients (*wc, 0.5f))
                beats.add (ts.toBeats (wc->getPosition().getStart() + te::TimeDuration::fromSeconds (h)).inBeats() * q);
            Array<float> lat;
            if (! latenessesFromOnsets (beats, sixteenthsPerBar (edit), lat))
                return Result::fail ("Not enough hits found in this clip");
            nameOut = clip.getName().substring (0, 24);
            addTemplate (project.engine, nameOut, notesPerBeat (edit, false), lat);
            return Result::ok();
        }
        return Result::fail ("Select a MIDI or audio clip");
    }
}
