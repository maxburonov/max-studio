// Max Bridge: runs ONE plugin for Max Studio in its own process. On Apple Silicon it is built for
// x86-64, so macOS runs it under Rosetta and Intel-only VST3 plugins load (like Reaper's bridge).
// Audio, MIDI, parameters and state go over the pipe; the plugin's window opens in this process.
#include <JuceHeader.h>
#include "BridgeProtocol.h"

using namespace juce;

//==============================================================================
// built-in test plugin ("test:gain"), so the bridge can be checked without a real VST3
struct TestGain : public AudioProcessor
{
    TestGain() : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo()))
    {
        addParameter (gain = new AudioParameterFloat (ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
    }
    const String getName() const override { return "Test Gain"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override { b.applyGain (gain->get()); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    AudioProcessorEditor* createEditor() override { return new GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock& m) override { MemoryOutputStream (m, false).writeFloat (gain->get()); }
    void setStateInformation (const void* d, int n) override { if (n >= 4) *gain = MemoryInputStream (d, (size_t) n, false).readFloat(); }
    AudioParameterFloat* gain = nullptr;
};

//==============================================================================
class EditorWindow : public DocumentWindow
{
public:
    EditorWindow (AudioProcessorEditor* ed, const String& name)
        : DocumentWindow (name + "  (Intel, via Max Bridge)", Colours::black, DocumentWindow::closeButton | DocumentWindow::minimiseButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (ed, true);
        setResizable (ed->isResizable(), false);
        setAlwaysOnTop (true);           // like the other plugin windows: stays over Max Studio
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
        toFront (true);
    }
    void closeButtonPressed() override { setVisible (false); }
};

class Worker : public ChildProcessWorker, private AudioProcessorParameter::Listener, private AudioProcessorListener
{
public:
    void handleConnectionLost() override
    {
        MessageManager::callAsync ([] { JUCEApplication::quit(); });
    }

    void handleMessageFromCoordinator (const MemoryBlock& mb) override
    {
        MemoryInputStream in (mb, false);
        auto type = in.readInt();
        auto id = in.readInt();
        switch (type)
        {
            case MaxBridge::process:   doProcess (id, in); break;
            case MaxBridge::setParam:
            {
                auto idx = in.readInt(); auto v = in.readFloat();
                const ScopedLock sl (lock);
                if (proc != nullptr)
                    if (auto* p = proc->getParameters()[idx]) { ignoreParam = idx; p->setValue (v); ignoreParam = -1; }
                break;
            }
            default:
            {
                // everything else on the message thread (plugins want that for loading, state and windows)
                auto copy = std::make_shared<MemoryBlock> (mb);
                MessageManager::callAsync ([this, copy] { onMessageThread (*copy); });
                break;
            }
        }
    }

private:
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<AudioProcessor> testPlugin;
    AudioProcessor* proc = nullptr;
    AudioPluginFormatManager formats;
    std::unique_ptr<EditorWindow> window;
    CriticalSection lock;
    AudioBuffer<float> buffer;
    MidiBuffer midi;
    double sampleRate = 44100; int blockSize = 512;
    std::atomic<int> ignoreParam { -1 };
    CriticalSection changeLock;
    std::vector<std::pair<int, float>> changes;     // knob moves in the plugin's window, sent with the next block

    void ensureFormats()
    {
        if (formats.getNumFormats() == 0) addDefaultFormatsToManager (formats);
    }

    void reply (int type, int id, std::function<void (MemoryOutputStream&)> payload = {})
    {
        sendMessageToCoordinator (MaxBridge::make (type | MaxBridge::replyFlag, id, std::move (payload)));
    }

    void onMessageThread (const MemoryBlock& mb)
    {
        MemoryInputStream in (mb, false);
        auto type = in.readInt();
        auto id = in.readInt();
        switch (type)
        {
            case MaxBridge::scan:
            {
                auto path = in.readString();
                ensureFormats();
                OwnedArray<PluginDescription> found;
                if (path.startsWith ("test:"))
                {
                    auto* d = found.add (new PluginDescription());
                    d->name = "Test Gain"; d->pluginFormatName = "VST3"; d->fileOrIdentifier = path; d->uniqueId = 1;
                    d->numInputChannels = d->numOutputChannels = 2; d->manufacturerName = "Max";
                }
                else
                    for (auto* f : formats.getFormats())
                        if (f->getName() == "VST3") f->findAllTypesForFile (found, path);
                XmlElement list ("PLUGINS");
                for (auto* d : found) list.addChildElement (d->createXml().release());
                reply (type, id, [&] (MemoryOutputStream& o) { o.writeString (list.toString()); });
                break;
            }
            case MaxBridge::load:
            {
                auto path = in.readString();
                auto uid = in.readInt();
                sampleRate = in.readDouble(); blockSize = in.readInt();
                String error;
                ensureFormats();
                {
                    const ScopedLock sl (lock);
                    if (path.startsWith ("test:")) { testPlugin = std::make_unique<TestGain>(); proc = testPlugin.get(); }
                    else
                    {
                        OwnedArray<PluginDescription> found;
                        for (auto* f : formats.getFormats())
                            if (f->getName() == "VST3") f->findAllTypesForFile (found, path);
                        PluginDescription* pick = nullptr;
                        for (auto* d : found) if (pick == nullptr || d->uniqueId == uid) pick = d;
                        if (pick == nullptr) error = "No VST3 found in " + path;
                        else plugin = formats.createPluginInstance (*pick, sampleRate, blockSize, error);
                        proc = plugin.get();
                    }
                    if (proc != nullptr)
                    {
                        proc->enableAllBuses();
                        proc->prepareToPlay (sampleRate, blockSize);
                        for (auto* p : proc->getParameters()) p->addListener (this);
                        proc->addListener (this);
                    }
                }
                reply (type, id, [&] (MemoryOutputStream& o)
                {
                    o.writeBool (proc != nullptr);
                    o.writeString (error);
                    o.writeString (proc != nullptr ? proc->getName() : String());
                    o.writeInt (proc != nullptr ? proc->getTotalNumInputChannels() : 0);
                    o.writeInt (proc != nullptr ? proc->getTotalNumOutputChannels() : 0);
                    o.writeInt (proc != nullptr ? proc->getLatencySamples() : 0);
                    o.writeBool (proc != nullptr && proc->acceptsMidi());
                    o.writeBool (proc != nullptr && proc->producesMidi());
                    o.writeDouble (proc != nullptr ? proc->getTailLengthSeconds() : 0.0);
                    auto params = proc != nullptr ? proc->getParameters() : Array<AudioProcessorParameter*>();
                    o.writeInt (params.size());
                    for (auto* p : params)
                    {
                        o.writeString (p->getName (64));
                        o.writeFloat (p->getDefaultValue());
                        o.writeFloat (p->getValue());
                        o.writeInt (p->getNumSteps());
                        o.writeString (p->getLabel());
                        o.writeBool (p->isAutomatable());
                    }
                });
                break;
            }
            case MaxBridge::prepare:
            {
                sampleRate = in.readDouble(); blockSize = in.readInt();
                { const ScopedLock sl (lock); if (proc != nullptr) { proc->releaseResources(); proc->prepareToPlay (sampleRate, blockSize); } }
                reply (type, id);
                break;
            }
            case MaxBridge::getState:
            {
                MemoryBlock state;
                { const ScopedLock sl (lock); if (proc != nullptr) proc->getStateInformation (state); }
                reply (type, id, [&] (MemoryOutputStream& o) { MaxBridge::writeBlob (o, state); });
                break;
            }
            case MaxBridge::setState:
            {
                auto state = MaxBridge::readBlob (in);
                { const ScopedLock sl (lock); if (proc != nullptr && state.getSize() > 0) proc->setStateInformation (state.getData(), (int) state.getSize()); }
                // send every parameter's new value back, so the host shows them at once
                reply (type, id, [&] (MemoryOutputStream& o)
                {
                    auto params = proc != nullptr ? proc->getParameters() : Array<AudioProcessorParameter*>();
                    o.writeInt (params.size());
                    for (auto* prm : params) o.writeFloat (prm->getValue());
                });
                break;
            }
            case MaxBridge::showEditor:
                if (proc != nullptr)
                {
                    if (window == nullptr && proc->hasEditor())
                        if (auto* ed = proc->createEditorIfNeeded())
                            window = std::make_unique<EditorWindow> (ed, proc->getName());
                    if (window != nullptr) { window->setVisible (true); window->toFront (true); }
                }
                break;
            case MaxBridge::hideEditor:
                if (window != nullptr) window->setVisible (false);
                break;
            default: break;
        }
    }

    void doProcess (int id, MemoryInputStream& in)
    {
        auto n = in.readInt();
        auto chIn = in.readInt();
        const ScopedLock sl (lock);
        auto chs = proc != nullptr ? jmax (chIn, proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()) : chIn;
        buffer.setSize (jmax (1, chs), jmax (1, n), false, false, true);
        buffer.clear();
        for (int c = 0; c < chIn; ++c)
        {
            if (c < buffer.getNumChannels()) in.read (buffer.getWritePointer (c), n * (int) sizeof (float));
            else in.skipNextBytes (n * (int) sizeof (float));
        }
        midi.clear();
        auto numMidi = in.readInt();
        for (int i = 0; i < numMidi; ++i)
        {
            auto pos = in.readInt(); auto size = in.readInt();
            HeapBlock<uint8> d ((size_t) jmax (1, size));
            in.read (d.get(), size);
            midi.addEvent (d.get(), size, pos);
        }
        if (proc != nullptr)
        {
            if (n > blockSize) { blockSize = n; proc->prepareToPlay (sampleRate, blockSize); }
            proc->processBlock (buffer, midi);
        }
        auto outCh = proc != nullptr ? jmax (1, proc->getTotalNumOutputChannels()) : chIn;
        std::vector<std::pair<int, float>> ch;
        { const ScopedLock cl (changeLock); ch.swap (changes); }
        reply (MaxBridge::process, id, [&] (MemoryOutputStream& o)
        {
            o.writeInt (outCh);
            for (int c = 0; c < outCh; ++c)
                if (c < buffer.getNumChannels()) o.write (buffer.getReadPointer (c), (size_t) n * sizeof (float));
                else for (int i = 0; i < n; ++i) o.writeFloat (0.0f);
            o.writeInt ((int) ch.size());
            for (auto& [i, v] : ch) { o.writeInt (i); o.writeFloat (v); }
            int numOut = 0;
            for (auto m : midi) { juce::ignoreUnused (m); ++numOut; }
            o.writeInt (numOut);
            for (auto m : midi) { o.writeInt (m.samplePosition); o.writeInt (m.numBytes); o.write (m.data, (size_t) m.numBytes); }
        });
    }

    void parameterValueChanged (int index, float v) override
    {
        if (index == ignoreParam) return;
        const ScopedLock cl (changeLock);
        changes.emplace_back (index, v);
        if (changes.size() > 4096) changes.erase (changes.begin(), changes.begin() + 2048);
    }
    void parameterGestureChanged (int, bool) override {}
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor* p, const ChangeDetails& d) override
    {
        if (d.latencyChanged)
            sendMessageToCoordinator (MaxBridge::make (MaxBridge::latencyChanged, 0, [p] (MemoryOutputStream& o) { o.writeInt (p->getLatencySamples()); }));
    }
};

//==============================================================================
class BridgeApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "Max Bridge"; }
    const String getApplicationVersion() override { return "1.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const String& commandLine) override
    {
        worker = std::make_unique<Worker>();
        if (! worker->initialiseFromCommandLine (commandLine, MaxBridge::commandLineId, 8000))
        {
            worker.reset();
            quit();      // started by hand: nothing to do
        }
    }
    void shutdown() override { worker.reset(); }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<Worker> worker;
};

START_JUCE_APPLICATION (BridgeApp)
