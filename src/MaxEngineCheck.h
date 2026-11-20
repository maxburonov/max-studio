#pragma once
// included from Main.cpp
#include "maxengine/Player.h"
#include "maxengine/Render.h"

//==============================================================================
// Max Engine: check this project (docs/engine/PLAN.md; user 2026-11-19 "o'zimizni dvijokka o'tishimiz shart").
// The open project is turned into a Max Engine project - what our own engine can play so far - rendered by both
// engines, and the two renders are null-tested. Nothing in the project or in how it plays is changed. The report
// says how far apart the renders are, how long each engine took, and what in THIS project our engine does not play
// yet (plug-ins, MIDI, stretched clips ...) - so the difference can be told from the missing parts.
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

    struct Built
    {
        maxengine::Project project;
        StringArray notPlayed;        // what our engine leaves out of this project, grouped lines for the report
        int tracks = 0, clips = 0;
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
                mt.volumeDb = vp->getVolumeDb(); mt.pan = vp->getPan();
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
                        out.push_back ({ c.getPointTime (i).inSeconds(), volume ? (double) te::volumeFaderPositionToDB (v) : (double) v });
                    }
                };
                curve (vp->volParam, mt.volumeAutomation, true); curve (vp->panParam, mt.panAutomation, false);
            }
            index = 0;
            for (auto* pl : t->pluginList)
            {
                const int at2 = index++;
                if (pl == vp || dynamic_cast<te::LevelMeterPlugin*> (pl) != nullptr) continue;
                if (auto* s = dynamic_cast<te::AuxSendPlugin*> (pl))
                {
                    mt.sends.push_back ({ s->getBusNumber(), (double) s->getGainDb(), vpIndex >= 0 && at2 < vpIndex, s->isMute() });
                    continue;
                }
                if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (pl)) { if (mt.returnBus < 0) mt.returnBus = r->busNumber; else miss ("second returns on one track"); continue; }
                if (! pl->isEnabled()) continue;                     // (bypassed: nothing to play)
                miss (dynamic_cast<te::ExternalPlugin*> (pl) != nullptr ? "plug-ins (hosted)" : "plug-ins (Max Studio's own)");
            }
            if (at != nullptr)
                for (auto* c : at->getClips())
                {
                    auto* w = dynamic_cast<te::WaveAudioClip*> (c);
                    if (w == nullptr) { miss (dynamic_cast<te::MidiClip*> (c) != nullptr ? "MIDI clips" : "clips that are not audio or MIDI"); continue; }
                    const auto file = w->getOriginalFile();
                    const auto key = file.getFullPathName();
                    if (rateOf.find (key) == rateOf.end())
                    {
                        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (file));
                        rateOf[key] = r != nullptr ? r->sampleRate : 0.0;
                    }
                    if (rateOf[key] <= 0) { miss ("clips whose file cannot be read"); continue; }
                    if (std::abs (rateOf[key] - sampleRate) > 0.5) { miss ("clips whose file is at another sample rate"); continue; }
                    if (w->getAutoTempo() || w->getWarpTime() || std::abs (w->getSpeedRatio() - 1.0) > 1.0e-9) { miss ("stretched / tempo-following clips"); continue; }
                    if (std::abs (w->getPitchChange()) > 1.0e-4f || w->getAutoPitch()) { miss ("pitch-shifted clips"); continue; }
                    if (w->getIsReversed()) { miss ("reversed clips"); continue; }
                    if (w->isLooping()) { miss ("looped clips"); continue; }
                    if (auto* fx = w->getClipEffects(); fx != nullptr && fx->size() > 0) miss ("clip effects");
                    if (std::abs (w->getPan()) > 1.0e-4f) miss ("clip pan");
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
        if (auto mv = e.getMasterVolumePlugin())
        {
            p.masterVolumeDb = mv->getVolumeDb();
            if (std::abs (mv->getPan()) > 1.0e-4f) miss ("master pan");
            if (mv->volParam != nullptr && mv->volParam->getCurve().getNumPoints() > 0) miss ("master volume automation");
        }
        for (auto* pl : e.getMasterPluginList()) if (pl->isEnabled()) miss ("master plug-ins");
        for (auto& [why, n] : missing) b.notPlayed.add (String (n) + " x " + why);
        return b;
    }

    struct Report
    {
        String error;
        double tracktionSec = 0, maxSec = 0, length = 0, sampleRate = 0;
        maxengine::NullResult null;
        int tracks = 0, clips = 0;
        StringArray notPlayed;

        String text() const
        {
            if (error.isNotEmpty()) return error;
            String s;
            s << "Rendered " << String (length, 1) << " s at " << String (sampleRate / 1000.0, 1) << " kHz: " << tracks << " tracks, " << clips << " audio clips.\n\n";
            s << "Today's engine: " << String (tracktionSec, 2) << " s.   Max Engine: " << String (maxSec, 2) << " s.\n";
            if (null.referenceRmsDb < -120.0) s << "Both renders are silent.\n";
            else if (null.residualRmsDb <= -399.0) s << "The two renders are the same to the last bit.\n";
            else s << "Difference: " << String (null.underReferenceDb, 1) << " dB under the render's level (residual " << String (null.residualRmsDb, 1)
                   << " dBFS, peak " << String (null.residualPeakDb, 1) << " dBFS).\n";
            if (! null.sameLength) s << "(The renders differ in length.)\n";
            if (notPlayed.isEmpty()) s << "\nMax Engine plays everything in this project.";
            else
            {
                s << "\nNot played by Max Engine yet in this project (so the renders differ by these):\n";
                for (auto& n : notPlayed) s << "  - " << n << "\n";
                s << "\nMax Engine's time is without them - not yet a fair race.";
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
        r.tracks = built.tracks; r.clips = built.clips; r.notPlayed = built.notPlayed;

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
            maxengine::RenderOptions o;
            o.threads = jmax (0, SystemStats::getNumCpus() - 1);
            AudioFormatManager& fm = e.engine.getAudioFileFormatManager().readFormatManager;
            o.readers = [&fm] (const std::string& path) -> std::unique_ptr<maxengine::FileReader>
            {
                auto jr = std::make_unique<JuceReader>();
                jr->r.reset (fm.createReaderFor (File (String (path))));
                if (jr->r == nullptr) throw std::runtime_error ("cannot open " + path);
                return jr;
            };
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
        }
        catch (const std::exception& ex) { r.error = String ("Max Engine: ") + ex.what(); }
        ref.deleteFile();
        return r;
    }
}
