#pragma once
// Intel-only plugins on Apple Silicon (VST3, AU, VST2): each runs in its own "Max Bridge" process (x86-64, under
// Rosetta), like Reaper's bridged plugins. To the engine it is an ordinary plugin of the format "VST3 (Intel)",
// "AU (Intel)" or "VST (Intel)". Plugins that load natively (arm64 / universal) never come here.
// See BRIDGE.md for the design.
#include "bridge/BridgeShm.h"
#include <sys/wait.h>
#include <signal.h>

namespace BridgeSupport
{
    // a key pressed in an Intel plugin's window that belongs to Max Studio (Space = play / stop)
    inline std::function<void (int macKeyCode, double pressedAt)> onHostKey;
    // (2026-12-26, plugins-26) an Intel plug-in's helper stopped: the main window says so (message thread)
    inline std::function<void (const String& pluginName)> onPluginStopped;
    inline std::function<void()> onParamText;                // texts of values came in: what shows them draws again

    // ---- log (like render.log): one line per step that matters
    inline File logFile() { return Settings::appDataDir().getChildFile ("bridge.log"); }
    inline void log (const String& line)
    {
        static CriticalSection lock;
        const ScopedLock sl (lock);
        auto f = logFile();
        if (f.getSize() > 2 * 1024 * 1024) f.deleteFile();
        f.appendText (Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + line + "\n");
    }

    // ---- plugins that crashed or hung the scanner (never scanned again until removed from the list)
    inline File blacklistFile() { return Settings::appDataDir().getChildFile ("bridge-blacklist.txt"); }
    inline StringArray blacklist() { StringArray a; a.addLines (blacklistFile().loadFileAsString()); a.removeEmptyStrings(); return a; }
    inline bool isBlacklisted (const String& path) { return blacklist().contains (path); }
    inline void addToBlacklist (const String& path, const String& why)
    {
        auto a = blacklist();
        if (! a.contains (path)) { a.add (path); blacklistFile().replaceWithText (a.joinIntoString ("\n")); }
        log ("BLACKLIST " + path + " - " + why);
    }
    inline void removeFromBlacklist (const String& path) { auto a = blacklist(); a.removeString (path); blacklistFile().replaceWithText (a.joinIntoString ("\n")); }

    // ---- plugins that do have arm64 code but would not open in Max Studio: bridged from then on (if they have x86-64)
    inline File forcedFile() { return Settings::appDataDir().getChildFile ("bridge-forced.txt"); }
    inline bool isForced (const String& path) { StringArray a; a.addLines (forcedFile().loadFileAsString()); return a.contains (path); }
    inline void force (const String& path)
    {
        StringArray a; a.addLines (forcedFile().loadFileAsString()); a.removeEmptyStrings();
        if (! a.contains (path)) { a.add (path); forcedFile().replaceWithText (a.joinIntoString ("\n")); log ("FORCE-BRIDGE " + path); }
    }

    // a bundle goes through the bridge if it has only Intel code, or it failed natively and has Intel code
    inline bool shouldBridge (const File& bundle)
    {
        if (SystemStats::getEnvironmentVariable ("MAXBRIDGE_FORCE_ALL", {}) == "1") return true;     // tests / debugging
        if (! Settings::get().getBoolValue ("bridge.enabled", true)) return false;                  // Settings > Plugins
        if (MaxBridge::needsBridge (bundle)) return true;
       #if JUCE_MAC && JUCE_ARM
        return isForced (bundle.getFullPathName()) && MaxBridge::archsOf (bundle).x86_64;
       #else
        return false;
       #endif
    }
}

//==============================================================================
class BridgeConnection : public ChildProcessCoordinator
{
public:
    // messages the slave sends by itself, and its end (set any time: a warm spare connection gets them later)
    void setHandlers (std::function<void (int type, MemoryInputStream&)> unasked, std::function<void()> lost)
    {
        const ScopedLock sl (handlerLock);
        onUnasked = std::move (unasked);
        onLost = std::move (lost);
        if (! alive && lostReported && onLost) onLost();      // (a spare that died before it was taken)
    }

    ~BridgeConnection() override { watchdog.reset(); killWorkerProcess(); }

    static File helperExecutable()
    {
        if (auto env = SystemStats::getEnvironmentVariable ("MAXBRIDGE_PATH", {}); env.isNotEmpty()) return File (env);
       #if JUCE_MAC
        auto app = File::getSpecialLocation (File::currentApplicationFile);
        auto inBundle = app.getChildFile ("Contents/Helpers/Max Bridge.app/Contents/MacOS/Max Bridge");
        if (inBundle.existsAsFile()) return inBundle;
        return app.getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("MaxBridge_artefacts/Release/Max Bridge.app/Contents/MacOS/Max Bridge");
       #else
        auto exe = File::getSpecialLocation (File::currentExecutableFile);
        return exe.getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("MaxBridge_artefacts/Release/Max Bridge");
       #endif
    }

    // starts the slave and checks it speaks our protocol
    bool start()
    {
        if (alive) return true;            // (a warm spare is already running)
        auto exe = helperExecutable();
        if (! exe.existsAsFile()) { lastError = "Max Bridge helper not found: " + exe.getFullPathName(); return false; }
        if (! launchWorkerProcess (exe, MaxBridge::commandLineId, 8000, 0)) { lastError = "Max Bridge did not start (is Rosetta installed?)"; return false; }
        alive = true;
        auto r = request (MaxBridge::hello, {}, 15000);
        if (! r) { lastError = "Max Bridge did not answer (Rosetta not installed, or the helper is damaged)"; alive = false; return false; }
        MemoryInputStream in (*r, false);
        auto version = in.readInt();
        slaveArch = in.readString();
        slavePid = in.readInt();
        if (slavePid > 0) watchdog = std::make_unique<Watchdog> (*this);
        if (version != MaxBridge::protocolVersion)
        {
            lastError = "Max Bridge version mismatch (helper " + String (version) + ", app " + String (MaxBridge::protocolVersion) + "): reinstall Max Studio";
            alive = false;
            return false;
        }
        return true;
    }

