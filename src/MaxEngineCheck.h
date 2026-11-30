#pragma once
// included from Main.cpp
#include "maxengine/Player.h"
#include "maxengine/Render.h"

//==============================================================================
// Max Engine: check this project (docs/engine/PLAN.md; user 2026-11-19 "o'zimizni dvijokka o'tishimiz shart").
// The open project is turned into a Max Engine project - what our own engine can play so far - rendered by both
// engines, and the two renders are null-tested. Nothing in the project or in how it plays is changed. The report
// says how far apart the renders are, how long each engine took, and what in THIS project our engine does not play
// yet (stretched clips, MIDI controllers ...) - so the difference can be told from the missing parts. The
// project's plug-ins (Max Studio's own and hosted ones) are played by Max Engine through TeProcessor.
namespace MaxEngineCheck
{
    // a file through the app's own readers (any format it opens)
    struct JuceReader : maxengine::FileReader
    {
        std::unique_ptr<AudioFormatReader> r;
        AudioBuffer<float> buf;
        double sampleRate() const override { return r->sampleRate; }
        int channels() const override { return jmin (2, (int) r->numChannels); }
        long long frames() const override { return r->lengthInSamples; }
        bool read (long long start, int n, float* const* dest) override
        {
            buf.setSize ((int) r->numChannels, n, false, false, true);
            if (! r->read (&buf, 0, n, start, true, true)) return false;
            for (int c = 0; c < channels(); ++c) std::memcpy (dest[c], buf.getReadPointer (c), (size_t) n * sizeof (float));
            return true;
        }
    };

