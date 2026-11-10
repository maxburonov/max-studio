#pragma once
// Performance log (288, 2026-11-11: "the DAW felt heavy" - dropouts while playing, a slow screen, a freeze after
// saving). Nothing is guessed: what happened is written to Logs/perf.log on the Max Studio drive (or the app-data
// folder when the drive is not there), one line per event:
//   - the screen: every stop of the main thread over 150 ms (how long, and what was running then - "save", "backup",
//     "recovery copy", "open plugin window" ... set with PerfLog::Activity), and once a minute how many frames were
//     late (> 60 ms between two 20 Hz ticks) and the longest;
//   - playback: once a second while playing, when the audio device dropped buffers (xruns) or the load was over
//     70 %: the load, the dropped buffers, the buffer size, and the five plug-ins that took the most time
//     (their own CPU meters, % of a buffer) with their tracks; when playback starts: the device and the plug-ins;
//   - saving: how long each save / backup / recovery copy held the screen (the plug-ins' states are asked for there),
//     and on the first save of a run the time of each plug-in's state.
// Included from Main.cpp (after Project.h).

namespace PerfLog
{
    inline File file()
    {
        File drive ("/Volumes/T9/Max Studio/Logs");
        return drive.isDirectory() ? drive.getChildFile ("perf.log")
                                   : File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("perf.log");
    }

    // (any thread) one line; the file is started again when a run begins and kept under 2 MB
    inline void write (const String& s)
    {
        static CriticalSection lock;
        static bool started = false;
        const ScopedLock sl (lock);
        auto f = file();
        if (! started)
        {
            started = true;
            f.getParentDirectory().createDirectory();
            if (f.getSize() > 2 * 1024 * 1024) f.deleteFile();
            f.appendText ("\n==== Max Studio " + String (JUCE_APPLICATION_VERSION_STRING) + "  " + Time::getCurrentTime().toString (true, true) + "  ("
                          + SystemStats::getCpuModel() + ", " + String (SystemStats::getNumCpus()) + " cores)\n");
        }
        f.appendText (Time::getCurrentTime().formatted ("%H:%M:%S.") + String (Time::getCurrentTime().getMilliseconds()).paddedLeft ('0', 3) + "  " + s + "\n");
    }

    // what the main thread is doing now (shown with a stall)
    inline std::atomic<const char*>& current() { static std::atomic<const char*> a { nullptr }; return a; }
    struct Activity
    {
        explicit Activity (const char* what) : prev (current().exchange (what)) {}
        ~Activity() { current().store (prev); }
        const char* prev;
    };

    class Monitor : private Timer, private Thread
    {
    public:
        explicit Monitor (te::Engine& e) : Thread ("Max perf watch"), engine (e)
        {
            last.store (Time::getMillisecondCounterHiRes());
            startTimer (50);
            startThread (Thread::Priority::low);
        }
        ~Monitor() override { stopTimer(); stopThread (2000); }

        std::function<te::Edit*()> edit;          // the open project

    private:
        te::Engine& engine;
        std::atomic<double> last { 0 };
        std::atomic<const char*> stallWhat { nullptr };
        double minuteStart = Time::getMillisecondCounterHiRes(), longest = 0, prevTick = 0, secStart = 0;
        int late = 0, ticks = 0, lastXruns = -1;
        bool wasPlaying = false;

        // the watch: notices a stop while it lasts (the main thread can't tell it about itself)
        void run() override
        {
            bool inStall = false;
            while (! threadShouldExit())
            {
                wait (50);
                const double gap = Time::getMillisecondCounterHiRes() - last.load();
                if (gap > 150 && ! inStall) { inStall = true; stallWhat.store (current().load()); }
                if (gap <= 150) inStall = false;
            }
        }

        void timerCallback() override
        {
            const double now = Time::getMillisecondCounterHiRes();
            const double gap = prevTick > 0 ? now - prevTick : 0;
            prevTick = now;
            last.store (now);
            if (gap > 150)
            {
                auto* w = stallWhat.exchange (nullptr);
                write ("SCREEN stopped " + String ((int) gap) + " ms" + (w != nullptr ? String (" during ") + w : String (" (drawing / a plug-in window / the system)")));
            }
            ++ticks;
            if (gap > 60) ++late;
            longest = jmax (longest, gap);
            if (now - minuteStart >= 60000.0)
            {
                if (late > 0) write ("SCREEN last minute: " + String (late) + " of " + String (ticks) + " frames late (> 60 ms), the longest " + String ((int) longest) + " ms");
                minuteStart = now; late = 0; ticks = 0; longest = 0;
            }
            if (now - secStart >= 1000.0) { secStart = now; everySecond(); }
        }

        void everySecond()
        {
            auto* e = edit ? edit() : nullptr;
            if (e == nullptr) return;
            auto& dm = engine.getDeviceManager();
            auto* dev = dm.deviceManager.getCurrentAudioDevice();
            const bool playing = e->getTransport().isPlaying();
            const int xr = dev != nullptr ? dev->getXRunCount() : -1;
            if (playing && ! wasPlaying)
            {
                int plugins = 0;
                for (auto p : te::getAllPlugins (*e, true)) if (p->isEnabled()) ++plugins;
                write ("PLAY start: " + (dev != nullptr ? dev->getName() + ", " + String ((int) dev->getCurrentSampleRate()) + " Hz, buffer "
                                         + String (dev->getCurrentBufferSizeSamples()) + " (" + String (1000.0 * dev->getCurrentBufferSizeSamples() / jmax (1.0, dev->getCurrentSampleRate()), 1) + " ms)"
                                       : String ("no device"))
                       + ", " + String (plugins) + " plug-ins on, audio threads " + String (engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio()));
                lastXruns = xr;
            }
            if (playing)
            {
                const float cpu = (float) dm.getCpuUsage();
                const int drops = xr >= 0 && lastXruns >= 0 ? xr - lastXruns : 0;
                if (drops > 0 || cpu > 0.7f)
                    write ("PLAY load " + String (roundToInt (cpu * 100)) + " %" + (drops > 0 ? ", " + String (drops) + " buffers DROPPED" : String()) + " - most time: " + topPlugins (*e));
            }
            if (! playing && wasPlaying) write ("PLAY stop");
            lastXruns = xr;
            wasPlaying = playing;
        }

        static String topPlugins (te::Edit& e)
        {
            std::vector<std::pair<double, String>> v;
            for (auto p : te::getAllPlugins (e, true))
                if (p->isEnabled())
                {
                    auto* t = p->getOwnerTrack();
                    v.push_back ({ p->getCpuUsage(), p->getName() + (t != nullptr ? " [" + t->getName() + "]" : String()) });
                }
            std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            StringArray s;
            for (size_t i = 0; i < jmin ((size_t) 5, v.size()); ++i) s.add (v[i].second + " " + String (roundToInt (v[i].first * 100.0)) + " %");
            return s.joinIntoString (", ");
        }
    };
}