    bool isAlive() const { return alive.load(); }
    void stopWatching() { watchdog.reset(); lostReported = true; }      // a deliberate shut-down is not a crash

    // a request and its reply (any thread except the audio thread); empty on time-out or a lost slave
    std::optional<MemoryBlock> request (int type, std::function<void (MemoryOutputStream&)> payload, int timeoutMs)
    {
        if (! alive) return {};
        auto p = std::make_shared<Pending>();
        int id;
        {
            const ScopedLock sl (pendingLock);
            id = ++nextId;
            pending[id] = p;
        }
        if (! sendMessageToWorker (MaxBridge::make (type, id, std::move (payload))))
        {
            const ScopedLock sl (pendingLock); pending.erase (id);
            return {};
        }
        auto ok = p->done.wait (timeoutMs);
        const ScopedLock sl (pendingLock);
        pending.erase (id);
        if (! ok || ! p->answered) return {};
        return std::move (p->data);
    }

    void post (int type, std::function<void (MemoryOutputStream&)> payload = {})
    {
        if (alive) sendMessageToWorker (MaxBridge::make (type, 0, std::move (payload)));
    }

    String lastError, slaveArch;
    int slavePid = 0;

private:
    struct Pending { WaitableEvent done; MemoryBlock data; bool answered = false; };
    CriticalSection pendingLock;
    std::map<int, std::shared_ptr<Pending>> pending;
    int nextId = 0;
    std::atomic<bool> alive { false };

    void handleMessageFromWorker (const MemoryBlock& mb) override
    {
        MemoryInputStream in (mb, false);
        auto type = in.readInt();
        auto id = in.readInt();
        if ((type & MaxBridge::replyFlag) != 0)
        {
            std::shared_ptr<Pending> p;
            {
                const ScopedLock sl (pendingLock);
                auto it = pending.find (id);
                if (it != pending.end()) p = it->second;
            }
            if (p != nullptr)
            {
                p->data.replaceAll (static_cast<const char*> (mb.getData()) + 8, mb.getSize() - 8);
                p->answered = true;
                p->done.signal();
            }
            return;
        }
        // (2026-11-14, review H4) called under the lock: setHandlers ({}, {}) in the plug-in's destructor waits for a
        // handler that is running, and none starts after it (the lambdas hold the plug-in's raw `this`)
        const ScopedLock sl (handlerLock);
        if (onUnasked) onUnasked (type, in);
    }

    // the pipe only notices a dead helper after the ping time-out: watch the process itself (every 50 ms)
    struct Watchdog : public Thread
    {
        explicit Watchdog (BridgeConnection& c) : Thread ("Max Bridge watchdog"), owner (c) { startThread(); }
        ~Watchdog() override { stopThread (1000); }
        void run() override
        {
            while (! threadShouldExit())
            {
                int st = 0;
                auto r = ::waitpid (owner.slavePid, &st, WNOHANG);
                if (r == owner.slavePid || (r < 0 && errno == ECHILD && ::kill (owner.slavePid, 0) != 0)) { owner.handleConnectionLost(); return; }
                wait (50);
            }
        }
        BridgeConnection& owner;
    };
    std::unique_ptr<Watchdog> watchdog;
    std::atomic<bool> lostReported { false };

    void handleConnectionLost() override
    {
        if (lostReported.exchange (true)) return;
        alive = false;
        {
            const ScopedLock sl (pendingLock);
            for (auto& [i, p] : pending) p->done.signal();
        }
        const ScopedLock sl (handlerLock);       // (review H4: see handleMessageFromWorker)
        if (onLost) onLost();
    }

    CriticalSection handlerLock;
    std::function<void (int type, MemoryInputStream&)> onUnasked;
    std::function<void()> onLost;
};

//==============================================================================
// A helper process started ahead of time (Rosetta start-up is the slow part of opening an Intel plugin):
// the next Intel plugin takes it at once, and a new spare starts in the background.
namespace BridgeSupport
{
    struct SparePool
    {
        CriticalSection lock;
        std::unique_ptr<BridgeConnection> spare;
        std::atomic<bool> starting { false }, wanted { false };

        static SparePool& get() { static SparePool p; return p; }

        void warmUp()
        {
            wanted = true;
            if (starting.exchange (true)) return;
            Thread::launch ([this]
            {
                auto c = std::make_unique<BridgeConnection>();
                if (c->start())
                {
                    const ScopedLock sl (lock);
                    if (spare == nullptr && wanted) spare = std::move (c);     // (not after shutdown: no helper left behind)
                }
                starting = false;
            });
        }

        std::unique_ptr<BridgeConnection> take()
        {
            std::unique_ptr<BridgeConnection> c;
            {
                const ScopedLock sl (lock);
                if (spare != nullptr && spare->isAlive()) c = std::move (spare);
                spare.reset();
            }
            if (wanted) warmUp();
            return c != nullptr ? std::move (c) : std::make_unique<BridgeConnection>();
        }

        void shutdown() { const ScopedLock sl (lock); spare.reset(); wanted = false; }
    };
}