    // One of the app's plug-ins (Max Studio's own or a hosted one) behind the engine's Processor: the bridge for the
    // time both engines live side by side. The plug-in instance is the project's own, so this may only run while
    // today's engine is not playing the project (run() holds its render status).
    struct TeProcessor : maxengine::Processor
    {
        te::Plugin::Ptr plugin;
        double rate = 48000; bool ready = false;
        AudioBuffer<float> buf; te::MidiMessageArray midi;
        explicit TeProcessor (te::Plugin::Ptr p) : plugin (std::move (p)) {}
        ~TeProcessor() override { if (ready && plugin != nullptr) plugin->baseClassDeinitialise(); }
        void prepare (double sampleRate, int maxBlock) override
        {
            rate = sampleRate;
            plugin->baseClassInitialise ({ te::TimePosition(), sampleRate, maxBlock });
            plugin->reset();
            ready = true;
            if (plugin->getSidechainSourceID().isValid()) wide.setSize (8, jmax (1, maxBlock));
            auto& pm = plugin->engine.getPluginManager();
            const bool fine = plugin->isAutomationNeeded() && (! pm.canUseFineGrainAutomation || pm.canUseFineGrainAutomation (*plugin));
            piece = fine ? jmax (128, 128 * roundToInt (sampleRate / 44100.0)) : (1 << 30);
            if (const int forced = SystemStats::getEnvironmentVariable ("MAXSTUDIO_EC_SUB", "0").getIntValue(); forced > 0) piece = forced;      // (a test: every plug-in in pieces of this size)
            if (SystemStats::getEnvironmentVariable ("MAXSTUDIO_EC_KEEP", {}).isNotEmpty())
                std::cout << "ENGINECHECK plug-in " << plugin->getName() << ": pieces " << (piece > 100000 ? String ("whole blocks") : String (piece)) << ", latency " << latencyFrames() << std::endl;
        }
        int latencyFrames() const override { return jmax (0, roundToInt (plugin->getLatencySeconds() * rate)); }
        // an instrument: it is given the notes of the track's MIDI clips, each at its frame inside the piece it is run in
        bool acceptsMidi() const override { return plugin->isSynth() || plugin->takesMidiInput(); }
        void process (float* l, float* r, int n, const maxengine::ProcessContext& c) override { processMidi (l, r, n, nullptr, 0, c); }
        void processMidi (float* l, float* r, int n, const maxengine::MidiEvent* ev, int count, const maxengine::ProcessContext& c) override
        {
            int e = 0;
            // an automated plug-in is run in pieces of 128 frames (x the rate / 44.1 kHz), its parameters moved before
            // each - the same pieces today's engine cuts, so plug-ins whose sound depends on the block they are given
            // come out the same
            for (int at = 0; at < n; at += piece)
            {
                const int k = jmin (piece, n - at);
                float* chans[2] = { l + at, r + at };
                buf.setDataToReferTo (chans, 2, k);
                midi.clear();
                for (; e < count && ev[e].frame < at + k; ++e)
                    midi.addMidiMessage (MidiMessage (ev[e].status, ev[e].data1, ev[e].data2, (double) (ev[e].frame - at) / rate), (double) (ev[e].frame - at) / rate, te::MPESourceID());
                const auto t0 = te::TimePosition::fromSeconds ((double) (c.timelineFrame + at) / rate);
                te::PluginRenderContext rc (&buf, 0, k, &midi, 0.0, { t0, t0 + te::TimeDuration::fromSeconds ((double) k / rate) },
                                            c.playing, false, c.rendering, false);
                plugin->applyToBufferWithAutomation (rc);
            }
        }
        // with a side-chain: the plug-in is given a wider buffer, its own track's two channels and the key's laid out by
        // the plug-in's wires - as today's engine does it (createSidechainInputNodeForPlugin: wires with a source
        // channel under 2 come from the track, the others from the key); the first two channels are the output
        void processKeyed (float* l, float* r, const float* kl, const float* kr, int n, const maxengine::ProcessContext& c) override
        {
            const int wires = plugin->getNumWires();
            int dest = 2;
            for (int i = 0; i < wires; ++i) if (auto* w = plugin->getWire (i)) dest = jmax (dest, w->destChannelIndex + 1);
            if (wires == 0 || dest > wide.getNumChannels() || n > wide.getNumSamples()) { process (l, r, n, c); return; }     // (no wires: today's engine plays it without the key too)
            for (int ch = 0; ch < dest; ++ch) wide.clear (ch, 0, n);
            for (int i = 0; i < wires; ++i)
                if (auto* w = plugin->getWire (i))
                {
                    const int s = w->sourceChannelIndex, dch = w->destChannelIndex;
                    const float* from = s == 0 ? l : s == 1 ? r : s == 2 ? kl : s == 3 ? kr : nullptr;
                    if (from != nullptr && dch >= 0) wide.addFrom (dch, 0, from, n);
                }
            for (int at = 0; at < n; at += piece)
            {
                const int k = jmin (piece, n - at);
                AudioBuffer<float> view (wide.getArrayOfWritePointers(), dest, at, k);
                midi.clear();
                const auto t0 = te::TimePosition::fromSeconds ((double) (c.timelineFrame + at) / rate);
                te::PluginRenderContext rc (&view, 0, k, &midi, 0.0, { t0, t0 + te::TimeDuration::fromSeconds ((double) k / rate) },
                                            c.playing, false, c.rendering, false);
                plugin->applyToBufferWithAutomation (rc);
            }
            FloatVectorOperations::copy (l, wide.getReadPointer (0), n);
            FloatVectorOperations::copy (r, wide.getReadPointer (1), n);
        }
        AudioBuffer<float> wide;
        int piece = 1 << 30;
    };

    // a fader's dB from its position, in double (the plug-ins' own getVolumeDb() goes through float: 4e-5 dB off, which
    // left the two engines 95 dB apart on a plain project instead of at the rounding floor)
    inline double dbOfFader (float position) { return position > 0.0f ? 20.0 * std::log ((double) position) + 6.0 : -100.0; }

    struct Built
    {
        std::vector<te::Plugin::Ptr> plugins;      // the inserts of the type "te": their "index" is the place here
        maxengine::Project project;
        StringArray notPlayed;        // what our engine leaves out of this project, grouped lines for the report
        int tracks = 0, clips = 0, inserts = 0, midiClips = 0;
        int otherRate = 0;            // clips whose file is at another sample rate than the render (both engines convert, each its own way)
    };

