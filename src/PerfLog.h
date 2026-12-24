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
// (292, 2026-11-11: the stops still came, half "drawing the main window", half unnamed) with a stop now also:
//   - "PAINT": the components whose own paint() took the longest since the last tick (class, name, size, ms);
//   - "STACK" (Mac): the main thread is sampled every 10 ms while it is stopped - where it was (the most common call
//     chain, our functions and the system's), so an unnamed stop shows whether it is a plug-in window, the system or us;
//   - on opening a project: how long each plug-in took to load (the five slowest).

#include <cxxabi.h>
#if JUCE_MAC
 #include <mach/mach.h>
 #include <pthread.h>
 #include <dlfcn.h>
#endif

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

    // (292) a plug-in's load time (any thread), and the slowest of a project's opening
    struct PluginLoads
    {
        CriticalSection lock;
        std::vector<std::pair<double, String>> v;
        bool on = false;
        static PluginLoads& get() { static PluginLoads p; return p; }
        void begin() { const ScopedLock sl (lock); v.clear(); on = true; }
        String end()
        {
            const ScopedLock sl (lock);
            on = false;
            if (v.empty()) return {};
            double total = 0; for (auto& x : v) total += x.first;
            std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            StringArray top;
            for (size_t i = 0; i < jmin ((size_t) 6, v.size()); ++i) top.add (v[i].second + " " + String (roundToInt (v[i].first)) + " ms");
            return String ((int) v.size()) + " plug-ins loaded in " + String (roundToInt (total)) + " ms, the slowest: " + top.joinIntoString (", ");
        }
    };
    inline String shortName (String n)
    {
        for (auto* pre : { "tracktion::engine::", "tracktion::", "juce::", "(anonymous namespace)::" }) n = n.replace (pre, "");
        int depth = 0;
        for (int i = 0; i < n.length(); ++i)
        {
            const auto ch = n[i];
            if (ch == '<') ++depth; else if (ch == '>') --depth;
            else if (ch == '(' && depth == 0 && i > 0) { n = n.substring (0, i); break; }
        }
        return n.length() > 70 ? n.substring (0, 70) + "..." : n;
    }
    inline String demangled (const char* raw)
    {
        if (raw == nullptr) return {};
        int st = 0;
        if (char* d = abi::__cxa_demangle (raw, nullptr, nullptr, &st)) { String r (d); std::free (d); return r; }
        return raw;
    }

    // (292) who painted what since the last 20 Hz tick: own paint() time per component (JUCE's paint diagnostics)
    class PaintWatch : private ComponentListener
    {
    public:
        ~PaintWatch() override { for (auto* c : on) c->removeComponentListener (this); }
        void scan()
        {
            for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i)
                if (auto* c = Desktop::getInstance().getComponent (i)) scan (*c);
        }
        void clear() { items.clear(); paints = 0; totalMs = 0; }
        String report() const
        {
            auto v = items;
            std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            StringArray s;
            for (size_t i = 0; i < jmin ((size_t) 5, v.size()); ++i) s.add (v[i].second + " " + String (v[i].first, 1) + " ms");
            return String (paints) + " paints, " + String (roundToInt (totalMs)) + " ms in paint()" + (s.isEmpty() ? String() : ": " + s.joinIntoString (", "));
        }
    private:
        std::set<Component*> on;
        std::vector<std::pair<double, String>> items;
        int paints = 0;
        double totalMs = 0;
        void scan (Component& c)
        {
            if (on.insert (&c).second) c.addComponentListener (this);
            for (auto* ch : c.getChildren()) scan (*ch);
        }
        void componentPainted (Component& c, const ComponentPaintDiagnostics& d) override
        {
            const double ms = d.paintDuration.get<std::chrono::duration<double, std::milli>>()
                            + d.paintOverChildrenDuration.get<std::chrono::duration<double, std::milli>>();
            ++paints; totalMs += ms;
            if (ms < 2.0 || items.size() > 400) return;
            items.push_back ({ ms, shortName (demangled (typeid (c).name())) + (c.getName().isNotEmpty() ? " \"" + c.getName().substring (0, 24) + "\"" : String())
                                   + " " + String (c.getWidth()) + "x" + String (c.getHeight()) });
        }
        void componentBeingDeleted (Component& c) override { on.erase (&c); }
    };

    class Monitor : private Timer, private Thread
    {
    public:
        explicit Monitor (te::Engine& e) : Thread ("Max perf watch"), engine (e)
        {
            last.store (Time::getMillisecondCounterHiRes());
           #if JUCE_MAC
            mainPort = pthread_mach_thread_np (pthread_self());
            stackHi = (uintptr_t) pthread_get_stackaddr_np (pthread_self());
            stackLo = stackHi - (uintptr_t) pthread_get_stacksize_np (pthread_self());
           #endif
            // every plug-in instance made: timed (opening a project lists the slowest)
            auto& pm = engine.getPluginManager();
            if (auto prev = pm.createPluginInstance)
                pm.createPluginInstance = [prev] (const PluginDescription& d, double sr, int bs, String& err)
                {
                    const auto t0 = Time::getMillisecondCounterHiRes();
                    auto r = prev (d, sr, bs, err);
                    auto& L = PluginLoads::get();
                    const ScopedLock sl (L.lock);
                    if (L.on) L.v.push_back ({ Time::getMillisecondCounterHiRes() - t0, d.name });
                    return r;
                };
            startTimer (50);
            startThread (Thread::Priority::low);
            engine.getDeviceManager().deviceManager.addAudioCallback (&callbacks);
            // (2026-11-14, review P5) the audio watch suspends the audio thread to sample it, which disturbs what it
            // measures: off unless asked for (MAX_AUDIO_STACKS=1 in the environment, for a dropout hunt)
            if (SystemStats::getEnvironmentVariable ("MAX_AUDIO_STACKS", {}).getIntValue() > 0)
                audioWatch.startThread (Thread::Priority::highest);
        }
        ~Monitor() override { audioWatch.stopThread (1000); engine.getDeviceManager().deviceManager.removeAudioCallback (&callbacks); stopTimer(); stopThread (2000); }

        std::function<te::Edit*()> edit;          // the open project

    private:
        te::Engine& engine;
        std::atomic<double> last { 0 };
        std::atomic<const char*> stallWhat { nullptr };
        double minuteStart = Time::getMillisecondCounterHiRes(), longest = 0, prevTick = 0, secStart = 0;
        int late = 0, ticks = 0, lastXruns = -1, scanTicks = 39; int held1 = 0, held2 = 0, held3 = 0;
        PaintWatch paintWatch;
        bool wasPlaying = false;
        double playStart = 0;
        StringArray seenThisSecond;               // what the main thread was busy with in the last second (for drops)

        // (302) the audio thread's own rhythm: the time between two callbacks (measured after the engine's own
        // processing, so a long gap is either a late callback or a block that took too long - logged with the drop)
        struct CallbackWatch : public AudioIODeviceCallback
        {
            std::atomic<double> lastMs { 0 }, maxGapMs { 0 }, blockMs { 0 }, longestBlockMs { 0 };
           #if JUCE_MAC
            // (2026-11-13) the device's audio thread, for the audio watch's samples when a callback is late
            std::atomic<mach_port_t> port { 0 };
            std::atomic<uintptr_t> stackLo { 0 }, stackHi { 0 };
            pthread_t seen {};
           #endif
            void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n, const AudioIODeviceCallbackContext&) override
            {
                for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);   // (adds nothing to the mix)
               #if JUCE_MAC
                if (auto self = pthread_self(); ! pthread_equal (self, seen))
                {
                    seen = self;
                    const auto hi = (uintptr_t) pthread_get_stackaddr_np (self);
                    stackHi = hi; stackLo = hi - (uintptr_t) pthread_get_stacksize_np (self);
                    port = pthread_mach_thread_np (self);
                }
               #endif
                const double now = Time::getMillisecondCounterHiRes(), prev = lastMs.exchange (now);
                if (prev > 0) { const double g = now - prev; if (g > maxGapMs.load()) maxGapMs = g; }
            }
            void audioDeviceAboutToStart (AudioIODevice* d) override { blockMs = 1000.0 * d->getCurrentBufferSizeSamples() / jmax (1.0, d->getCurrentSampleRate()); lastMs = 0; maxGapMs = 0; }
            void audioDeviceStopped() override { lastMs = 0; }
        } callbacks;

        // (2026-11-13, the user's dropouts at 1-5 % load) where the AUDIO thread stands when its callback is late:
        // a high-priority watch looks every 1 ms while playing; once the next callback is overdue (1.5 buffers since the
        // last) the audio thread is suspended for a moment and its frame pointers walked (as for the main thread), until
        // the callback comes; the commonest chain is written with the next drop line ("AUDIO STACK")
        struct AudioWatch : public Thread
        {
            explicit AudioWatch (CallbackWatch& c) : Thread ("Max audio watch"), cb (c) {}
            ~AudioWatch() override { stopThread (1000); }
            CallbackWatch& cb;
            std::atomic<bool> playing { false };
            static constexpr int maxS = 40, maxD = 48;
            uintptr_t s[maxS][maxD] {};
            int d[maxS] {}, n = 0;
            CriticalSection reportLock;
            StringArray pending;                  // finished reports, taken by the 1 s tick
            void run() override
            {
                bool late = false; double lateSince = 0;
                while (! threadShouldExit())
                {
                    wait (playing.load() ? 1 : 50);
                    if (! playing.load()) { late = false; n = 0; continue; }
                    const double now = Time::getMillisecondCounterHiRes(), last = cb.lastMs.load(), blk = cb.blockMs.load();
                    if (last <= 0 || blk <= 0) continue;
                    const bool overdue = now - last > blk * 1.5;
                    if (overdue && ! late) { late = true; lateSince = last; n = 0; }
                    if (overdue && late) sample();
                    if (late && ! overdue) { late = false; report (now - lateSince); }
                }
            }
            void sample()
            {
               #if JUCE_MAC && defined (__aarch64__)
                const mach_port_t port = cb.port.load(); const uintptr_t lo = cb.stackLo.load(), hi = cb.stackHi.load();
                if (port == 0 || n >= maxS || hi <= lo) return;
                if (thread_suspend (port) != KERN_SUCCESS) return;
                arm_thread_state64_t st {}; mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
                int k = 0;
                if (thread_get_state (port, ARM_THREAD_STATE64, (thread_state_t) &st, &count) == KERN_SUCCESS)
                {
                    constexpr uintptr_t mask = 0x0000000FFFFFFFFFull;
                    auto* row = s[n];
                    row[k++] = (uintptr_t) arm_thread_state64_get_pc (st) & mask;
                    row[k++] = (uintptr_t) arm_thread_state64_get_lr (st) & mask;
                    uintptr_t fp = (uintptr_t) arm_thread_state64_get_fp (st);
                    while (k < maxD && fp >= lo && fp + 16 <= hi && (fp & 7) == 0)
                    {
                        const uintptr_t next = ((const uintptr_t*) fp)[0], ret = ((const uintptr_t*) fp)[1] & mask;
                        if (ret == 0) break;
                        row[k++] = ret;
                        if (next <= fp) break;
                        fp = next;
                    }
                }
                thread_resume (port);
                if (k > 0) d[n++] = k;
               #endif
            }
            void report (double lateMs)
            {
               #if JUCE_MAC
                if (n < 1) return;
                std::map<String, int> chains, leaves;
                for (int i = 0; i < n; ++i)
                {
                    StringArray c;
                    for (int k = 0; k < d[i]; ++k) { auto nm = nameOf (s[i][k]); if (c.isEmpty() || c[c.size() - 1] != nm) c.add (nm); }
                    ++chains[c.joinIntoString (" < ")]; ++leaves[c[0]];
                }
                auto best = std::max_element (chains.begin(), chains.end(), [] (auto& a, auto& b) { return a.second < b.second; });
                std::vector<std::pair<int, String>> lv; for (auto& x : leaves) lv.push_back ({ x.second, x.first });
                std::sort (lv.begin(), lv.end(), [] (auto& a, auto& b) { return a.first > b.first; });
                StringArray top; for (size_t i = 0; i < jmin ((size_t) 4, lv.size()); ++i) top.add (lv[i].second + " x" + String (lv[i].first));
                const ScopedLock sl (reportLock);
                if (pending.size() < 6)
                    pending.add ("AUDIO STACK callback " + String (lateMs, 1) + " ms late, " + String (n) + " samples (1 ms apart) - where the audio thread stood: "
                                 + top.joinIntoString (", ") + " | the commonest chain (" + String (best->second) + " of " + String (n) + "): " + best->first.substring (0, 1600));
               #endif
                n = 0;
            }
            std::map<uintptr_t, String> names;
            String nameOf (uintptr_t a)
            {
               #if JUCE_MAC
                auto it = names.find (a); if (it != names.end()) return it->second;
                Dl_info info {}; String nm;
                if (dladdr ((const void*) (a > 0 ? a - 1 : a), &info) != 0)
                {
                    String img = info.dli_fname != nullptr ? File (String (info.dli_fname)).getFileName() : String ("?");
                    nm = info.dli_sname != nullptr ? shortName (demangled (info.dli_sname)) : img + "+0x" + String::toHexString ((int64) (a - (uintptr_t) info.dli_fbase));
                    if (! img.startsWith ("Max Studio")) nm << " [" << img << "]";
                }
                else nm = "0x" + String::toHexString ((int64) a);
                return names[a] = nm;
               #else
                return String::toHexString ((int64) a);
               #endif
            }
        };
        AudioWatch audioWatch { callbacks };
        int lastJobs = -1; String lastLatency, lastStretch;

        // the watch: notices a stop while it lasts (the main thread can't tell it about itself)
        void run() override
        {
            bool inStall = false;
            while (! threadShouldExit())
            {
                wait (inStall ? 10 : 50);
                const double gap = Time::getMillisecondCounterHiRes() - last.load();
                if (gap > 150 && ! inStall) { inStall = true; stallWhat.store (current().load()); nSamples = 0; taken = 0; }
                if (gap > 150) sampleMain();
                if (gap <= 150 && inStall) { inStall = false; reportSamples(); }
            }
        }

        // (292, Mac) the main thread's call chain, taken while it is stopped: suspended for a moment, its frame
        // pointers walked inside its own stack (no memory is allocated while it is suspended), resumed
        static constexpr int maxSamples = 60, maxDepth = 40;
        uintptr_t samples[maxSamples][maxDepth] {};
        int depths[maxSamples] {}, nSamples = 0, taken = 0;
        Random rng;
       #if JUCE_MAC
        mach_port_t mainPort = 0;
        uintptr_t stackLo = 0, stackHi = 0;
       #endif
        void sampleMain()
        {
           #if JUCE_MAC && defined (__aarch64__)
            if (mainPort == 0) return;
            // a long stop (opening a project: seconds) keeps an even spread of samples over all of it
            ++taken;
            int slot = nSamples;
            if (nSamples >= maxSamples) { slot = rng.nextInt (taken); if (slot >= maxSamples) return; }
            if (thread_suspend (mainPort) != KERN_SUCCESS) return;
            arm_thread_state64_t st {};
            mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
            int d = 0;
            if (thread_get_state (mainPort, ARM_THREAD_STATE64, (thread_state_t) &st, &count) == KERN_SUCCESS)
            {
                constexpr uintptr_t mask = 0x0000000FFFFFFFFFull;      // (return addresses of the system's arm64e code are signed)
                auto* row = samples[slot];
                row[d++] = (uintptr_t) arm_thread_state64_get_pc (st) & mask;
                row[d++] = (uintptr_t) arm_thread_state64_get_lr (st) & mask;
                uintptr_t fp = (uintptr_t) arm_thread_state64_get_fp (st);
                while (d < maxDepth && fp >= stackLo && fp + 16 <= stackHi && (fp & 7) == 0)
                {
                    const uintptr_t next = ((const uintptr_t*) fp)[0], ret = ((const uintptr_t*) fp)[1] & mask;
                    if (ret == 0) break;
                    row[d++] = ret;
                    if (next <= fp) break;
                    fp = next;
                }
            }
            thread_resume (mainPort);
            if (d > 0) { depths[slot] = d; if (slot == nSamples) ++nSamples; }
           #endif
        }
        void reportSamples()
        {
           #if JUCE_MAC
            if (nSamples < 2) return;
            std::map<uintptr_t, String> names;
            auto nameOf = [&names] (uintptr_t a) -> String
            {
                auto it = names.find (a);
                if (it != names.end()) return it->second;
                Dl_info info {};
                String n;
                if (dladdr ((const void*) (a > 0 ? a - 1 : a), &info) != 0)
                {
                    String img = info.dli_fname != nullptr ? File (String (info.dli_fname)).getFileName() : String ("?");
                    n = info.dli_sname != nullptr ? shortName (demangled (info.dli_sname))
                                                  : img + "+0x" + String::toHexString ((int64) (a - (uintptr_t) info.dli_fbase));
                    if (! img.startsWith ("Max Studio")) n << " [" << img << "]";
                }
                else n = "0x" + String::toHexString ((int64) a);
                names[a] = n;
                return n;
            };
            // the most common chain (as names, the leaf first), and how many samples share it
            std::map<String, int> chains;
            std::map<String, int> leaves;
            for (int i = 0; i < nSamples; ++i)
            {
                StringArray c;
                for (int k = 0; k < depths[i]; ++k) { auto n = nameOf (samples[i][k]); if (c.isEmpty() || c[c.size() - 1] != n) c.add (n); }
                ++chains[c.joinIntoString (" < ")];
                ++leaves[c[0]];
            }
            auto best = std::max_element (chains.begin(), chains.end(), [] (auto& a, auto& b) { return a.second < b.second; });
            std::vector<std::pair<int, String>> lv;
            for (auto& x : leaves) lv.push_back ({ x.second, x.first });
            std::sort (lv.begin(), lv.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            StringArray top;
            for (size_t i = 0; i < jmin ((size_t) 4, lv.size()); ++i) top.add (lv[i].second + " x" + String (lv[i].first));
            write ("STACK " + String (nSamples) + " samples (of " + String (taken) + ", 10 ms apart) - where it stood most: " + top.joinIntoString (", "));
            write ("STACK the commonest chain (" + String (best->second) + " of " + String (nSamples) + "): " + best->first);
           #endif
            nSamples = 0;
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
                write ("PAINT in that time: " + paintWatch.report());
            }
            paintWatch.clear();
            if (++scanTicks >= 40) { scanTicks = 0; paintWatch.scan(); }       // (new components, every 2 s)
            if (auto* w = current().load(); w != nullptr && ! seenThisSecond.contains (w) && seenThisSecond.size() < 6) seenThisSecond.add (w);
            ++ticks;
            if (gap > 60) ++late;
            if (gap > 58) (gap < 67 ? held1 : gap < 83 ? held2 : held3)++;       // (the 50 ms tick came over 8 / 17 / 33 ms late)
            longest = jmax (longest, gap);
            if (now - minuteStart >= 60000.0)
            {
                if (late > 0) write ("SCREEN last minute: " + String (late) + " of " + String (ticks) + " frames late (> 60 ms), the longest " + String ((int) longest) + " ms");
                // (2026-12-23) "free" is felt from about one frame (16 ms): short holds are counted too, and what the playback graph cost
                if (auto& b = te::EditPlaybackContext::buildTimes(); b.count > 0 || held1 + held2 + held3 > 10)
                {
                    write ("FEEL last minute: held 8-17 ms " + String (held1) + "x, 17-33 ms " + String (held2) + "x, longer " + String (held3) + "x"
                           + (b.count > 0 ? "; playback graph made " + String (b.count) + " times, mean " + String ((b.nodesMs + b.prepareMs) / b.count, 1) + " ms (nodes "
                                            + String (b.nodesMs / b.count, 1) + ", prepare " + String (b.prepareMs / b.count, 1) + "), longest " + String (b.longestMs, 1) + " ms" : String()));
                    b = {};
                }
                held1 = held2 = held3 = 0;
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
            audioWatch.playing = playing;
            // (2026-11-13) a plug-in whose latency changed without the host taking it (its track would play early / late):
            // the new value is taken and playback rebuilt
            if (! e->isRendering())              // (not during a render: its graph keeps the latencies it was built with)
            for (auto t : te::getAllTracks (*e))
                for (auto p : t->pluginList)
                    if (auto ext = dynamic_cast<te::ExternalPlugin*> (p))
                    {
                        int before = 0, after = 0;
                        if (ext->refreshLatencyFromInstance (&before, &after))
                            write ("LATENCY changed: " + ext->getName() + " [" + t->getName() + "] " + String (before) + " -> "
                                   + String (after) + " samples, playback rebuilt");
                    }
            {
                // (2026-11-13) the clips the audio thread stretches in real time (warp markers / follow tempo / speed /
                // pitch), written when it changes; and the background render jobs (stretched / reversed proxies)
                int warp = 0, follow = 0, other = 0; StringArray names; std::map<int, int> modes;
                for (auto t : te::getAudioTracks (*e))
                    for (auto c : t->getClips())
                        if (auto a = dynamic_cast<te::AudioClipBase*> (c))
                        {
                            const bool w = a->getWarpTime() && a->getWarpTimeManager().getMarkers().size() > 2;
                            const bool f = a->getAutoTempo(), o = std::abs (a->getSpeedRatio() - 1.0) > 1.0e-4 || std::abs (a->getPitchChange()) > 1.0e-3;
                            if (! (w || f || o)) continue;
                            (w ? warp : f ? follow : other)++;
                            ++modes[(int) a->getActualTimeStretchMode()];
                            if (names.size() < 4) names.add (a->getName() + (w ? " (warp)" : f ? " (follows tempo)" : " (speed / pitch)"));
                        }
                String m; for (auto& [k, v] : modes) m << (m.isEmpty() ? "" : ", ") << te::TimeStretcher::getNameOfMode ((te::TimeStretcher::Mode) k) << " x" << v;
                const String now = String (warp) + "/" + String (follow) + "/" + String (other) + "|" + m;
                if (now != lastStretch)
                {
                    lastStretch = now;
                    write ("STRETCH in real time: " + String (warp) + " warped, " + String (follow) + " following the tempo, " + String (other) + " other"
                           + (m.isNotEmpty() ? " (" + m + ")" : String()) + (names.isEmpty() ? String() : " - " + names.joinIntoString (", ")));
                }
                const int jobs = engine.getRenderManager().getNumJobs();
                if (jobs != lastJobs)
                {
                    StringArray gen;
                    if (jobs > 0)
                        for (auto t : te::getAudioTracks (*e))
                            for (auto c : t->getClips())
                                if (auto a = dynamic_cast<te::AudioClipBase*> (c); a != nullptr && gen.size() < 4 && a->isGeneratingPlaybackFile()) gen.add (a->getName());
                    if (lastJobs >= 0 || jobs > 0)
                        write ("RENDER background jobs " + String (jobs) + (playing ? " (while playing)" : String()) + (gen.isEmpty() ? String() : " - making the playback file of " + gen.joinIntoString (", ")));
                    lastJobs = jobs;
                }
            }
            if (playing && ! wasPlaying)
            {
                int plugins = 0;
                for (auto p : te::getAllPlugins (*e, true)) if (p->isEnabled()) ++plugins;
                write ("PLAY start: " + (dev != nullptr ? dev->getName() + ", " + String ((int) dev->getCurrentSampleRate()) + " Hz, buffer "
                                         + String (dev->getCurrentBufferSizeSamples()) + " (" + String (1000.0 * dev->getCurrentBufferSizeSamples() / jmax (1.0, dev->getCurrentSampleRate()), 1) + " ms)"
                                       : String ("no device"))
                       + ", " + String (plugins) + " plug-ins on, audio threads " + String (engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio())
                       + [this, e]
                         {
                             // input and output on two devices: the system joins them (a "combiner"), which drifts and drops
                             auto st = engine.getDeviceManager().deviceManager.getAudioDeviceSetup();
                             StringArray offline;       // (left in the render's mode: they may crackle)
                             for (auto p : te::getAllPlugins (*e, true))
                                 if (auto x = dynamic_cast<te::ExternalPlugin*> (p)) if (auto* pi = x->getAudioPluginInstance(); pi != nullptr && pi->isNonRealtime()) offline.add (p->getName());
                             return (offline.isEmpty() ? String() : ", STILL OFFLINE: " + offline.joinIntoString (", ")) + String (st.inputDeviceName.isNotEmpty() && st.inputDeviceName != st.outputDeviceName
                                        ? ", INPUT ON ANOTHER DEVICE: " + st.inputDeviceName + " / output " + st.outputDeviceName : String());
                         }());
                // (2026-11-13) every plug-in with a latency: what the delay compensation uses, and what the plug-in says
                // now (they differ = that track plays early / late: "STALE"); written when it changes
                {
                    StringArray lat; bool stale = false;
                    const double sr = dev != nullptr && dev->getCurrentSampleRate() > 0 ? dev->getCurrentSampleRate() : 48000.0;
                    for (auto t : te::getAllTracks (*e))
                        for (auto p : t->pluginList)
                        {
                            const int used = roundToInt (p->getLatencySeconds() * sr);
                            int now = used;
                            if (auto ext = dynamic_cast<te::ExternalPlugin*> (p))
                                if (auto pi = ext->getAudioPluginInstance()) now = pi->getLatencySamples();
                            if (used <= 0 && now <= 0) continue;
                            String item = p->getName() + " [" + t->getName() + "] " + String (used);
                            if (now != used) { item << " STALE (plug-in says " << now << ")"; stale = true; }
                            lat.add (item);
                        }
                    const auto line = lat.joinIntoString (", ");
                    if (line != lastLatency)
                    {
                        lastLatency = line;
                        write (String (stale ? "LATENCY STALE - " : "LATENCY ") + "samples: " + (line.isEmpty() ? String ("none") : line));
                    }
                }
                lastXruns = xr;
                playStart = Time::getMillisecondCounterHiRes();
            }
            if (playing)
            {
                const float cpu = (float) dm.getCpuUsage();
                const int drops = xr >= 0 && lastXruns >= 0 ? xr - lastXruns : 0;
                if (drops > 0 || cpu > 0.7f)
                {
                    String why;
                    if (drops > 0)
                    {
                        const double gap = callbacks.maxGapMs.load(), blk = callbacks.blockMs.load();
                        why << " | " << String ((Time::getMillisecondCounterHiRes() - playStart) / 1000.0, 1) << " s into playback; longest gap between audio callbacks "
                            << String (gap, 1) << " ms (a buffer is " << String (blk, 1) << " ms)"
                            << [&] { auto& t = dm.callbackTimes; return "; from call to call " + String (t.startGapMs.load(), 1) + " ms, the longest block took " + String (t.blockMs.load(), 1) + " ms, waited for the context lock " + String (t.lockMs.load(), 2) + " ms, reading files " + String (engine.getAudioFileManager().cache.getCpuUsage().inSeconds() * 1000.0, 2) + " ms"; }()
                            << [&] { auto& tr = e->getTransport(); return tr.looping ? "; cycle on, " + String (tr.getLoopRange().getLength().inSeconds(), 2) + " s, playhead " + String (tr.getPosition().inSeconds() - tr.getLoopRange().getStart().inSeconds(), 2) + " s after its start" : String ("; playhead at ") + String (tr.getPosition().inSeconds(), 2) + " s"; }()
                            << "; main thread: " << (seenThisSecond.isEmpty() ? String ("idle / drawing") : seenThisSecond.joinIntoString (", "));
                    }
                    write ("PLAY load " + String (roundToInt (cpu * 100)) + " %" + (drops > 0 ? ", " + String (drops) + " buffers DROPPED" : String()) + " - most time: " + topPlugins (*e) + why);
                }
            }
            {
                StringArray ps; { const ScopedLock sl (audioWatch.reportLock); ps.swapWith (audioWatch.pending); }
                for (auto& l : ps) write (l);
            }
            callbacks.maxGapMs = 0;
            { auto& t = engine.getDeviceManager().callbackTimes; t.startGapMs = 0; t.blockMs = 0; t.lockMs = 0; }
            seenThisSecond.clear();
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