//==============================================================================
class BridgedPlugin : public AudioPluginInstance
{
public:
    BridgedPlugin (const PluginDescription& d, int formatKind, std::unique_ptr<BridgeConnection> c = {})
        : desc (d), kind (formatKind), connPtr (c != nullptr ? std::move (c) : std::make_unique<BridgeConnection>()), connection (*connPtr)
    {
        connection.setHandlers ([this] (int type, MemoryInputStream& in)
        {
            if (type == MaxBridge::latencyChanged)
            {
                auto l = in.readInt();
                MessageManager::callAsync ([sp = WeakReference<BridgedPlugin> (this), l] { if (sp != nullptr) sp->setLatencySamples (sp->pipeline + l); });
            }
            else if (type == MaxBridge::hostKey)
            {
                auto key = in.readInt();
                auto when = in.getNumBytesRemaining() >= 8 ? in.readDouble() : 0.0;     // when it was pressed (seconds since boot)
                MessageManager::callAsync ([key, when] { if (BridgeSupport::onHostKey) BridgeSupport::onHostKey (key, when); });
            }
            else if (type == MaxBridge::paramText)
            {
                const auto index = in.readInt(); const auto v = in.readFloat(); const auto text = in.readString();
                MessageManager::callAsync ([sp = WeakReference<BridgedPlugin> (this), index, v, text]
                {
                    if (sp == nullptr || ! isPositiveAndBelow (index, sp->params.size())) return;
                    auto* prm = sp->params[index]; const int key = roundToInt (v * 1000.0f);
                    // (2026-12-26, c7-10) VST2 tells the text of the value it has now: if that has moved on meanwhile, it is asked again
                    if (sp->kind == MaxBridge::vst2 && std::abs (prm->value.load() - v) > 0.0011f) { prm->texts.erase (key); return; }
                    prm->texts[key] = text;
                    if (BridgeSupport::onParamText) BridgeSupport::onParamText();
                });
            }
            else if (type == MaxBridge::editorSize)
            {
                auto w = in.readInt(), h = in.readInt();
                MessageManager::callAsync ([sp = WeakReference<BridgedPlugin> (this), w, h]
                {
                    if (sp == nullptr) return;
                    sp->editorW = w; sp->editorH = h;
                    if (auto* ed = sp->openEditor.getComponent()) ed->setSize (w, h);
                });
            }
        },
        [this]
        {
            crashed = true;
            tellStopped();
            BridgeSupport::log ("CRASH " + desc.name + " (" + MaxBridge::formatName (kind) + ") - the bridge process stopped; the plug-in is bypassed");
        });
    }

    ~BridgedPlugin() override
    {
        connection.setHandlers ({}, {});
        connection.stopWatching();
        if (auto* shm = channel.get()) { shm->quit = 1; channel.postWork(); }
        masterReference.clear();
    }

    static int formatKindFor (const PluginDescription& d)
    {
        if (d.fileOrIdentifier.startsWith ("test:")) return MaxBridge::test;
        if (d.pluginFormatName == MaxBridge::formatName (MaxBridge::au)) return MaxBridge::au;
        if (d.pluginFormatName == MaxBridge::formatName (MaxBridge::vst2)) return MaxBridge::vst2;
        return MaxBridge::vst3;
    }

    bool load (double sr, int block, String& error)
    {
        auto step = [&] (const String& what, const String& err) { error = err; BridgeSupport::log ("LOAD FAILED " + desc.name + " (" + MaxBridge::formatName (kind) + ", " + desc.fileOrIdentifier + ") at " + what + ": " + err); return false; };
        if (! channel.create (error)) return step ("shared memory", error);
        if (! connection.start()) return step ("start", connection.lastError);
        pipeline = jlimit (32, 8192, block);
        auto r = connection.request (MaxBridge::load, [&] (MemoryOutputStream& o)
        {
            o.writeInt (formatKindFor (desc));
            o.writeString (desc.fileOrIdentifier); o.writeInt (desc.uniqueId); o.writeDouble (sr); o.writeInt (pipeline);
            o.writeString (channel.getName());
        }, 60000);
        if (! r) return step ("load", "Max Bridge did not answer while loading " + desc.name);
        MemoryInputStream in (*r, false);
        auto ok = in.readBool();
        error = in.readString();
        auto version = in.readInt();
        if (! ok) return step ("load", error.isNotEmpty() ? error : String ("the plug-in could not be loaded in Max Bridge"));
        if (version != MaxBridge::protocolVersion) return step ("version", "Max Bridge version mismatch");
        name = in.readString();
        auto ins = in.readInt(), outs = in.readInt();
        auto lat = in.readInt();
        midiIn = in.readBool(); midiOut = in.readBool();
        tail = in.readDouble();
        editorAvailable = in.readBool();
        setPlayConfigDetails (jmin (ins, MaxBridge::maxChannels), jmin (outs, MaxBridge::maxChannels), sr, block);
        auto n = in.readInt();
        for (int i = 0; i < n; ++i)
        {
            auto pName = in.readString();
            auto def = in.readFloat(), cur = in.readFloat();
            auto steps = in.readInt();
            auto label = in.readString();
            auto automatable = in.readBool();
            auto* p = new Param (*this, i, pName, def, cur, steps, label, automatable);
            params.add (p);
            addHostedParameter (std::unique_ptr<HostedParameter> (p));
        }
        prepare (sr, block);
        setLatencySamples (pipeline + lat);
        BridgeSupport::log ("LOADED " + name + " (" + MaxBridge::formatName (kind) + ", slave " + connection.slaveArch + " pid " + String (connection.slavePid)
                            + ", " + String (n) + " parameters, latency " + String (lat) + "+" + String (pipeline) + ")");
        return true;
    }

    //==============================================================================
    void fillInPluginDescription (PluginDescription& d) const override { d = desc; }
    const String getName() const override { return name.isNotEmpty() ? name : desc.name; }

