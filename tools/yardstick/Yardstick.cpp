// Max Yardstick (docs/engine/PLAN.md part 0): the reference renders. Reads the test projects (tests/engine/cases/*.json),
// builds each as a Tracktion edit and renders it with Tracktion Engine - what Max Studio plays today. Our engine's
// render of the same file is null-tested against it (tests/engine/run.sh).
//   max_yardstick <cases dir> <out dir>
//   max_yardstick tempo <tempo cases dir> <out dir> go      Tracktion's tempo map as tables (part 1)
#include <JuceHeader.h>

namespace te = tracktion;

struct RunUI : public te::UIBehaviour
{
    // the render job on its own thread while this (the message) thread keeps dispatching, as in the app
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
    {
        struct T : public juce::Thread
        {
            T (te::ThreadPoolJobWithProgress& j) : juce::Thread ("render"), job (j) {}
            void run() override { while (! threadShouldExit() && job.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {} }
            te::ThreadPoolJobWithProgress& job;
        } t (job);
        t.startThread();
        while (t.isThreadRunning()) juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }
    void showWarningMessage (const juce::String& m) override { std::cout << "  WARNING " << m << std::endl; }
};

static bool renderCase (te::Engine& engine, const juce::File& json, const juce::File& out)
{
    const auto j = juce::JSON::parse (json);
    if (! j.isObject()) { std::cout << "cannot read " << json.getFullPathName() << std::endl; return false; }
    const double sr = j.getProperty ("sampleRate", 48000.0), length = j.getProperty ("length", 0.0);
    const juce::String lawName = j.getProperty ("panLaw", "linear").toString();
    const juce::StringArray laws { "linear", "-2.5", "-3", "-4.5", "-6", "-3c", "-4.5c", "-6c" };
    const auto law = (te::PanLaw) juce::jmax (0, laws.indexOf (lawName));

    auto edit = te::Edit::createSingleTrackEdit (engine);
    for (auto* t : te::getAudioTracks (*edit)) edit->deleteTrack (t);
    auto tracks = j.getProperty ("tracks", {});
    const int n = tracks.isArray() ? tracks.size() : 0;
    auto sources = j.getProperty ("sources", {});
    // the tracks in file order; a track with a parent goes inside that folder, after its last child so far
    juce::Array<te::Track*> made; juce::Array<te::Track*> lastChild;
    te::Track* lastTop = nullptr;
    for (int i = 0; i < n; ++i)
    {
        auto tj = tracks[i];
        const int parent = (int) tj.getProperty ("parent", -1);
        te::Track* parentTrack = parent >= 0 ? made[parent] : nullptr;
        auto at = parent < 0 && lastTop == nullptr ? te::TrackInsertPoint::getEndOfTracks (*edit)
                                                   : te::TrackInsertPoint (parentTrack, parent >= 0 ? lastChild[parent] : lastTop);
        te::Track::Ptr created;
        if ((bool) tj.getProperty ("folder", false)) created = edit->insertNewFolderTrack (at, nullptr, true);      // a submix folder, as the app makes them
        else created = edit->insertNewAudioTrack (at, nullptr);
        if (created == nullptr) { std::cout << "  no track " << i << std::endl; return false; }
        made.add (created.get()); lastChild.add (nullptr);
        if (parent >= 0) lastChild.set (parent, created.get()); else lastTop = created.get();
        created->setName (tj.getProperty ("name", "Track").toString());

        te::VolumeAndPanPlugin* vp = nullptr;
        for (auto* pl : created->pluginList) if (auto* v = dynamic_cast<te::VolumeAndPanPlugin*> (pl)) vp = v;
        if (vp != nullptr)
        {
            vp->setPanLaw (law);
            vp->setVolumeDb ((float) (double) tj.getProperty ("volumeDb", 0.0));
            vp->setPan ((float) (double) tj.getProperty ("pan", 0.0));
        }
        // automation: points on the fader's and the pan's curves (the volume in the fader's own scale, as the app writes it)
        if (vp != nullptr)
        {
            auto va = tj.getProperty ("volumeAutomation", {}); auto pa = tj.getProperty ("panAutomation", {});
            for (int k = 0; va.isArray() && k < va.size(); ++k)
                vp->volParam->getCurve().addPoint (te::TimePosition::fromSeconds ((double) va[k].getProperty ("time", 0.0)),
                                                   te::decibelsToVolumeFaderPosition ((float) (double) va[k].getProperty ("db", 0.0)), 0.0f, nullptr);
            for (int k = 0; pa.isArray() && k < pa.size(); ++k)
                vp->panParam->getCurve().addPoint (te::TimePosition::fromSeconds ((double) pa[k].getProperty ("time", 0.0)),
                                                   (float) (double) pa[k].getProperty ("pan", 0.0), 0.0f, nullptr);
        }
        // inserts before the fader. "latency": Tracktion's own latency tester (a delay that reports itself)
        auto inserts = tj.getProperty ("inserts", {});
        for (int k = 0; inserts.isArray() && k < inserts.size(); ++k)
        {
            if (inserts[k].getProperty ("type", "").toString() != "latency") { std::cout << "  no reference for the insert type " << inserts[k].getProperty ("type", "").toString() << std::endl; return false; }
            if (auto lp = dynamic_cast<te::LatencyPlugin*> (edit->getPluginCache().createNewPlugin (te::LatencyPlugin::xmlTypeName, {}).get()))
            {
                lp->latencyTimeSeconds = (float) ((double) inserts[k].getProperty ("frames", 0.0) / sr);
                created->pluginList.insertPlugin (*lp, vp != nullptr ? created->pluginList.indexOf (vp) : -1, nullptr);
            }
            else { std::cout << "  no latency plug-in" << std::endl; return false; }
        }
        created->setMute ((bool) tj.getProperty ("mute", false));
        created->setSolo ((bool) tj.getProperty ("solo", false));
        // a bus track: the return first in its chain (as the app's "make this track a bus")
        if (const int bus = (int) tj.getProperty ("returnBus", -1); bus >= 0)
            if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (edit->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
            { ret->busNumber = bus; created->pluginList.insertPlugin (*ret, 0, nullptr); }
        // sends: before the fader ("pre") or right after it (the app's taps)
        auto sends = tj.getProperty ("sends", {});
        for (int k = 0; sends.isArray() && k < sends.size(); ++k)
            if (auto sp = dynamic_cast<te::AuxSendPlugin*> (edit->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
            {
                sp->busNumber = (int) sends[k].getProperty ("bus", 0);
                const int vi = vp != nullptr ? created->pluginList.indexOf (vp) : -1;
                created->pluginList.insertPlugin (*sp, vi < 0 ? -1 : ((bool) sends[k].getProperty ("pre", false) ? vi : vi + 1), nullptr);
                sp->setGainDb ((float) (double) sends[k].getProperty ("gainDb", 0.0));
                if ((bool) sends[k].getProperty ("mute", false)) sp->setMute (true);
            }
        auto* t = dynamic_cast<te::AudioTrack*> (created.get());
        if (t == nullptr) continue;
        auto clips = tj.getProperty ("clips", {});
        for (int k = 0; clips.isArray() && k < clips.size(); ++k)
        {
            auto cj = clips[k];
            const auto file = json.getParentDirectory().getChildFile (sources.getProperty (juce::Identifier (cj.getProperty ("source", "").toString()), "").toString());
            const double start = cj.getProperty ("start", 0.0), len = cj.getProperty ("length", 0.0), off = cj.getProperty ("offset", 0.0);
            auto c = t->insertWaveClip (file.getFileNameWithoutExtension(), file,
                                        { { te::TimePosition::fromSeconds (start), te::TimePosition::fromSeconds (start + len) }, te::TimeDuration::fromSeconds (off) }, false);
            if (c == nullptr) { std::cout << "  no clip for " << file.getFullPathName() << std::endl; return false; }
            c->setAutoTempo (false); c->setAutoPitch (false);
            // as the app sets every clip (its ClipDefaults, and old projects moved over on opening): a file at another
            // sample rate is converted with the engine's medium sinc, not its default Lagrange
            c->setResamplingQuality (te::ResamplingQuality::sincMedium);
            c->setGainDB ((float) (double) cj.getProperty ("gainDb", 0.0));
            c->setFadeInType ((te::AudioFadeCurve::Type) (int) cj.getProperty ("fadeInType", 1));
            c->setFadeOutType ((te::AudioFadeCurve::Type) (int) cj.getProperty ("fadeOutType", 1));
            c->setFadeIn (te::TimeDuration::fromSeconds ((double) cj.getProperty ("fadeIn", 0.0)));
            c->setFadeOut (te::TimeDuration::fromSeconds ((double) cj.getProperty ("fadeOut", 0.0)));
            c->setMuted ((bool) cj.getProperty ("mute", false));
            // (2026-12-01, engine round eight) a reversed clip, a looped one (the loop in seconds of the SOURCE, from `loopStart`), a clip pan
            if ((bool) cj.getProperty ("reversed", false))
            {
                c->setIsReversed (true);
                // the reference plays a reversed COPY of the file, rendered in the background: wait for it (up to 30 s)
                c->beginRenderingNewProxyIfNeeded();
                for (int w = 0; w < 600 && c->isGeneratingPlaybackFile() && ! te::AudioFile (engine, c->getPlaybackFile().getFile()).isValid(); ++w)
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            }
            if ((double) cj.getProperty ("loopLength", 0.0) > 0.0)
            {
                const double ls = cj.getProperty ("loopStart", 0.0), ll = cj.getProperty ("loopLength", 0.0);
                c->setLoopRange ({ te::TimePosition::fromSeconds (ls), te::TimePosition::fromSeconds (ls + ll) });
            }
            c->setPan ((float) (double) cj.getProperty ("pan", 0.0));
        }
    }
    if (auto mv = edit->getMasterVolumePlugin()) { mv->setVolumeDb ((float) (double) j.getProperty ("masterVolumeDb", 0.0)); mv->setPan (0.0f); }

    te::Renderer::Parameters p (*edit);
    p.destFile = out;
    p.audioFormat = engine.getAudioFileFormatManager().getWavFormat();
    p.bitDepth = 32; p.sampleRateForAudio = sr; p.blockSizeForAudio = 512;
    p.time = { te::TimePosition(), te::TimePosition::fromSeconds (length) };
    p.endAllowance = {};
    for (int i = 0; i < te::getAllTracks (*edit).size(); ++i) p.tracksToDo.setBit (i);
    p.usePlugins = true; p.useMasterPlugins = true;
    p.realTimeRender = false; p.canRenderInMono = false; p.mustRenderInMono = false;
    p.trimSilenceAtEnds = false; p.shouldNormalise = false; p.shouldNormaliseByRMS = false; p.ditheringEnabled = false;
    p.checkNodesForAudio = false;
    out.deleteFile();
    const auto done = te::Renderer::renderToFile ("yardstick", p);
    return done.existsAsFile();
}

// the beat's length follows the time signature's note or not, as the tempo case asks (the app has it as a setting)
static bool beatIsSignatureNote = false;
struct Behaviour : public te::EngineBehaviour
{
    bool lengthOfOneBeatDependsOnTimeSignature() override { return beatIsSignatureNote; }
};

// a tempo case -> Tracktion's own table "beat seconds bar beatInBar"
static bool tempoCase (te::Engine& engine, const juce::File& json, const juce::File& out)
{
    const auto j = juce::JSON::parse (json);
    if (! j.isObject()) return false;
    beatIsSignatureNote = (bool) j.getProperty ("beatIsSignatureNote", false);
    auto edit = te::Edit::createSingleTrackEdit (engine);
    auto& ts = edit->tempoSequence;
    auto tempos = j.getProperty ("tempos", {}); auto sigs = j.getProperty ("sigs", {});
    for (int i = 0; sigs.isArray() && i < sigs.size(); ++i)
    {
        const double beat = sigs[i].getProperty ("beat", 0.0);
        auto sig = beat <= 0 ? te::TimeSigSetting::Ptr (ts.getTimeSig (0)) : ts.insertTimeSig (te::BeatPosition::fromBeats (beat));
        if (sig != nullptr) sig->setStringTimeSig (sigs[i].getProperty ("numerator", 4).toString() + "/" + sigs[i].getProperty ("denominator", 4).toString());
    }
    for (int i = 0; tempos.isArray() && i < tempos.size(); ++i)
    {
        const double beat = tempos[i].getProperty ("beat", 0.0), bpm = tempos[i].getProperty ("bpm", 120.0);
        const float curve = (float) (double) tempos[i].getProperty ("curve", 1.0);
        if (beat <= 0) ts.getTempo (0)->set (te::BeatPosition(), bpm, curve, false);
        else ts.insertTempo (te::BeatPosition::fromBeats (beat), bpm, curve);
    }
    auto r = j.getProperty ("beats", {});
    juce::String text;
    for (double b = r[0]; b <= (double) r[1] + 1.0e-9; b += (double) r[2])
    {
        const auto t = ts.toTime (te::BeatPosition::fromBeats (b));
        const auto bb = ts.toBarsAndBeats (t);
        text << juce::String (b, 6) << " " << juce::String (t.inSeconds(), 9) << " " << bb.bars << " " << juce::String (bb.beats.inBeats(), 6) << "\n";
    }
    return out.replaceWithText (text);
}

int main (int argc, char** argv)
{
    if (argc == 5 && juce::String (argv[1]) == "tempo")
    {
        juce::ScopedJuceInitialiser_GUI gui;
        te::Engine engine { "Max Yardstick", std::make_unique<RunUI>(), std::make_unique<Behaviour>() };
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        const auto outDir = cwd.getChildFile (juce::String::fromUTF8 (argv[3]));
        outDir.createDirectory();
        auto files = cwd.getChildFile (juce::String::fromUTF8 (argv[2])).findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();
        int bad = 0;
        for (auto& f : files)
            if (! tempoCase (engine, f, outDir.getChildFile (f.getFileNameWithoutExtension() + ".tracktion.txt"))) { std::cout << "FAILED " << f.getFileName() << std::endl; ++bad; }
        return bad == 0 && juce::String (argv[4]).isNotEmpty() ? 0 : 1;
    }
    if (argc != 3) { std::cout << "usage: max_yardstick <cases dir> <out dir>" << std::endl; return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    te::Engine engine { "Max Yardstick", std::make_unique<RunUI>(), nullptr };
    engine.getPluginManager().createBuiltInType<te::LatencyPlugin>();
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto cases = cwd.getChildFile (juce::String::fromUTF8 (argv[1])), outDir = cwd.getChildFile (juce::String::fromUTF8 (argv[2]));
    outDir.createDirectory();
    auto files = cases.findChildFiles (juce::File::findFiles, false, "*.json");
    files.sort();
    int bad = 0;
    for (auto& f : files)
    {
        const auto out = outDir.getChildFile (f.getFileNameWithoutExtension() + ".tracktion.wav");
        const bool ok = renderCase (engine, f, out);
        std::cout << (ok ? "rendered " : "FAILED   ") << f.getFileNameWithoutExtension() << std::endl;
        if (! ok) ++bad;
    }
    return bad == 0 ? 0 : 1;
}
