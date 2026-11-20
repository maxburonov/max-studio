// Max Yardstick (docs/engine/PLAN.md part 0): the reference renders. Reads the test projects (tests/engine/cases/*.json),
// builds each as a Tracktion edit and renders it with Tracktion Engine - what Max Studio plays today. Our engine's
// render of the same file is null-tested against it (tests/engine/run.sh).
//   max_yardstick <cases dir> <out dir>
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
    auto tracks = j.getProperty ("tracks", {});
    const int n = tracks.isArray() ? tracks.size() : 0;
    edit->ensureNumberOfAudioTracks (n);
    auto ats = te::getAudioTracks (*edit);
    auto sources = j.getProperty ("sources", {});
    for (int i = 0; i < n; ++i)
    {
        auto tj = tracks[i]; auto* t = ats[i];
        t->setName (tj.getProperty ("name", "Track").toString());
        if (auto vp = t->getVolumePlugin())
        {
            vp->setPanLaw (law);
            vp->setVolumeDb ((float) (double) tj.getProperty ("volumeDb", 0.0));
            vp->setPan ((float) (double) tj.getProperty ("pan", 0.0));
        }
        t->setMute ((bool) tj.getProperty ("mute", false));
        t->setSolo ((bool) tj.getProperty ("solo", false));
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
            c->setGainDB ((float) (double) cj.getProperty ("gainDb", 0.0));
            c->setFadeInType ((te::AudioFadeCurve::Type) (int) cj.getProperty ("fadeInType", 1));
            c->setFadeOutType ((te::AudioFadeCurve::Type) (int) cj.getProperty ("fadeOutType", 1));
            c->setFadeIn (te::TimeDuration::fromSeconds ((double) cj.getProperty ("fadeIn", 0.0)));
            c->setFadeOut (te::TimeDuration::fromSeconds ((double) cj.getProperty ("fadeOut", 0.0)));
            c->setMuted ((bool) cj.getProperty ("mute", false));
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

int main (int argc, char** argv)
{
    if (argc != 3) { std::cout << "usage: max_yardstick <cases dir> <out dir>" << std::endl; return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    te::Engine engine { "Max Yardstick", std::make_unique<RunUI>(), nullptr };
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