    void prepareToPlay (double sr, int block) override { owed = 0; prepare (sr, block); }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        const int n = buffer.getNumSamples();
        auto* shm = channel.get();
        if (n == 0) return;
        if (shm == nullptr || crashed.load() || ! connection.isAlive())
        {
            // the bridge is gone: the plugin is bypassed (the audio passes through untouched)
            midi.clear();
            for (int c = getTotalNumInputChannels(); c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
            // (2026-12-26, plugins-26) but as late as the latency still reported says, so the track stays in time with the others
            const int L = getLatencySamples(), size = deadLine.getNumSamples(), chans = jmin (buffer.getNumChannels(), deadLine.getNumChannels());
            if (L > 0 && L < size)
                for (int i = 0; i < n; ++i)
                {
                    for (int c = 0; c < chans; ++c)
                    {
                        deadLine.setSample (c, deadPos, buffer.getSample (c, i));
                        buffer.setSample (c, i, deadLine.getSample (c, (deadPos - L + size) % size));
                    }
                    deadPos = (deadPos + 1) % size;
                }
            return;
        }
        // (2026-11-14, review H2) the channel counts come from our side, clamped: the helper writes the shared block, and a
        // dying one can leave anything there (an out-of-range count crashed the host's audio thread)
        const int ins  = jlimit (0, jmin (MaxBridge::maxChannels, buffer.getNumChannels()), jmin ((int) shm->numIn, getTotalNumInputChannels()));
        const int outs = jlimit (0, jmin (MaxBridge::maxChannels, buffer.getNumChannels()), jmin ((int) shm->numOut, getTotalNumOutputChannels()));

        // transport for the plugin
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                MaxBridge::Transport t;
                t.valid = 1;
                t.bpm = pos->getBpm().orFallback (120.0);
                if (auto sig = pos->getTimeSignature()) { t.num = sig->numerator; t.den = sig->denominator; }
                t.ppq = pos->getPpqPosition().orFallback (0.0);
                t.ppqBar = pos->getPpqPositionOfLastBarStart().orFallback (0.0);
                t.timeSamples = pos->getTimeInSamples().orFallback (0);
                t.timeSec = pos->getTimeInSeconds().orFallback (0.0);
                t.playing = pos->getIsPlaying() ? 1 : 0; t.recording = pos->getIsRecording() ? 1 : 0; t.looping = pos->getIsLooping() ? 1 : 0;
                if (auto lp = pos->getLoopPoints()) { t.loopStartPpq = lp->ppqStart; t.loopEndPpq = lp->ppqEnd; }
                shm->writeTransport (t);
            }

        // in: audio + MIDI (positions in the stream)
        const auto writePos = shm->inWrite.load (std::memory_order_relaxed);
        if (shm->inSpace() >= n)
        {
            MaxBridge::SharedBlock::put (shm->audioIn, ins, writePos, buffer.getArrayOfReadPointers(), n);
            for (auto m : midi)
            {
                if (m.numBytes > 3) continue;                       // (sysex is not carried)
                MaxBridge::MidiItem it {};
                it.pos = writePos + m.samplePosition;
                it.size = m.numBytes;
                std::memcpy (it.data, m.data, (size_t) m.numBytes);
                shm->midiIn.push (it);
            }
            shm->inWrite.store (writePos + n, std::memory_order_release);
        }
        else dropouts.fetch_add (1);
        channel.postWork();

        // offline render: wait for this block (exact); real time: never wait, take what is there
        if (isNonRealtime())
        {
            const auto t0 = Time::getMillisecondCounter();     // (2026-12-24) by the clock: signals left over from earlier blocks used up the 200 tries at once
            while (shm->outAvail() < n && connection.isAlive() && Time::getMillisecondCounter() - t0 < 4000)
                channel.waitDone (20);
            // (2026-11-14, review H3) 4 s without one block: the helper hangs - bypassed from here on (it waited 4 s per block)
            if (shm->outAvail() < n && connection.isAlive()) markHung ("render block");
        }

        // out. A block that came late (real time) leaves a debt: the late samples are skipped once they arrive, so the
        // delay stays exactly `pipeline` instead of growing by every dropout (reported latency would drift otherwise)
        auto readPos = shm->outRead.load (std::memory_order_relaxed);
        if (owed > 0)
        {
            const int64_t skip = jmin (owed, (int64_t) jmax (0, shm->outAvail() - n));
            if (skip > 0) { readPos += skip; owed -= skip; shm->outRead.store (readPos, std::memory_order_release); }
        }
        const int avail = jmin (shm->outAvail(), n);
        float* const* dst = buffer.getArrayOfWritePointers();
        if (avail > 0) MaxBridge::SharedBlock::get (shm->audioOut, jmin (outs, buffer.getNumChannels()), readPos, dst, avail);
        for (int c = 0; c < buffer.getNumChannels(); ++c)
        {
            if (c >= outs) buffer.clear (c, 0, n);
            else if (avail < n) buffer.clear (c, avail, n - avail);
        }
        if (avail < n) { dropouts.fetch_add (1); if (! isNonRealtime()) owed += n - avail; }
        shm->outRead.store (readPos + avail, std::memory_order_release);

