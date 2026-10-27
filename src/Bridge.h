#pragma once
// Intel-only VST3 plugins on Apple Silicon: each runs in its own "Max Bridge" process (x86-64, under
// Rosetta), like Reaper's bridged plugins. To the engine it is an ordinary plugin of the format
// "VST3 (Intel)": audio, MIDI, automation and the saved state go across; the plugin's own window
// opens in the bridge process.
#include "bridge/BridgeProtocol.h"

class BridgeConnection : public ChildProcessCoordinator
{
public:
    std::function<void (int type, MemoryInputStream&)> onUnasked;     // messages the helper sends by itself
    std::function<void()> onLost;

    ~BridgeConnection() override { killWorkerProcess(); }

    static File helperExecutable()
    {
        if (auto env = SystemStats::getEnvironmentVariable ("MAXBRIDGE_PATH", {}); env.isNotEmpty()) return File (env);
       #if JUCE_MAC
        auto app = File::getSpecialLocation (File::currentApplicationFile);
        auto inBundle = app.getChildFile ("Contents/Helpers/Max Bridge.app/Contents/MacOS/Max Bridge");
        if (inBundle.existsAsFile()) return inBundle;
        // a build folder: next to the app's artefacts folder
        auto sib = app.getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("MaxBridge_artefacts/Release/Max Bridge.app/Contents/MacOS/Max Bridge");
        return sib;
       #else
        auto exe = File::getSpecialLocation (File::currentExecutableFile);
        return exe.getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("MaxBridge_artefacts/Release/Max Bridge");
       #endif
    }

    bool start()
    {
        auto exe = helperExecutable();
        if (! exe.existsAsFile()) { lastError = "Max Bridge helper not found: " + exe.getFullPathName(); return false; }
        if (! launchWorkerProcess (exe, MaxBridge::commandLineId, 8000, 0)) { lastError = "Max Bridge did not start (is Rosetta installed?)"; return false; }
        alive = true;
        return true;
    }

    bool isAlive() const { return alive.load(); }

    // sends a request and waits for its reply (any thread); empty on time-out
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
        if (! ok) return {};
        return std::move (p->data);
    }

    void post (int type, std::function<void (MemoryOutputStream&)> payload = {})
    {
        if (alive) sendMessageToWorker (MaxBridge::make (type, 0, std::move (payload)));
    }

    String lastError;

private:
    struct Pending { WaitableEvent done; MemoryBlock data; };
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
                p->done.signal();
            }
            return;
        }
        if (onUnasked) onUnasked (type, in);
    }

    void handleConnectionLost() override
    {
        alive = false;
        const ScopedLock sl (pendingLock);
        for (auto& [i, p] : pending) p->done.signal();
        if (onLost) onLost();
    }
};

//==============================================================================
class BridgedPlugin : public AudioPluginInstance
{
public:
    explicit BridgedPlugin (const PluginDescription& d) : desc (d)
    {
        connection.onUnasked = [this] (int type, MemoryInputStream& in)
        {
            if (type == MaxBridge::latencyChanged)
            {
                auto l = in.readInt();
                MessageManager::callAsync ([sp = WeakReference<BridgedPlugin> (this), l] { if (sp != nullptr) sp->setLatencySamples (l); });
            }
        };
    }
    ~BridgedPlugin() override { masterReference.clear(); }

    bool load (double sr, int block, String& error)
    {
        if (! connection.start()) { error = connection.lastError; return false; }
        auto r = connection.request (MaxBridge::load, [&] (MemoryOutputStream& o)
        {
            o.writeString (desc.fileOrIdentifier); o.writeInt (desc.uniqueId); o.writeDouble (sr); o.writeInt (block);
        }, 30000);
        if (! r) { error = "Max Bridge did not answer while loading " + desc.name; return false; }
        MemoryInputStream in (*r, false);
        auto ok = in.readBool();
        error = in.readString();
        if (! ok) { if (error.isEmpty()) error = "The plugin could not be loaded in Max Bridge"; return false; }
        name = in.readString();
        auto ins = in.readInt(), outs = in.readInt();
        setLatencySamples (in.readInt());
        midiIn = in.readBool(); midiOut = in.readBool();
        tail = in.readDouble();
        setPlayConfigDetails (ins, outs, sr, block);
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
        return true;
    }

