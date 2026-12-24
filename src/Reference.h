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
        player.setSource (&transport);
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
        if (reader == nullptr) return false;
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

    void clear()
    {
        setB (false);
        transport.stop();
        transport.setSource (nullptr);
        source = nullptr;
        file = File();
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
    bool levelMatch = true;

private:
    Project* project = nullptr;
    AudioFormatManager formats;
    std::unique_ptr<AudioFormatReaderSource> source;
    AudioTransportSource transport;
    AudioSourcePlayer player;
    TimeSliceThread readAhead { "Reference read-ahead" };
    File file;
    float refLufs = -100.0f;
    bool playingB = false;

    ReferencePlayer() { readAhead.startThread(); }
    ~ReferencePlayer() override { detach(); readAhead.stopThread (1000); }

    void timerCallback() override
    {
        if (project == nullptr || project->getEditPtr() == nullptr || source == nullptr) return;
        auto& tc = project->getEdit().getTransport();

        // level match: bring the reference to the mix loudness
        float gainDb = 0.0f;
        auto mix = LoudnessMeter::get().integrated > -70.0f ? LoudnessMeter::get().integrated : LoudnessMeter::get().shortTerm;
        if (levelMatch && refLufs > -70.0f && mix > -70.0f) gainDb = jlimit (-30.0f, 12.0f, mix - refLufs);
        transport.setGain (Decibels::decibelsToGain (gainDb));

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