        // MIDI from the plugin (its positions are input positions: the output is `pipeline` later)
        midi.clear();
        MaxBridge::MidiItem it;
        while (shm->midiOut.peek (it) && it.pos + pipeline < readPos + n)
        {
            shm->midiOut.pop (it);
            midi.addEvent (it.data, jlimit (1, 3, it.size), (int) jlimit ((int64_t) 0, (int64_t) n - 1, it.pos + pipeline - readPos));
        }
        // knob moves in the plugin's window
        if (! windowReadsMoves.load()) readMoves();
    }

    // knob moves (and where a move begins and ends, for Undo) from the helper. (2026-12-26, session-23) while the plug-in's
    // window is open the window reads them all, 60 times a second: a begin / end taken on the audio thread was lost, so
    // there was no Undo step while the song played. With no window the audio thread reads the values
    std::atomic<bool> windowReadsMoves { false };
    SpinLock movesLock;
    void readMoves()
    {
        const SpinLock::ScopedTryLockType sl (movesLock);
        auto* shm = channel.get();
        if (! sl.isLocked() || shm == nullptr) return;
        MaxBridge::ParamItem pi;
        while (shm->paramsToHost.pop (pi))
        {
            const int index = pi.index & MaxBridge::indexMask;
            auto* p = params[index];
            if (p == nullptr) continue;
            if ((pi.index & MaxBridge::gestureBegin) != 0)    p->beginChangeGesture();
            else if ((pi.index & MaxBridge::gestureEnd) != 0) p->endChangeGesture();
            else p->fromBridge (pi.value);
        }
    }

    double getTailLengthSeconds() const override { return tail; }
    bool acceptsMidi() const override { return midiIn; }
    bool producesMidi() const override { return midiOut; }

    AudioProcessorEditor* createEditor() override { return new Editor (*this); }
    bool hasEditor() const override { return true; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock& dest) override
    {
        if (auto r = isRunning() ? connection.request (MaxBridge::getState, {}, 10000) : std::optional<MemoryBlock>())
        {
            MemoryInputStream in (*r, false);
            dest = MaxBridge::readBlob (in);
            lastState = dest;
        }
        else
        {
            if (isRunning()) markHung ("get state");
            dest = lastState;          // crashed / hung: keep what we had, so the project doesn't lose the settings
        }
    }
    void setStateInformation (const void* data, int size) override
    {
        MemoryBlock b (data, (size_t) size);
        lastState = b;
        if (! isRunning()) return;
        if (auto r = connection.request (MaxBridge::setState, [&] (MemoryOutputStream& o) { MaxBridge::writeBlob (o, b); }, 10000))
        {
            MemoryInputStream in (*r, false);
            auto n = in.getNumBytesRemaining() >= 4 ? in.readInt() : 0;
            for (int i = 0; i < n && i < params.size() && ! in.isExhausted(); ++i) params[i]->fromBridge (in.readFloat());
        }
        else if (isRunning()) markHung ("set state");
    }

    void showWindow (bool show) { connection.post (show ? MaxBridge::showEditor : MaxBridge::hideEditor); }
    bool isRunning() const { return connection.isAlive() && ! crashed.load(); }
    bool hasCrashed() const { return crashed.load(); }
    // a helper that stopped answering is treated as crashed: bypassed, its process stopped (any thread)
    void markHung (const char* where)
    {
        if (crashed.exchange (true)) return;
        BridgeSupport::log ("HUNG " + desc.name + " (" + MaxBridge::formatName (kind) + ") at " + where + " - the bridge stopped answering; the plug-in is bypassed");
        if (connection.slavePid > 0) ::kill (connection.slavePid, SIGKILL);
        tellStopped();
    }
    std::atomic<bool> told { false };
    void tellStopped()               // (any thread) once
    {
        if (told.exchange (true)) return;
        MessageManager::callAsync ([n = getName()] { if (BridgeSupport::onPluginStopped) BridgeSupport::onPluginStopped (n); });
    }
    int getDropouts() const { return dropouts.load(); }
    int getPipelineLatency() const { return pipeline; }
    int64_t owed = 0;          // output samples that arrived late and are still to be skipped (audio thread only)
    int getFormatKind() const { return kind; }
    int getSlavePid() const { return connection.slavePid; }
    String getSlaveArch() const { return connection.slaveArch; }
    bool slaveHasEditor() const { return editorAvailable; }

    // for tests / the crash state: stop the slave the hard way
    void killSlaveForTest() { if (connection.slavePid > 0) ::kill (connection.slavePid, SIGKILL); }

