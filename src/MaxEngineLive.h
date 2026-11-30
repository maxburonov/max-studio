#pragma once
// included from Main.cpp, after MaxEngineCheck.h
// Max Engine in real time (docs/engine/PLAN.md round seven; user 2026-12-01 "Dvijokni davom ettir"): the open project is turned into a
// Max Engine project (the same build() as the check) and played through the audio device by OUR Player, while today's engine is taken
// down for the project (its plug-in instances are ours meanwhile). EXPERIMENTAL and separate: today's Play button is not touched; this is
// Action List > "Max Engine: Play This Project" / "Max Engine: Stop". The project is a snapshot made at Play: edit, Stop, Play again.
// What is not there yet: the app's meters (they follow today's engine), recording, the click, loop, following the tempo track live.
namespace MaxEngineLive
{
    class Session : public AudioIODeviceCallback, private Timer
    {
    public:
        std::function<void (const String&)> onStatus;

        static Session*& current() { static Session* s = nullptr; return s; }
        bool isRunning() const { return running.load(); }
        ~Session() override { stop(); if (current() == this) current() = nullptr; }

        // "" = playing, else why not. Takes a moment: the sources are opened and the plug-ins prepared here, on the message thread.
        String start (te::Edit& e)
        {
            stop();
            auto& dm = e.engine.getDeviceManager().deviceManager;
            auto* device = dm.getCurrentAudioDevice();
            if (device == nullptr) return "No audio device is open.";
            const double sr = device->getCurrentSampleRate();
            const int bufferSize = jmax (32, device->getCurrentBufferSizeSamples());
            edit = &e;
            const double startSec = e.getTransport().getPosition().inSeconds();
            lengthSec = jmax (1.0, e.getLength().inSeconds());
            if (e.getTransport().isPlaying()) e.getTransport().stop (false, false);
            try
            {
                built = std::make_unique<MaxEngineCheck::Built> (MaxEngineCheck::build (e, sr, lengthSec));
                // (today's engine is taken down for this project; the plug-in instances are the project's own)
                renderStatus = std::make_unique<te::Edit::ScopedRenderStatus> (e, true);
                te::TransportControl::stopAllTransports (e.engine, false, true);
                maxengine::Player::Options po;
                po.maxBlockSize = jmax (512, bufferSize);
                po.threads = jmax (0, jmin (3, SystemStats::getNumCpus() - 1));
                po.realTime = true;
                auto* b = built.get();
                po.processors = [b] (const maxengine::Insert& in) -> std::unique_ptr<maxengine::Processor>
                {
                    if (in.type != "te") return nullptr;
                    const int k = (int) in.get ("index", -1);
                    if (k < 0 || k >= (int) b->plugins.size()) return nullptr;
                    return std::make_unique<MaxEngineCheck::TeProcessor> (b->plugins[(size_t) k]);
                };
                AudioFormatManager* fm = &e.engine.getAudioFileFormatManager().readFormatManager;
                po.readers = [fm] (const std::string& path) -> std::unique_ptr<maxengine::FileReader>
                {
                    auto jr = std::make_unique<MaxEngineCheck::JuceReader>();
                    jr->r.reset (fm->createReaderFor (File (String (path))));
                    if (jr->r == nullptr) throw std::runtime_error ("cannot open " + path);
                    return jr;
                };
                player = std::make_unique<maxengine::Player> (built->project, po);
                maxBlock = po.maxBlockSize;
                left.assign ((size_t) maxBlock, 0.0f); right.assign ((size_t) maxBlock, 0.0f);
                builtRate = sr; rateMismatch.store (false);
                player->setPosition ((long long) std::llround (startSec * sr));
                player->setPlaying (true);
            }
            catch (const std::exception& ex) { teardown(); return String ("Max Engine could not start: ") + ex.what(); }
            running.store (true);
            dm.addAudioCallback (this);
            current() = this;
            startTimerHz (30);
            if (onStatus) onStatus ("Max Engine is playing (experimental): " + String (built->tracks) + " tracks, " + String (built->clips) + " clips"
                                    + (built->notPlayed.isEmpty() ? String() : ", " + String (built->notPlayed.size()) + " things it does not play yet"));
            return {};
        }

        void stop()
        {
            if (edit == nullptr) return;
            stopTimer();
            running.store (false);
            if (edit != nullptr) edit->engine.getDeviceManager().deviceManager.removeAudioCallback (this);     // (waits for a running callback)
            const auto under = player != nullptr ? player->underruns() : 0LL;
            const double at = player != nullptr ? (double) player->position() / jmax (1.0, builtRate) : 0.0;
            auto* e = edit;
            teardown();
            if (e != nullptr) e->getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, at)));
            if (onStatus) onStatus ("Max Engine stopped" + (under > 0 ? " - " + String ((double) under / jmax (1.0, builtRate), 2) + " s of the disk was late (played as silence)" : String()));
        }

        // for the test hook
        long long underruns() const { return player != nullptr ? player->underruns() : 0; }
        double seconds() const { return player != nullptr ? (double) player->position() / jmax (1.0, builtRate) : 0.0; }

        void audioDeviceAboutToStart (AudioIODevice* d) override { if (d != nullptr && std::abs (d->getCurrentSampleRate() - builtRate) > 0.5) rateMismatch.store (true); }
        void audioDeviceStopped() override {}
        void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int nOut, int n, const AudioIODeviceCallbackContext&) override
        {
            for (int c = 0; c < nOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
            if (! running.load() || rateMismatch.load() || player == nullptr || nOut < 1) return;
            for (int at = 0; at < n; at += maxBlock)
            {
                const int k = jmin (maxBlock, n - at);
                player->process (left.data(), right.data(), k);
                if (out[0] != nullptr) FloatVectorOperations::copy (out[0] + at, left.data(), k);
                if (nOut > 1 && out[1] != nullptr) FloatVectorOperations::copy (out[1] + at, right.data(), k);
                else if (out[0] != nullptr) FloatVectorOperations::add (out[0] + at, right.data(), k);       // (a mono device: both sides on the one)
            }
        }

    private:
        te::Edit* edit = nullptr;
        std::unique_ptr<MaxEngineCheck::Built> built;
        std::unique_ptr<te::Edit::ScopedRenderStatus> renderStatus;
        std::unique_ptr<maxengine::Player> player;
        std::vector<float> left, right;
        int maxBlock = 512; double builtRate = 48000.0, lengthSec = 1.0;
        std::atomic<bool> running { false }, rateMismatch { false };

        void teardown()
        {
            player.reset();
            renderStatus.reset();         // (today's engine is put back)
            built.reset();
            edit = nullptr;
        }
        // the playhead follows what is heard; the end of the project stops it; a changed device rate stops it
        void timerCallback() override
        {
            if (edit == nullptr || player == nullptr) return;
            const double t = seconds();
            edit->getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, t)));
            if (rateMismatch.load()) { if (onStatus) onStatus ("Max Engine stopped: the audio device's sample rate changed"); stop(); return; }
            if (t > lengthSec + 2.0) stop();
        }
    };
}