    // the open edit as a Max Engine project at `sampleRate`; everything it cannot carry yet is listed
    inline Built build (te::Edit& e, double sampleRate, double length)
    {
        Built b;
        auto& p = b.project;
        p.sampleRate = sampleRate; p.length = length;
        std::map<String, int> missing;       // reason -> how many
        auto miss = [&missing] (const String& why) { ++missing[why]; };

        const auto law = te::getDefaultPanLaw();
        p.panLaw = (maxengine::PanLaw) jlimit (0, 7, (int) law);
        std::map<te::Track*, int> indexOf;
        struct KeyWish { int track, insert; te::EditItemID from; };
        std::vector<KeyWish> keys;         // side-chains, joined to their tracks once every track has its index
        AudioFormatManager& fm = e.engine.getAudioFileFormatManager().readFormatManager;
        std::map<String, double> rateOf;

        for (auto* t : te::getAllTracks (e))
        {
            auto* at = dynamic_cast<te::AudioTrack*> (t);
            auto* ft = dynamic_cast<te::FolderTrack*> (t);
            if (at == nullptr && ft == nullptr) continue;
            maxengine::Track mt;
            mt.name = t->getName().toStdString();
            mt.folder = ft != nullptr;
            if (auto* parent = t->getParentFolderTrack()) { auto it = indexOf.find (parent); mt.parent = it != indexOf.end() ? it->second : -1; }
            mt.mute = t->isMuted (false); mt.solo = t->isSolo (false);
            if (ft != nullptr && ! ft->isSubmixFolder() && mt.parent < 0) {}      // (a plain folder: its children still go through it at 0 dB - the same sum)
            if (at != nullptr && at->getOutput().getDestinationTrack() != nullptr) miss ("tracks routed into another track");
            if (t->isSoloIsolate (false)) miss ("solo-safe tracks");

            te::VolumeAndPanPlugin* vp = nullptr;
            int vpIndex = -1, index = 0;
            for (auto* pl : t->pluginList) { if (auto* v = dynamic_cast<te::VolumeAndPanPlugin*> (pl)) { vp = v; vpIndex = index; } ++index; }
            if (vp != nullptr)
            {
                mt.volumeDb = dbOfFader (vp->getSliderPos()); mt.pan = vp->getPan();
                if (vp->getPanLaw() != law) miss ("tracks with their own pan law");
                if ((int) vp->state.getProperty ("maxPanMode", 0) != 0 || std::abs ((double) vp->state.getProperty ("maxWidth", 1.0) - 1.0) > 1.0e-6) miss ("stereo pan / width settings");
                if ((bool) vp->state.getProperty (te::IDs::polarity, false)) miss ("polarity switches");
                auto curve = [&] (te::AutomatableParameter::Ptr param, std::vector<maxengine::AutoPoint>& out, bool volume)
                {
                    if (param == nullptr) return;
                    auto& c = param->getCurve();
                    for (int i = 0; i < c.getNumPoints(); ++i)
                    {
                        if (std::abs (c.getPointCurve (i)) > 1.0e-4f) miss ("curved automation segments (played straight)");
                        const float v = c.getPointValue (i);
                        out.push_back ({ c.getPointTime (i).inSeconds(), volume ? dbOfFader (v) : (double) v });
                    }
                };
                curve (vp->volParam, mt.volumeAutomation, true); curve (vp->panParam, mt.panAutomation, false);
            }
            // the chain as the track has it: plug-ins, sends and the fader in their own order
            bool sawFader = false; index = 0;
            for (auto* pl : t->pluginList)
            {
                const int at2 = index++;
                if (pl == vp) { mt.chain.push_back ({ maxengine::Track::Step::fader, 0 }); sawFader = true; continue; }
                if (dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr) continue;
                if (auto* s = dynamic_cast<te::AuxSendPlugin*> (pl))
                {
                    if (s->invertPhase.get()) miss ("sends with the polarity flipped (played as they are)");
                    mt.chain.push_back ({ maxengine::Track::Step::send, (int) mt.sends.size() });
                    mt.sends.push_back ({ s->getBusNumber(), dbOfFader (s->gain->getCurrentValue()), ! sawFader, s->isMute() });
                    continue;
                }
                if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (pl))
                {
                    if (mt.returnBus < 0) mt.returnBus = r->busNumber; else miss ("second returns on one track");
                    if (at2 != 0) miss ("returns that are not first in the track's chain (played as first)");
                    continue;
                }
                if (! pl->isEnabled()) continue;                     // (bypassed: nothing to play)
                if (pl->isMissing()) { miss ("plug-ins that are not loaded"); continue; }
                if (dynamic_cast<te::RackInstance*> (pl) != nullptr) { miss ("rack instances"); continue; }
                if (pl->getSidechainSourceID().isValid()) keys.push_back ({ (int) p.tracks.size(), (int) mt.inserts.size(), pl->getSidechainSourceID() });
                mt.chain.push_back ({ maxengine::Track::Step::insert, (int) mt.inserts.size() });
                mt.inserts.push_back ({ "te", { { "index", (double) b.plugins.size() } } });
                b.plugins.push_back (pl);
                ++b.inserts;
            }
            if (! sawFader) mt.chain.clear();                        // (no fader plug-in: the usual order, the fader at 0 dB)
            if (at != nullptr)
                for (auto* c : at->getClips())
                {
                    if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                    {
                        // notes only: one clip's notes as the clip plays them (a note that starts before the clip's own start - the
                        // clip trimmed from the left - is not played, as today's engine does not play it either)
                        if (mc->isLooping()) { miss ("looped MIDI clips"); continue; }
                        auto& seq = mc->getSequence();
                        if (seq.getNumControllerEvents() > 0 || seq.getNumSysExEvents() > 0) miss ("MIDI controllers, pitch bend and program changes (only notes are played)");
                        if (mc->getMPEMode()) miss ("MPE clips (played as plain notes)");
                        if (! mc->getGrooveTemplate().isEmpty()) miss ("MIDI clips with a groove");
                        if (mc->getQuantisation().isEnabled()) miss ("MIDI clips with live quantise");
                        const auto pos = mc->getPosition();
                        maxengine::MidiClip mm;
                        mm.start = pos.getStart().inSeconds(); mm.length = pos.getLength().inSeconds(); mm.mute = mc->isMuted();
                        const int ch = jlimit (0, 15, mc->getMidiChannel().getChannelNumber() - 1);
                        for (auto* n : seq.getNotes())
                        {
                            const double on = mc->getTimeOfContentBeat (n->getStartBeat()).inSeconds();
                            const double off = mc->getTimeOfContentBeat (n->getEndBeat()).inSeconds();
                            if (on < mm.start - 1.0e-9 || on >= mm.start + mm.length) continue;
                            mm.notes.push_back ({ on - mm.start, off - on, n->getNoteNumber(), n->getVelocity(), ch });
                        }
                        mt.midiClips.push_back (std::move (mm));
                        ++b.midiClips;
                        continue;
                    }
                    auto* w = dynamic_cast<te::WaveAudioClip*> (c);
                    if (w == nullptr) { miss ("clips that are not audio or MIDI"); continue; }
                    const auto file = w->getOriginalFile();
                    const auto key = file.getFullPathName();
                    if (rateOf.find (key) == rateOf.end())
                    {
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (file));
                        rateOf[key] = r != nullptr ? r->sampleRate : 0.0;
                    }
                    if (rateOf[key] <= 0) { miss ("clips whose file cannot be read"); continue; }
                    if (w->getAutoTempo() || w->getWarpTime() || std::abs (w->getSpeedRatio() - 1.0) > 1.0e-9) { miss ("stretched / tempo-following clips"); continue; }
                    if (std::abs (w->getPitchChange()) > 1.0e-4f || w->getAutoPitch()) { miss ("pitch-shifted clips"); continue; }
                    if (w->getIsReversed()) { miss ("reversed clips"); continue; }
                    if (w->isLooping()) { miss ("looped clips"); continue; }
                    if (auto* fx = w->getClipEffects(); fx != nullptr && fx->size() > 0) miss ("clip effects");
                    if (std::abs (w->getPan()) > 1.0e-4f) miss ("clip pan");
                    if (std::abs (rateOf[key] - sampleRate) > 0.5) ++b.otherRate;
                    maxengine::Clip mc;
                    mc.source = key.toStdString();
                    p.sources[mc.source] = mc.source;
                    const auto pos = w->getPosition();
                    mc.start = pos.getStart().inSeconds(); mc.length = pos.getLength().inSeconds(); mc.offset = pos.getOffset().inSeconds();
                    mc.gainDb = w->getGainDB();
                    mc.fadeIn = w->getFadeIn().inSeconds(); mc.fadeOut = w->getFadeOut().inSeconds();
                    mc.fadeInType = (maxengine::Fade) jlimit (1, 4, (int) w->getFadeInType()); mc.fadeOutType = (maxengine::Fade) jlimit (1, 4, (int) w->getFadeOutType());
                    mc.mute = w->isMuted();
                    mt.clips.push_back (mc);
                    ++b.clips;
                }
            indexOf[t] = (int) p.tracks.size();
            p.tracks.push_back (std::move (mt));
            ++b.tracks;
        }
        for (auto& k : keys)
        {
            // (today's engine takes a key from an audio track only - its output after the plug-ins and fader)
            auto* from = dynamic_cast<te::AudioTrack*> (te::findTrackForID (e, k.from));
            auto it = from != nullptr ? indexOf.find (from) : indexOf.end();
            if (it == indexOf.end() || it->second == k.track) { miss ("side-chains from something that is not another audio track (played without the key)"); continue; }
            p.tracks[(size_t) k.track].inserts[(size_t) k.insert].sidechain = it->second;
        }
        if (auto mv = e.getMasterVolumePlugin())
        {
            p.masterVolumeDb = dbOfFader (mv->getSliderPos());
            if (std::abs (mv->getPan()) > 1.0e-4f) miss ("master pan");
            if (mv->volParam != nullptr && mv->volParam->getCurve().getNumPoints() > 0) miss ("master volume automation");
        }
        for (auto* pl : e.getMasterPluginList())
        {
            if (! pl->isEnabled() || dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr) continue;
            if (pl->isMissing() || pl->isSynth() || dynamic_cast<te::RackInstance*> (pl) != nullptr) { miss ("master plug-ins that cannot be played yet"); continue; }
            p.masterInserts.push_back ({ "te", { { "index", (double) b.plugins.size() } } });
            b.plugins.push_back (pl);
            ++b.inserts;
        }
        for (auto& [why, n] : missing) b.notPlayed.add (String (n) + " x " + why);
        return b;
    }

    struct Report
    {
        String error;
        double tracktionSec = 0, maxSec = 0, length = 0, sampleRate = 0;
        maxengine::NullResult null, nullLow;       // the whole band; below 16 kHz
        bool haveLow = false;
        int tracks = 0, clips = 0, midiClips = 0, inserts = 0, latency = 0, otherRate = 0;
        StringArray notPlayed;

        String text() const
        {
            if (error.isNotEmpty()) return error;
            String s;
            s << "Rendered " << String (length, 1) << " s at " << String (sampleRate / 1000.0, 1) << " kHz: " << tracks << " tracks, " << clips << " audio clips, " << midiClips << " MIDI clips, "
              << inserts << " plug-ins" << (latency > 0 ? " (delay compensation " + String (latency) + " frames)" : String()) << ".\n\n";
            s << "Today's engine: " << String (tracktionSec, 2) << " s.   Max Engine: " << String (maxSec, 2) << " s.\n";
            if (null.referenceRmsDb < -120.0) s << "Both renders are silent.\n";
            else if (null.residualRmsDb <= -399.0) s << "The two renders are the same to the last bit.\n";
            else s << "Difference: " << String (null.underReferenceDb, 1) << " dB under the render's level (residual " << String (null.residualRmsDb, 1)
                   << " dBFS, peak " << String (null.residualPeakDb, 1) << " dBFS).\n";
            // today's engine turns the top of the band down in every clip, also in files at the project's own rate
            // (measured in the app on the server, 2026-11-22, 44.1 kHz: -1 dB at 19 - 20 kHz, -7.5 dB at 20 - 21 kHz,
            // -29 dB at 21 - 22 kHz; Max Engine plays such a file as it is) - so the band both play alike is shown too
            if (haveLow && null.referenceRmsDb >= -120.0 && null.residualRmsDb > -399.0 && nullLow.underReferenceDb > null.underReferenceDb + 6.0)
                s << "Below 16 kHz: " << String (nullLow.underReferenceDb, 1) << " dB under. The rest is above: today's engine turns the top of the band down"
                  << " (from about 19 kHz), Max Engine plays the files as they are.\n";
            if (! null.sameLength) s << "(The renders differ in length.)\n";
            if (otherRate > 0) s << otherRate << " clips play files at another sample rate: each engine converts them in its own way, so they do not null"
                                 << " (Max Engine's own conversion error, measured on test sines: 117 - 138 dB under the signal).\n";
            if (notPlayed.isEmpty()) s << "\nMax Engine plays everything in this project.";
            else
            {
                s << "\nNot played by Max Engine yet in this project (so the renders differ by these):\n";
                for (auto& n : notPlayed) s << "  - " << n << "\n";
                s << "\nMax Engine's time is without them.";
            }
            return s;
        }
    };

    // renders with both and compares; on the message thread (the engine's render shows its own progress)
    inline Report run (te::Edit& e)
    {
        Report r;
        r.length = e.getLength().inSeconds();
        if (r.length < 0.1) { r.error = "The project is empty."; return r; }
        r.sampleRate = e.engine.getDeviceManager().getSampleRate();
        if (r.sampleRate < 8000.0) r.sampleRate = 48000.0;
        auto built = build (e, r.sampleRate, r.length);
        r.tracks = built.tracks; r.clips = built.clips; r.midiClips = built.midiClips; r.inserts = built.inserts; r.otherRate = built.otherRate; r.notPlayed = built.notPlayed;

        const auto ref = File::getSpecialLocation (File::tempDirectory).getChildFile ("maxengine_check_reference.wav");
        ref.deleteFile();
        {
            te::Renderer::Parameters p (e);
            p.destFile = ref;
            p.audioFormat = e.engine.getAudioFileFormatManager().getWavFormat();
            p.bitDepth = 32; p.sampleRateForAudio = r.sampleRate; p.blockSizeForAudio = 512;
            p.time = { te::TimePosition(), te::TimePosition::fromSeconds (r.length) };
            p.endAllowance = {};
            for (int i = 0; i < te::getAllTracks (e).size(); ++i) p.tracksToDo.setBit (i);
            p.usePlugins = true; p.useMasterPlugins = true;
            p.realTimeRender = false; p.canRenderInMono = false; p.mustRenderInMono = false;
            p.trimSilenceAtEnds = false; p.shouldNormalise = false; p.shouldNormaliseByRMS = false; p.ditheringEnabled = false;
            p.checkNodesForAudio = false;
            const auto t0 = Time::getMillisecondCounterHiRes();
            const auto done = te::Renderer::renderToFile ("Max Engine check: today's engine", p);
            r.tracktionSec = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            if (! done.existsAsFile()) { r.error = "The reference render did not finish."; return r; }
        }
        try
        {
            // the plug-ins are the project's own instances: today's engine must not be playing them meanwhile (its
            // playback is taken down for our render, as for its own, and put back after)
            const te::Edit::ScopedRenderStatus renderStatus (e, true);
            te::TransportControl::stopAllTransports (e.engine, false, true);
            maxengine::RenderOptions o;
            o.factory = [&built] (const maxengine::Insert& in) -> std::unique_ptr<maxengine::Processor>
            {
                if (in.type != "te") return nullptr;
                const int k = (int) in.get ("index", -1);
                if (k < 0 || k >= (int) built.plugins.size()) return nullptr;
                return std::make_unique<TeProcessor> (built.plugins[(size_t) k]);
            };
            {
                maxengine::Player::Options po; po.processors = o.factory;        // (only for its latency figure in the report)
                po.readers = [&e] (const std::string& path) -> std::unique_ptr<maxengine::FileReader>
                {
                    auto jr = std::make_unique<JuceReader>();
                    jr->r.reset (e.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (File (String (path))));
                    if (jr->r == nullptr) throw std::runtime_error ("cannot open " + path);
                    return jr;
                };
                r.latency = maxengine::Player (built.project, po).latency();
            }
            o.threads = jmax (0, SystemStats::getNumCpus() - 1);
            AudioFormatManager& fm = e.engine.getAudioFileFormatManager().readFormatManager;
            o.readers = [&fm] (const std::string& path) -> std::unique_ptr<maxengine::FileReader>
            {
                auto jr = std::make_unique<JuceReader>();
                jr->r.reset (fm.createReaderFor (File (String (path))));
                if (jr->r == nullptr) throw std::runtime_error ("cannot open " + path);
                return jr;
            };
            // (today's engine runs the plug-ins for 0.5 s, rounded up to whole blocks, before a render's start - seen
            // on Max Verb, 2026-11-21: 22528 frames at 44.1 kHz; its free-running modulation is that far on at bar 1)
            o.preRollFrames = (long long) std::ceil (0.5 * r.sampleRate / 512.0) * 512;
            const auto t0 = Time::getMillisecondCounterHiRes();
            const auto ours = maxengine::render (built.project, o);
            r.maxSec = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            // the reference back through the app's reader (the engine writes 32-bit float WAV)
            maxengine::Audio reference; reference.sampleRate = r.sampleRate;
            {
                std::unique_ptr<AudioFormatReader> rr (fm.createReaderFor (ref));
                if (rr == nullptr) { r.error = "The reference render cannot be read back."; return r; }
                AudioBuffer<float> buf (2, (int) rr->lengthInSamples);
                rr->read (&buf, 0, (int) rr->lengthInSamples, 0, true, true);
                reference.ch.assign (2, std::vector<float> ((size_t) rr->lengthInSamples));
                for (int c = 0; c < 2; ++c) std::memcpy (reference.ch[(size_t) c].data(), buf.getReadPointer (c), (size_t) rr->lengthInSamples * sizeof (float));
            }
            r.null = maxengine::nullTest (reference, ours);
            if (reference.sampleRate >= 40000.0 && r.null.residualRmsDb > -399.0 && r.null.underReferenceDb < 90.0)
            {
                r.nullLow = maxengine::nullTest (maxengine::lowPassed (reference, 16000.0), maxengine::lowPassed (ours, 16000.0));
                r.haveLow = true;
            }
            // (for looking into a difference: MAXSTUDIO_EC_KEEP=<folder> keeps both renders there)
            if (const auto keep = SystemStats::getEnvironmentVariable ("MAXSTUDIO_EC_KEEP", {}); keep.isNotEmpty())
            {
                maxengine::writeWavFloat (File (keep).getChildFile ("check_today.wav").getFullPathName().toStdString(), reference);
                maxengine::writeWavFloat (File (keep).getChildFile ("check_max.wav").getFullPathName().toStdString(), ours);
            }
        }
        catch (const std::exception& ex) { r.error = String ("Max Engine: ") + ex.what(); }
        ref.deleteFile();
        return r;
    }
}