private:
    struct Param : public HostedParameter
    {
        Param (BridgedPlugin& o, int i, String n, float d, float v, int s, String l, bool a)
            : owner (o), index (i), pname (std::move (n)), def (d), value (v), steps (s), label (std::move (l)), automatable (a) {}
        float getValue() const override { return value.load(); }
        void setValue (float v) override
        {
            value = v;
            if (fromHelper) return;
            if (auto* shm = owner.channel.get())
            {
                // automation comes on the audio thread, knob moves in Max Studio on the message thread: one ring each
                if (MessageManager::existsAndIsCurrentThread())
                {
                    shm->paramsToPluginUi.push ({ index, v });
                    owner.channel.postWork();               // the helper applies it even while the transport is stopped
                }
                else shm->paramsToPlugin.push ({ index, v });
            }
        }
        void fromBridge (float v) { fromHelper = true; setValueNotifyingHost (v); fromHelper = false; }
        float getDefaultValue() const override { return def; }
        String getName (int maxLen) const override { return pname.substring (0, maxLen); }
        String getLabel() const override { return label; }
        int getNumSteps() const override { return steps > 0 ? steps : AudioProcessor::getDefaultNumParameterSteps(); }
        bool isAutomatable() const override { return automatable; }
        // (2026-12-26, plugins-43) the plug-in's own text of a value ("-6.0 dB"): asked for once, the number until it is here
        String getText (float v, int) const override
        {
            if (MessageManager::existsAndIsCurrentThread())
            {
                const int key = roundToInt (v * 1000.0f);
                if (auto it = texts.find (key); it != texts.end()) { if (it->second.isNotEmpty()) return it->second; }
                else if (owner.isRunning() && (owner.kind != MaxBridge::vst2 || std::abs (v - value.load()) < 0.0005f))       // (2026-12-26, c7-10)
                {
                    if (texts.size() > 4000) texts.clear();
                    texts[key] = {};
                    owner.connection.post (MaxBridge::paramText, [i = index, k = (float) key / 1000.0f] (MemoryOutputStream& o) { o.writeInt (i); o.writeFloat (k); });
                }
            }
            return String (v, 3);
        }
        float getValueForText (const String& t) const override
        {
            if (MessageManager::existsAndIsCurrentThread() && owner.isRunning())
                if (auto r = owner.connection.request (MaxBridge::paramFromText, [&] (MemoryOutputStream& o) { o.writeInt (index); o.writeString (t); }, 1000))
                { MemoryInputStream in (*r, false); if (const float v = in.readFloat(); v >= 0.0f && v <= 1.0f) return v; }
            // (2026-12-26, c7-10) the plug-in does not understand it: a plain number 0..1 is taken, anything else changes nothing ("-6 dB" went to 0)
            const auto s = t.trim().replaceCharacter (',', '.');
            if (s.containsAnyOf ("0123456789") && s.containsOnly ("0123456789.")) if (const float v = s.getFloatValue(); v <= 1.0f) return v;
            return getValue();
        }
        mutable std::map<int, String> texts;             // (message thread) by thousandths of the value; empty: asked for
        String getParameterID() const override { return String (index); }
        BridgedPlugin& owner;
        int index;
        String pname;
        float def;
        std::atomic<float> value;
        int steps;
        String label;
        bool automatable;
        bool fromHelper = false;
    };

    // In Max Studio's plugin window: a place for the plugin's own window. The bridge puts the plugin's window
    // (which lives in the x86-64 helper) exactly over this area and keeps it there, so it looks like one window.
    struct Editor : public AudioProcessorEditor, private ComponentMovementWatcher, private Timer
    {
        Editor (BridgedPlugin& p) : AudioProcessorEditor (p), ComponentMovementWatcher (this), plugin (p)
        {
            plugin.openEditor = this;
            setSize (plugin.editorW > 0 ? plugin.editorW : 480, plugin.editorH > 0 ? plugin.editorH : 300);
            plugin.showWindow (true);
            plugin.windowReadsMoves = true;
            startTimerHz (60);     // the plugin's window follows Max Studio's window while it is dragged (macOS reports the move late)
        }
        ~Editor() override
        {
            stopTimer();
            plugin.readMoves();                  // (the end of a move that was going on)
            plugin.windowReadsMoves = false;
            plugin.showWindow (false);
            // the processor must forget this editor, or it never makes a new one: the window would not open again
            processor.editorBeingDeleted (this);
        }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff202020));
            g.setFont (FontOptions (UI::fs (12.0f)));
            if (plugin.hasCrashed())
            {
                g.setColour (Colour (0xffff6b6b));
                g.drawFittedText (plugin.getName() + " stopped working (its Intel process crashed), so it is bypassed.\nUse ... > Reload plug-in (the settings are kept).",
                                  getLocalBounds().reduced (16), Justification::centred, 3);
            }
            else
            {
                g.setColour (Colours::white.withAlpha (0.5f));
                g.drawText (String (juce::CharPointer_UTF8 ("Opening the plug-in window\xe2\x80\xa6")), getLocalBounds(), Justification::centred);
            }
        }
        void componentMovedOrResized (bool, bool) override { sendPlace (true); }
        void componentPeerChanged() override { sendPlace (true); }
        void componentVisibilityChanged() override { sendPlace (true); }
        void timerCallback() override
        {
            // every tick: only when the place changed (a few bytes); in the background, 4 times a second anyway
            // (the helper hides the window unless it is itself in front)
            const bool bg = ! Process::isForegroundProcess();
            sendPlace (bg && ++ticks % 15 == 0);
            plugin.readMoves();
            if (plugin.hasCrashed() && ticks % 15 == 0) repaint();
        }
        int ticks = 0;
        void sendPlace (bool force)
        {
            auto pos = isShowing() ? getScreenPosition() : Point<int> (-30000, -30000);
            const bool visible = isShowing() && ! plugin.hasCrashed();
            const bool active = Process::isForegroundProcess();
            int64 winNum = 0; int level = 0;
           #if JUCE_MAC
            if (auto* peer = getPeer())
                if (auto view = (id) peer->getNativeHandle())
                    if (auto win = ((id (*) (id, SEL)) objc_msgSend) (view, sel_registerName ("window")))
                    {
                        winNum = (int64) ((long (*) (id, SEL)) objc_msgSend) (win, sel_registerName ("windowNumber"));
                        level  = (int) ((long (*) (id, SEL)) objc_msgSend) (win, sel_registerName ("level"));
                    }
           #endif
            // where the editor sits inside the window's frame (title bar included): the helper follows the window
            // itself from this, reading the window's place from macOS on every screen refresh (no lag while dragging)
            Point<int> offset;
            if (auto* peer = getPeer())
            {
                auto frame = peer->getFrameSize();
                auto content = peer->getBounds().getPosition();
                offset = pos - (content - Point<int> (frame.getLeft(), frame.getTop()));
            }
            auto key = std::make_tuple (pos.x, pos.y, visible, active, winNum, level);
            if (! force && key == last) return;
            last = key;
            plugin.connection.post (MaxBridge::editorPlace, [&] (MemoryOutputStream& o)
            {
                o.writeInt (pos.x); o.writeInt (pos.y); o.writeBool (visible); o.writeBool (active);
                o.writeInt64 (winNum); o.writeInt (level);
                o.writeInt (offset.x); o.writeInt (offset.y);
            });
        }
        BridgedPlugin& plugin;
        std::tuple<int, int, bool, bool, int64, int> last;
    };

    // (message thread, audio stopped) the slave re-prepares and both sides start from empty rings
    void prepare (double sr, int block)
    {
        pipeline = jlimit (32, 8192, jmax (pipeline, block));
        if (auto* shm = channel.get()) shm->nonRealtime = isNonRealtime() ? 1 : 0;       // (a render: the helper tells the plug-in)
        if (auto r = connection.request (MaxBridge::prepare, [&] (MemoryOutputStream& o) { o.writeDouble (sr); o.writeInt (pipeline); o.writeInt (pipeline); }, 10000))
        {
            MemoryInputStream in (*r, false);
            auto lat = in.readInt();
            setLatencySamples (pipeline + lat);
        }
        // room for the reported delay after a crash (@see processBlock); a plug-in that raises its latency later has some to spare
        deadLine.setSize (jmax (1, jmin (MaxBridge::maxChannels, getTotalNumInputChannels())), jmax (0, getLatencySamples()) + 65536); deadLine.clear(); deadPos = 0;
    }
    AudioBuffer<float> deadLine; int deadPos = 0;

    PluginDescription desc;
    int kind = 0;
    MaxBridge::SharedChannel channel;
    std::unique_ptr<BridgeConnection> connPtr;
    BridgeConnection& connection;
    Component::SafePointer<Component> openEditor;
    int editorW = 0, editorH = 0;
    String name;
    bool midiIn = false, midiOut = false, editorAvailable = false;
    double tail = 0;
    int pipeline = 512;
    Array<Param*> params;
    std::atomic<int> dropouts { 0 };
    std::atomic<bool> crashed { false };
    MemoryBlock lastState;
    JUCE_DECLARE_WEAK_REFERENCEABLE (BridgedPlugin)
};