    //==============================================================================
    void fillInPluginDescription (PluginDescription& d) const override { d = desc; }
    const String getName() const override { return name.isNotEmpty() ? name : desc.name; }

    void prepareToPlay (double sr, int block) override
    {
        connection.request (MaxBridge::prepare, [&] (MemoryOutputStream& o) { o.writeDouble (sr); o.writeInt (block); }, 5000);
        blockMs = 1000.0 * block / jmax (8000.0, sr);
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi) override
    {
        const int n = buffer.getNumSamples(), chs = buffer.getNumChannels();
        if (! connection.isAlive() || n == 0) { buffer.clear(); midi.clear(); return; }
        auto r = connection.request (MaxBridge::process, [&] (MemoryOutputStream& o)
        {
            o.writeInt (n); o.writeInt (chs);
            for (int c = 0; c < chs; ++c) o.write (buffer.getReadPointer (c), (size_t) n * sizeof (float));
            int count = 0; for (auto m : midi) { juce::ignoreUnused (m); ++count; }
            o.writeInt (count);
            for (auto m : midi) { o.writeInt (m.samplePosition); o.writeInt (m.numBytes); o.write (m.data, (size_t) m.numBytes); }
        }, jmax (60, (int) (blockMs * 4.0)));
        if (! r) { buffer.clear(); midi.clear(); ++dropouts; return; }
        MemoryInputStream in (*r, false);
        auto outCh = in.readInt();
        for (int c = 0; c < outCh; ++c)
        {
            if (c < chs) in.read (buffer.getWritePointer (c), n * (int) sizeof (float));
            else in.skipNextBytes (n * (int) sizeof (float));
        }
        for (int c = outCh; c < chs; ++c) buffer.clear (c, 0, n);
        auto changes = in.readInt();
        for (int i = 0; i < changes; ++i)
        {
            auto idx = in.readInt(); auto v = in.readFloat();
            if (auto* p = params[idx]) p->fromBridge (v);
        }
        midi.clear();
        auto numMidi = in.readInt();
        for (int i = 0; i < numMidi && ! in.isExhausted(); ++i)
        {
            auto pos = in.readInt(); auto size = in.readInt();
            HeapBlock<uint8> d ((size_t) jmax (1, size));
            in.read (d.get(), size);
            midi.addEvent (d.get(), size, pos);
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
        if (auto r = connection.request (MaxBridge::getState, {}, 10000))
        {
            MemoryInputStream in (*r, false);
            dest = MaxBridge::readBlob (in);
        }
    }
    void setStateInformation (const void* data, int size) override
    {
        MemoryBlock b (data, (size_t) size);
        if (auto r = connection.request (MaxBridge::setState, [&] (MemoryOutputStream& o) { MaxBridge::writeBlob (o, b); }, 10000))
        {
            MemoryInputStream in (*r, false);
            auto n = in.getNumBytesRemaining() >= 4 ? in.readInt() : 0;
            for (int i = 0; i < n && i < params.size() && ! in.isExhausted(); ++i) params[i]->fromBridge (in.readFloat());
        }
    }

    void showWindow (bool show) { connection.post (show ? MaxBridge::showEditor : MaxBridge::hideEditor); }
    bool isRunning() const { return connection.isAlive(); }
    int getDropouts() const { return dropouts.load(); }

private:
    struct Param : public HostedParameter
    {
        Param (BridgedPlugin& o, int i, String n, float d, float v, int s, String l, bool a)
            : owner (o), index (i), pname (std::move (n)), def (d), value (v), steps (s), label (std::move (l)), automatable (a) {}
        float getValue() const override { return value.load(); }
        void setValue (float v) override
        {
            value = v;
            if (! fromHelper) owner.connection.post (MaxBridge::setParam, [&] (MemoryOutputStream& o) { o.writeInt (index); o.writeFloat (v); });
        }
        void fromBridge (float v) { fromHelper = true; setValueNotifyingHost (v); fromHelper = false; }
        float getDefaultValue() const override { return def; }
        String getName (int maxLen) const override { return pname.substring (0, maxLen); }
        String getLabel() const override { return label; }
        int getNumSteps() const override { return steps > 0 ? steps : AudioProcessor::getDefaultNumParameterSteps(); }
        bool isAutomatable() const override { return automatable; }
        String getText (float v, int) const override { return String (v, 3); }
        float getValueForText (const String& t) const override { return t.getFloatValue(); }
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

    // in the engine's plugin window: a small panel; the plugin's own window is the bridge's
    struct Editor : public AudioProcessorEditor
    {
        Editor (BridgedPlugin& p) : AudioProcessorEditor (p), plugin (p)
        {
            addAndMakeVisible (showB);
            showB.setButtonText ("Show plugin window");
            showB.onClick = [this] { plugin.showWindow (true); };
            setSize (360, 96);
            plugin.showWindow (true);
        }
        ~Editor() override { plugin.showWindow (false); }
        void paint (Graphics& g) override
        {
            g.fillAll (Colour (0xff1e1f23));
            g.setColour (Colours::white); g.setFont (FontOptions (13.0f, Font::bold));
            g.drawText (plugin.getName(), 12, 8, getWidth() - 24, 20, Justification::centredLeft, true);
            g.setColour (Colours::white.withAlpha (0.6f)); g.setFont (FontOptions (11.0f));
            g.drawText (plugin.isRunning() ? "Intel plugin, running in Max Bridge (Rosetta)" : "Max Bridge stopped - reload the plugin",
                        12, 28, getWidth() - 24, 18, Justification::centredLeft, true);
        }
        void resized() override { showB.setBounds (12, 56, 160, 26); }
        BridgedPlugin& plugin;
        TextButton showB;
    };

    PluginDescription desc;
    mutable BridgeConnection connection;
    String name;
    bool midiIn = false, midiOut = false;
    double tail = 0, blockMs = 10;
    Array<Param*> params;
    std::atomic<int> dropouts { 0 };
    JUCE_DECLARE_WEAK_REFERENCEABLE (BridgedPlugin)
};

//==============================================================================
class BridgedVST3Format : public AudioPluginFormat
{
public:
    static constexpr const char* formatName = "VST3 (Intel)";
    String getName() const override { return formatName; }

    void findAllTypesForFile (OwnedArray<PluginDescription>& results, const String& path) override
    {
        if (! fileMightContainThisPluginType (path)) return;
        BridgeConnection c;
        if (! c.start()) return;
        auto r = c.request (MaxBridge::scan, [&] (MemoryOutputStream& o) { o.writeString (path); }, 60000);
        if (! r) return;
        MemoryInputStream in (*r, false);
        if (auto xml = parseXML (in.readString()))
            for (auto* e : xml->getChildIterator())
            {
                auto d = std::make_unique<PluginDescription>();
                if (d->loadFromXml (*e))
                {
                    d->pluginFormatName = formatName;
                    d->fileOrIdentifier = path;
                    if (! path.startsWith ("test:")) d->lastFileModTime = File (path).getLastModificationTime();
                    results.add (d.release());
                }
            }
    }

    bool fileMightContainThisPluginType (const String& path) override
    {
        if (path.startsWith ("test:")) return true;
        File f (path);
        return f.hasFileExtension ("vst3") && MaxBridge::needsBridge (f);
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
            for (auto& f : dirs[i].findChildFiles (File::findDirectories, recursive, "*.vst3"))
                if (MaxBridge::needsBridge (f)) out.add (f.getFullPathName());
        return out;
    }
    FileSearchPath getDefaultLocationsToSearch() override
    {
       #if JUCE_MAC
        return FileSearchPath ("~/Library/Audio/Plug-Ins/VST3;/Library/Audio/Plug-Ins/VST3");
       #else
        return {};
       #endif
    }
    bool requiresUnblockedMessageThreadDuringCreation (const PluginDescription&) const override { return false; }

    void createPluginInstance (const PluginDescription& d, double sr, int block, PluginCreationCallback callback) override
    {
        auto p = std::make_unique<BridgedPlugin> (d);
        String error;
        if (p->load (sr, block, error)) callback (std::move (p), {});
        else callback (nullptr, error);
    }
};
