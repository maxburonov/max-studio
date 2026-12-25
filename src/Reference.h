#pragma once
#include "Project.h"

//==============================================================================
// Reference A/B for the master strip.
// A = your mix, B = a reference file played straight to the outputs (it never goes
// through the master FX and is never rendered). B follows the project transport.
// "Level match" plays the reference at the loudness of your mix, so the louder
// track can't win just by being louder.
class ReferencePlayer : private Timer, public ChangeBroadcaster
{
public:
    static ReferencePlayer& get() { static ReferencePlayer r; return r; }

    void attach (Project& p)
    {
        if (project == &p) return;
        project = &p;
        formats.registerBasicFormats();
        p.engine.getDeviceManager().deviceManager.addAudioCallback (&player);
        player.setSource (&monitored);
        startTimerHz (20);
    }

    void detach()
    {
        stopTimer();
        transport.stop();
        transport.setSource (nullptr);
        player.setSource (nullptr);
        if (project != nullptr) project->engine.getDeviceManager().deviceManager.removeAudioCallback (&player);
        project = nullptr;
    }

    bool load (const File& f)
    {
        std::unique_ptr<AudioFormatReader> reader (formats.createReaderFor (f));
        // (2026-12-26, mixer-42) said on the master strip's reference button; the reference that was there stays
        if (reader == nullptr) { error = "Cannot read " + f.getFileName(); sendChangeMessage(); return false; }
        error = {};
        transport.stop();
        transport.setSource (nullptr);
        auto sr = reader->sampleRate;
        source = std::make_unique<AudioFormatReaderSource> (reader.release(), true);
        transport.setSource (source.get(), 32768, &readAhead, sr, 2);
        file = f;
        refLufs = -100.0f;
        // measure the reference loudness in the background
        auto fileCopy = f;
        Thread::launch ([this, fileCopy]
        {
            AudioFormatManager fm; fm.registerBasicFormats();
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (fileCopy));
            auto l = r ? LoudnessMeter::measureFile (*r) : -100.0f;
            MessageManager::callAsync ([this, l, fileCopy] { if (file == fileCopy) { refLufs = l; sendChangeMessage(); } });
        });
        Settings::get().setValue ("referenceFile", f.getFullPathName());
        sendChangeMessage();
        return true;
    }

    // (2026-12-26, mixer-42) chosen by hand: it belongs to this song and is saved with it. A project without one of its own
    // keeps the last one used, as before
    static inline const Identifier songID { "maxReference" };
    void choose (const File& f)
    {
        if (! load (f) || project == nullptr || project->getEditPtr() == nullptr) return;
        project->getEdit().state.setProperty (songID, f.getFullPathName(), nullptr);
        project->getEdit().markAsChanged();
    }

    void clear()
    {
        if (project != nullptr && project->getEditPtr() != nullptr && project->getEdit().state.hasProperty (songID))
        {
            project->getEdit().state.removeProperty (songID, nullptr);
            project->getEdit().markAsChanged();
        }
        setB (false);
        transport.stop();
        transport.setSource (nullptr);
        source = nullptr;
        file = File(); error = {};
        Settings::get().removeValue ("referenceFile");       // (removed for good, not until the next start)
        sendChangeMessage();
    }

    void setB (bool b)
    {
        playingB = b && source != nullptr;
        MonitorPlugin::silenceForReference = playingB;
        if (! playingB) transport.stop();
        sendChangeMessage();
    }

    bool isB() const                { return playingB; }
    bool hasFile() const            { return source != nullptr; }
    File getFile() const            { return file; }
    float getRefLufs() const        { return refLufs; }
    String getError() const         { return error; }
    bool levelMatch = true;

private:
    // (2026-12-26, mixer-20) Mono and phase (side) are heard on the reference as on the mix (MonitorPlugin does the mix)
    struct Monitored : AudioSource
    {
        explicit Monitored (AudioSource& s) : in (s) {}
        void prepareToPlay (int n, double sr) override { in.prepareToPlay (n, sr); }
        void releaseResources() override { in.releaseResources(); }
        void getNextAudioBlock (const AudioSourceChannelInfo& info) override
        {
            in.getNextAudioBlock (info);
            if (info.buffer == nullptr || info.buffer->getNumChannels() < 2) return;
            auto* l = info.buffer->getWritePointer (0, info.startSample);
            auto* r = info.buffer->getWritePointer (1, info.startSample);
            if (MonitorPlugin::mono)     for (int i = 0; i < info.numSamples; ++i) { const float m = 0.5f * (l[i] + r[i]); l[i] = m; r[i] = m; }
            if (MonitorPlugin::polarity) for (int i = 0; i < info.numSamples; ++i) l[i] = -l[i];
        }
        AudioSource& in;
    };
    Project* project = nullptr;
    String error;
    float mixLufs = -100.0f;          // the mix's loudness that was last sure (see timerCallback)
    bool mixSure = false;
    te::Edit* mixOf = nullptr;        // (compared only)
    AudioFormatManager formats;
    std::unique_ptr<AudioFormatReaderSource> source;
    AudioTransportSource transport;
    Monitored monitored { transport };
    AudioSourcePlayer player;
    TimeSliceThread readAhead { "Reference read-ahead" };
    File file;
    float refLufs = -100.0f;
    bool playingB = false;

    ReferencePlayer() { readAhead.startThread(); }
    ~ReferencePlayer() override { detach(); readAhead.stopThread (1000); }

    void timerCallback() override
    {
        if (project == nullptr || project->getEditPtr() == nullptr) return;
        if (mixOf != project->getEditPtr())           // another project: its own reference, and nothing measured yet
        {
            mixOf = project->getEditPtr(); mixLufs = -100.0f; mixSure = false;
            const String path = project->getEdit().state.getProperty (songID).toString();
            if (path.isNotEmpty() && path != file.getFullPathName())
            {
                setB (false);
                if (const File f (path); f.existsAsFile()) load (f);
                else { transport.setSource (nullptr); source = nullptr; file = File(); error = "Not found: " + path.fromLastOccurrenceOf ("/", false, false); sendChangeMessage(); }
            }
        }
        if (source == nullptr) return;
        auto& tc = project->getEdit().getTransport();

        // level match: bring the reference to the mix loudness
        float gainDb = 0.0f;
        // (2026-12-26, mixer-21) the measurement starts again with every Play: its first 3 seconds say little, so until then
        // the value from before is used (else the reference jumped in level at each start)
        auto& lm = LoudnessMeter::get();
        const float now = lm.integrated > -70.0f ? lm.integrated : lm.shortTerm;
        if (now > -70.0f && (lm.seconds >= 3.0 || ! mixSure)) { mixLufs = now; mixSure = lm.seconds >= 3.0; }
        if (levelMatch && refLufs > -70.0f && mixLufs > -70.0f) gainDb = jlimit (-30.0f, 12.0f, mixLufs - refLufs);
        transport.setGain (Decibels::decibelsToGain (gainDb) * MonitorPlugin::dimGain.load());      // (mixer-20) Dim too

        if (playingB && tc.isPlaying())
        {
            auto len = transport.getLengthInSeconds();
            auto pos = len > 0 ? std::fmod (tc.getPosition().inSeconds(), len) : 0.0;
            if (! transport.isPlaying() || std::abs (transport.getCurrentPosition() - pos) > 0.08)
            {
                transport.setPosition (pos);
                transport.start();
            }
        }
        else if (transport.isPlaying())
            transport.stop();
    }
};