//==============================================================================
// (2026-12-23) A project's Intel plug-ins are loaded side by side while the other ones load on the window's thread: each lives in
// its own helper process anyway, and waiting for one after another made the longest part of an open (his MIX.maxs: 22 of 53 s for
// two of them). Up to four at a time, in the project's order; createPluginInstance() takes the finished one (or waits for the rest
// of its load). What was not taken is let go at the end.
namespace BridgeSupport
{
    struct Preload
    {
        struct Item
        {
            PluginDescription desc; int kind = 0;
            std::unique_ptr<BridgedPlugin> plugin; String error;
            WaitableEvent done { true };
            bool taken = false;
        };
        struct Batch { std::vector<std::shared_ptr<Item>> items; std::atomic<size_t> next { 0 }; std::atomic<bool> stop { false }; double sr = 0; int block = 0; };

        static int& handedOut() { static int n = 0; return n; }          // (tests, the log)
        static std::shared_ptr<Batch>& current() { static std::shared_ptr<Batch> b; return b; }        // (message thread)

        static void begin (const std::vector<PluginDescription>& descs, double sr, int block)
        {
            end();
            if (descs.empty() || sr <= 0 || block <= 0) return;
            auto b = std::make_shared<Batch>();
            b->sr = sr; b->block = block;
            for (auto& d : descs)
            {
                auto i = std::make_shared<Item>(); i->desc = d;
                i->kind = BridgedPlugin::formatKindFor (d);
                b->items.push_back (std::move (i));
            }
            current() = b;
            for (size_t w = 0; w < jmin ((size_t) 4, b->items.size()); ++w)
                Thread::launch ([b]
                {
                    for (;;)
                    {
                        const auto k = b->next++;
                        if (k >= b->items.size()) return;
                        auto item = b->items[k];
                        if (! b->stop)
                        {
                            auto p = std::make_unique<BridgedPlugin> (item->desc, item->kind);
                            if (p->load (b->sr, b->block, item->error)) item->plugin = std::move (p);
                        }
                        item->done.signal();
                        if (b->stop) letGo (item);
                    }
                });
        }

        // the one made ahead for this description, or nothing (then it is loaded the usual way)
        static std::unique_ptr<BridgedPlugin> take (const PluginDescription& d, double sr, int block)
        {
            auto b = current();
            if (b == nullptr || ! MessageManager::existsAndIsCurrentThread() || b->sr != sr || b->block != block) return {};
            for (auto& i : b->items)
                if (! i->taken && i->desc.isDuplicateOf (d) && i->desc.pluginFormatName == d.pluginFormatName)
                {
                    i->taken = true;
                    if (! i->done.wait (90000)) return {};
                    if (i->plugin != nullptr) ++handedOut();
                    return std::move (i->plugin);
                }
            return {};
        }

        static void end()
        {
            if (auto b = std::exchange (current(), nullptr))
            {
                b->stop = true;
                for (auto& i : b->items) if (! i->taken && i->done.wait (0)) letGo (i);         // (one still loading is let go by its own thread)
            }
        }

    private:
        static void letGo (std::shared_ptr<Item> i)      // plug-ins go on the message thread
        {
            MessageManager::callAsync ([i] { i->plugin.reset(); });
        }
    };
}

//==============================================================================
// "VST3 (Intel)", "AU (Intel)", "VST (Intel)": plugin bundles with only Intel code (or that failed natively)
class BridgedFormat : public AudioPluginFormat
{
public:
    explicit BridgedFormat (int formatKind) : kind (formatKind) {}
    String getName() const override { return MaxBridge::formatName (kind); }

    String extension() const { return kind == MaxBridge::au ? "component" : kind == MaxBridge::vst2 ? "vst" : "vst3"; }

    // every type in one bundle; the scan runs in a bridge process, so a crashing plugin only costs that process
    void findAllTypesForFile (OwnedArray<PluginDescription>& results, const String& path) override
    {
        if (! fileMightContainThisPluginType (path)) return;
        if (BridgeSupport::isBlacklisted (path)) { BridgeSupport::log ("SKIP (blacklisted) " + path); return; }
        BridgeConnection c;
        if (! c.start()) { BridgeSupport::log ("SCAN FAILED " + path + ": " + c.lastError); return; }
        auto r = c.request (MaxBridge::scan, [&] (MemoryOutputStream& o)
        {
            o.writeInt (path.startsWith ("test:") ? MaxBridge::test : kind);
            o.writeString (path);
        }, 60000);
        if (! r)
        {
            BridgeSupport::addToBlacklist (path, c.isAlive() ? "the scan took longer than 60 s" : "the plug-in crashed while being scanned");
            return;
        }
        MemoryInputStream in (*r, false);
        if (auto xml = parseXML (in.readString()))
        {
            if (auto err = xml->getStringAttribute ("error"); err.isNotEmpty()) BridgeSupport::log ("SCAN " + path + ": " + err);
            int count = 0;
            for (auto* e : xml->getChildIterator())
            {
                auto d = std::make_unique<PluginDescription>();
                if (d->loadFromXml (*e))
                {
                    d->pluginFormatName = getName();
                    d->fileOrIdentifier = path;
                    if (! path.startsWith ("test:")) d->lastFileModTime = File (path).getLastModificationTime();
                    results.add (d.release());
                    ++count;
                }
            }
            BridgeSupport::log ("SCANNED " + path + " (" + getName() + "): " + String (count) + " plug-in(s)");
        }
    }

    bool fileMightContainThisPluginType (const String& path) override
    {
        if (path.startsWith ("test:")) return true;
        File f (path);
        return (f.hasFileExtension (extension()) || (kind == MaxBridge::vst2 && f.hasFileExtension ("so"))) && BridgeSupport::shouldBridge (f);
    }
    String getNameOfPluginFromIdentifier (const String& id) override { return File (id).getFileNameWithoutExtension(); }
    bool pluginNeedsRescanning (const PluginDescription& d) override
    {
        return ! d.fileOrIdentifier.startsWith ("test:") && File (d.fileOrIdentifier).getLastModificationTime() != d.lastFileModTime;
    }
    bool doesPluginStillExist (const PluginDescription& d) override { return d.fileOrIdentifier.startsWith ("test:") || File (d.fileOrIdentifier).exists(); }
    bool canScanForPlugins() const override { return true; }
    bool isTrivialToScan() const override { return false; }

    StringArray searchPathsForPlugins (const FileSearchPath& dirs, bool recursive, bool) override
    {
        StringArray out;
        for (int i = 0; i < dirs.getNumPaths(); ++i)
            for (auto& f : dirs[i].findChildFiles (File::findDirectories, recursive, "*." + extension()))
                if (BridgeSupport::shouldBridge (f)) out.add (f.getFullPathName());
        return out;
    }
    FileSearchPath getDefaultLocationsToSearch() override
    {
       #if JUCE_MAC
        auto sub = kind == MaxBridge::au ? "Components" : kind == MaxBridge::vst2 ? "VST" : "VST3";
        return FileSearchPath (String ("~/Library/Audio/Plug-Ins/") + sub + ";/Library/Audio/Plug-Ins/" + sub);
       #else
        return {};
       #endif
    }
    bool requiresUnblockedMessageThreadDuringCreation (const PluginDescription&) const override { return false; }

    void createPluginInstance (const PluginDescription& d, double sr, int block, PluginCreationCallback callback) override
    {
        if (auto ready = BridgeSupport::Preload::take (d, sr, block)) { callback (std::move (ready), {}); return; }
        auto p = std::make_unique<BridgedPlugin> (d, kind, BridgeSupport::SparePool::get().take());
        String error;
        if (p->load (sr, block, error)) callback (std::move (p), {});
        else callback (nullptr, d.name + " (" + getName() + "): " + error);
    }

private:
    int kind;
};

// the old name, used by tests and older code: the VST3 flavour
struct BridgedVST3Format : public BridgedFormat
{
    static constexpr const char* formatName = "VST3 (Intel)";
    BridgedVST3Format() : BridgedFormat (MaxBridge::vst3) {}
};

namespace BridgeSupport
{
    inline void registerFormats (AudioPluginFormatManager& fm)
    {
        for (int k : { (int) MaxBridge::vst3, (int) MaxBridge::au, (int) MaxBridge::vst2 })
        {
            bool have = false;
            for (auto* f : fm.getFormats()) if (f->getName() == MaxBridge::formatName (k)) have = true;
            if (! have) fm.addFormat (std::make_unique<BridgedFormat> (k));
        }
    }

    // a readable report of every plugin bundle: format, path, architectures, signature, scan / load state
    inline File writeDiagnostics (te::Engine& engine)
    {
        String out;
        out << "Max Studio - plugin diagnostics " << Time::getCurrentTime().toString (true, true) << "\n"
            << "Machine: " << SystemStats::getOperatingSystemName() << ", " << SystemStats::getCpuModel() << "\n"
            << "Max Bridge helper: " << BridgeConnection::helperExecutable().getFullPathName()
            << (BridgeConnection::helperExecutable().existsAsFile() ? "" : "  (MISSING)") << "\n\n";
        auto& known = engine.getPluginManager().knownPluginList;
        auto blacklistNow = blacklist();
        struct Dir { const char* sub; const char* fmt; };
        for (auto d : { Dir { "VST3", "VST3" }, Dir { "Components", "AU" }, Dir { "VST", "VST" } })
            for (auto root : { File ("~/Library/Audio/Plug-Ins").getChildFile (d.sub), File ("/Library/Audio/Plug-Ins").getChildFile (d.sub) })
                for (auto& f : root.findChildFiles (File::findDirectories, false))
                {
                    auto path = f.getFullPathName();
                    String sig = "?";
                   #if JUCE_MAC
                    ChildProcess cp;
                    if (cp.start (StringArray { "/usr/bin/codesign", "-dv", path }, ChildProcess::wantStdErr))
                    {
                        auto t = cp.readAllProcessOutput();
                        sig = t.contains ("Signature=adhoc") ? "ad-hoc" : t.contains ("Authority=") ? t.fromFirstOccurrenceOf ("Authority=", false, false).upToFirstOccurrenceOf ("\n", false, false)
                            : t.contains ("not signed") ? "not signed" : "signed";
                    }
                   #endif
                    StringArray entries;
                    for (auto& k : known.getTypes()) if (k.fileOrIdentifier == path) entries.add (k.name + " [" + k.pluginFormatName + "]");
                    auto bridged = shouldBridge (f);
                    out << d.fmt << "  " << path << "\n"
                        << "    arch: " << MaxBridge::archText (f) << "   signature: " << sig
                        << "   route: " << (bridged ? "Max Bridge (x86-64)" : "native") << "\n"
                        << "    in the plug-in list: " << (entries.isEmpty() ? String ("no") : entries.joinIntoString (", "))
                        << (blacklistNow.contains (path) ? "   BLACKLISTED (crashed or hung while scanning)" : "") << "\n";
                }
        auto tail = logFile().loadFileAsString();
        out << "\n---- last bridge log lines ----\n" << tail.substring (jmax (0, tail.length() - 6000));
        auto file = Settings::appDataDir().getChildFile ("plugin-diagnostics.txt");
        file.replaceWithText (out);
        return file;
    }
}
