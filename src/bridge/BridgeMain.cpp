// Max Bridge (protocol 2): runs ONE plugin for Max Studio in its own process. On Apple Silicon it is built for
// x86-64 only, so macOS runs it under Rosetta and Intel-only plugins (VST3, AU, VST2) load. Control messages come
// over the ChildProcess pipe; audio, MIDI, parameters and the transport over shared memory (see BridgeProtocol.h).
// The plugin's own window opens in this process (it is a real app with a run loop).
// Apple's headers first: after JuceHeader's "using namespace juce" their Point / Component clash with JUCE's (so JUCE names are written juce:: here)
#if defined (__APPLE__)
 #import <Cocoa/Cocoa.h>
 #include <CoreFoundation/CoreFoundation.h>
#endif
#include <JuceHeader.h>
#include "BridgeShm.h"
#include "Vst2Host.h"

using namespace juce;

//==============================================================================
// crash reports go to Max Studio's folder, with the plugin's name
namespace SlaveCrash
{
    inline char what[512] = {};
    inline File folder()
    {
        auto d = File::getSpecialLocation (File::userApplicationDataDirectory)
                   #if JUCE_MAC
                    .getChildFile ("Application Support")
                   #endif
                    .getChildFile ("Max Studio");
        d.createDirectory();
        return d;
    }
    inline void write (void*)
    {
        auto text = "Max Bridge (" + SystemStats::getOperatingSystemName() + ", " + String (sizeof (void*) * 8) + "-bit) crashed "
                  + Time::getCurrentTime().toString (true, true, true, true) + "\nPlugin: " + String (CharPointer_UTF8 (what))
                  + "\n\n" + SystemStats::getStackBacktrace();
        auto name = "crash-bridge-" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".txt";
        folder().getChildFile (name).replaceWithText (text);
        File drive ("/Volumes/T9/Max Studio");
        if (drive.isDirectory()) { auto d = drive.getChildFile ("Crash reports"); d.createDirectory(); d.getChildFile (name).replaceWithText (text); }
        std::_Exit (1);
    }
}

//==============================================================================
// built-in test plugin ("test:gain"): gain parameter, state, 64 samples of reported latency (delays the audio)
struct TestGain : public AudioProcessor
{
    TestGain() : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo()))
    {
        addParameter (gain = new AudioParameterFloat (ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
        setLatencySamples (64);
    }
    const String getName() const override { return "Test Gain"; }
    void prepareToPlay (double, int) override { delay.setSize (2, 64); delay.clear(); pos = 0; }
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        auto g = gain->get();
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            auto idx = (pos + i) % 64;
            for (int c = 0; c < jmin (2, b.getNumChannels()); ++c)
            {
                auto x = b.getSample (c, i);
                b.setSample (c, i, delay.getSample (c, idx) * g);
                delay.setSample (c, idx, x);
            }
        }
        pos = (pos + b.getNumSamples()) % 64;
    }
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
    AudioBuffer<float> delay;
    int pos = 0;
};

//==============================================================================
#if JUCE_MAC
// the VST2 plugin's own window, inside an NSView we give it
struct Vst2Editor : public AudioProcessorEditor, private Timer
{
    Vst2Editor (Vst2Instance& p) : AudioProcessorEditor (p), plugin (p)
    {
        Vst2::Rect* r = nullptr;
        plugin.call (Vst2::opEditGetRect, 0, 0, &r);
        int w = r != nullptr ? r->right - r->left : 400, h = r != nullptr ? r->bottom - r->top : 300;
        w = jmax (100, w); h = jmax (60, h);
        view = [[NSView alloc] initWithFrame: NSMakeRect (0, 0, w, h)];
        holder.setView (view);
        addAndMakeVisible (holder);
        setSize (w, h);
        plugin.call (Vst2::opEditOpen, 0, 0, (void*) view);
        plugin.editorOpen = true;
        // the plugin may only know its size after opening
        if (plugin.call (Vst2::opEditGetRect, 0, 0, &r) != 0 && r != nullptr && r->right > r->left)
            setSize (r->right - r->left, r->bottom - r->top);
        plugin.onSizeWindow = [sp = SafePointer<Vst2Editor> (this)] (int nw, int nh) { if (sp != nullptr) sp->setSize (nw, nh); };
        startTimerHz (30);
    }
    ~Vst2Editor() override
    {
        stopTimer();
        plugin.onSizeWindow = nullptr;
        plugin.call (Vst2::opEditClose);
        plugin.editorOpen = false;
        holder.setView (nullptr);
        [view release];
    }
    void resized() override { holder.setBounds (getLocalBounds()); }
    void timerCallback() override { plugin.call (Vst2::opEditIdle); }
    Vst2Instance& plugin;
    NSViewComponent holder;
    NSView* view = nil;
};
juce::AudioProcessorEditor* Vst2Instance::createEditor() { return hasEditor() ? new Vst2Editor (*this) : nullptr; }
#else
juce::AudioProcessorEditor* Vst2Instance::createEditor() { return nullptr; }
#endif

//==============================================================================
// The plugin's window, without a frame of its own: Max Studio tells us where its plugin window's content area is
// on screen, and we sit exactly there, one level above that window - so it looks like one window, as with any
// native plugin. It follows when Max Studio's window moves, and hides when Max Studio is in the background.
class EditorWindow : public juce::Component, private ComponentListener, private juce::Timer
{
public:
    EditorWindow (AudioProcessorEditor* ed, std::function<void (int, int)> sizeChanged)
        : editor (ed), onSize (std::move (sizeChanged))
    {
        setOpaque (true);
        addAndMakeVisible (*editor);
        setSize (jmax (60, editor->getWidth()), jmax (40, editor->getHeight()));
        editor->addComponentListener (this);
        addToDesktop (0);           // borderless: Max Studio's plugin window is the frame
    }
    ~EditorWindow() override
    {
        editor->removeComponentListener (this);
        editor->processor.editorBeingDeleted (editor.get());     // (else the plugin keeps a dead editor and won't make a new one)
        editor = nullptr;           // the plugin's editor goes first (it may still talk to the plugin)
    }

    // follow Max Studio's window on our own, at the screen's refresh rate: its place comes straight from the
    // window server (Max Studio's messages can come late while its window is being dragged)
    void follow (int64 hostWindow, juce::Point<int> offsetInFrame)
    {
        followWindow = hostWindow;
        offset = offsetInFrame;
        if (! isTimerRunning()) startTimerHz (120);
    }

    void timerCallback() override
    {
       #if JUCE_MAC
        if (followWindow <= 0 || ! isVisible()) return;
        // (an array of window ids stored as plain values, as the call expects)
        const void* ids[] = { (const void*) (uintptr_t) (CGWindowID) followWindow };
        CFArrayRef idArray = CFArrayCreate (nullptr, ids, 1, nullptr);
        CFArrayRef list = CGWindowListCreateDescriptionFromArray (idArray);
        CFRelease (idArray);
        if (list == nullptr) return;
        if (CFArrayGetCount (list) > 0)
        {
            auto dict = (CFDictionaryRef) CFArrayGetValueAtIndex (list, 0);
            CGRect b;
            if (auto bd = (CFDictionaryRef) CFDictionaryGetValue (dict, kCGWindowBounds); bd != nullptr && CGRectMakeWithDictionaryRepresentation (bd, &b))
            {
                auto target = juce::Point<int> ((int) b.origin.x, (int) b.origin.y) + offset;
                if (target != getPosition()) setTopLeftPosition (target);
            }
        }
        CFRelease (list);
       #endif
    }

    void place (int x, int y, bool show, int64 hostWindow, int level)
    {
        setTopLeftPosition (x, y);
        if (show != isVisible()) setVisible (show);
       #if JUCE_MAC
        if (show)
            if (auto* peer = getPeer())
                if (auto* win = [(NSView*) peer->getNativeHandle() window])
                {
                    if ([win level] != level) [win setLevel: level];
                    if (hostWindow > 0) [win orderWindow: NSWindowAbove relativeTo: (NSInteger) hostWindow];
                    [win setHasShadow: NO];
                }
       #else
        ignoreUnused (hostWindow, level);
       #endif
    }

    void paint (Graphics& g) override { g.fillAll (Colours::black); }
    void resized() override { editor->setBounds (getLocalBounds()); }

private:
    int64 followWindow = 0;
    juce::Point<int> offset;
    std::unique_ptr<AudioProcessorEditor> editor;
    std::function<void (int, int)> onSize;
    void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
    {
        if (! wasResized) return;
        setSize (editor->getWidth(), editor->getHeight());
        if (onSize) onSize (getWidth(), getHeight());
    }
};

//==============================================================================
// the playhead the plugin sees: the DAW's transport, as the shared memory tells it
struct SharedPlayHead : public AudioPlayHead
{
    MaxBridge::SharedBlock* shm = nullptr;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        MaxBridge::Transport t;
        if (shm == nullptr || ! shm->readTransport (t) || ! t.valid) return p;
        p.setBpm (t.bpm);
        p.setTimeSignature (TimeSignature { t.num, t.den });
        p.setPpqPosition (t.ppq);
        p.setPpqPositionOfLastBarStart (t.ppqBar);
        p.setTimeInSamples (t.timeSamples);
        p.setTimeInSeconds (t.timeSec);
        p.setIsPlaying (t.playing != 0);
        p.setIsRecording (t.recording != 0);
        p.setIsLooping (t.looping != 0);
        p.setLoopPoints (LoopPoints { t.loopStartPpq, t.loopEndPpq });
        return p;
    }
};

//==============================================================================
class Worker : public ChildProcessWorker, private AudioProcessorParameter::Listener, private AudioProcessorListener, private Thread
{
public:
    Worker() : Thread ("Max Bridge audio") {}
    ~Worker() override { shutdownAudio(); }

    void handleConnectionLost() override
    {
        shutdownAudio();
        MessageManager::callAsync ([] { JUCEApplication::quit(); });
    }

    void handleMessageFromCoordinator (const MemoryBlock& mb) override
    {
        // everything on the message thread (plugins want that for loading, state and windows); the audio
        // never comes this way
        auto copy = std::make_shared<MemoryBlock> (mb);
        MessageManager::callAsync ([this, copy] { onMessageThread (*copy); });
    }

private:
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<AudioProcessor> testPlugin;
    AudioProcessor* proc = nullptr;
    Vst2Instance* vst2 = nullptr;
    AudioPluginFormatManager formats;
    std::unique_ptr<EditorWindow> window;
    MaxBridge::SharedChannel channel;
    SharedPlayHead playHead;
    AudioBuffer<float> buffer;
    MidiBuffer midi;
    double sampleRate = 44100; int maxBlock = 512;
    std::atomic<int> ignoreParam { -1 };
    std::atomic<bool> paused { true }, inProcess { false };
    SpinLock toHostLock;                       // the plugin may report changes from several threads
    String pluginName;

    void ensureFormats()
    {
        if (formats.getNumFormats() == 0) addDefaultFormatsToManager (formats);
    }
    AudioPluginFormat* juceFormat (int f)
    {
        ensureFormats();
        for (auto* fm : formats.getFormats())
        {
            if (f == MaxBridge::vst3 && fm->getName() == "VST3") return fm;
            if (f == MaxBridge::au && fm->getName() == "AudioUnit") return fm;
        }
        return nullptr;
    }

    void reply (int type, int id, std::function<void (MemoryOutputStream&)> payload = {})
    {
        sendMessageToCoordinator (MaxBridge::make (type | MaxBridge::replyFlag, id, std::move (payload)));
    }

    // ---- the audio thread: runs whatever the DAW sent, in chunks up to maxBlock
    void run() override
    {
        while (! threadShouldExit())
        {
            channel.waitWork();
            auto* shm = channel.get();
            if (shm == nullptr || threadShouldExit() || shm->quit.load()) break;
            inProcess = true;                 // (first this, then the look at `paused`: pauseAudio() sees one of the two)
            if (paused.load()) { inProcess = false; continue; }
            processAvailable (*shm);
            inProcess = false;
        }
    }

    // parameter changes from the DAW (automation and UI); only ever called by one consumer at a time
    // (the audio thread, or the control thread while the audio thread is paused)
    void applyParams (MaxBridge::SharedBlock& shm)
    {
        if (proc == nullptr) return;
        MaxBridge::ParamItem pi;
        auto& params = proc->getParameters();
        for (auto* ring : { &shm.paramsToPlugin, &shm.paramsToPluginUi })
            while (ring->pop (pi))
                if (auto* p = params[pi.index]) { ignoreParam = pi.index; p->setValue (pi.value); ignoreParam = -1; }
    }

    void processAvailable (MaxBridge::SharedBlock& shm)
    {
        applyParams (shm);          // knob moves arrive even when no audio runs (stopped transport)
        // (2026-12-24) room for every channel of every bus the plug-in has; only the first 16 travel
        const int chans = jmax (jmax (shm.numIn, shm.numOut, 1), proc != nullptr ? jmax (proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()) : 1);
        for (int guard = 0; guard < 64; ++guard)
        {
            const int avail = shm.inAvail();
            if (avail <= 0 || proc == nullptr) break;
            const int n = jmin (avail, maxBlock);
            buffer.setSize (chans, n, false, false, true);
            buffer.clear();
            const auto readPos = shm.inRead.load();
            MaxBridge::SharedBlock::get (shm.audioIn, jmin (shm.numIn, chans), readPos, buffer.getArrayOfWritePointers(), n);

            // MIDI for this chunk
            midi.clear();
            MaxBridge::MidiItem mi;
            while (shm.midiIn.peek (mi) && mi.pos < readPos + n)
            {
                shm.midiIn.pop (mi);
                midi.addEvent (mi.data, jlimit (1, 3, mi.size), (int) jlimit ((int64_t) 0, (int64_t) n - 1, mi.pos - readPos));
            }
            applyParams (shm);

            if (shm.bypass.load() == 0)
                proc->processBlock (buffer, midi);
            else
                midi.clear();

            if (shm.outSpace() >= n)
            {
                MaxBridge::SharedBlock::put (shm.audioOut, jmin (shm.numOut, chans), shm.outWrite.load(),
                                             buffer.getArrayOfReadPointers(), n);
                for (auto m : midi)
                {
                    if (m.numBytes > 3) continue;               // (2026-12-26: sysex is not carried; it went out cut to 3 bytes)
                    MaxBridge::MidiItem o {};
                    o.pos = readPos + m.samplePosition;
                    o.size = jmin (3, m.numBytes);
                    std::memcpy (o.data, m.data, (size_t) o.size);
                    shm.midiOut.push (o);
                }
                shm.outWrite.store (shm.outWrite.load() + n, std::memory_order_release);
            }
            else shm.slaveLate.fetch_add (1);
            shm.inRead.store (readPos + n, std::memory_order_release);
            shm.processedBlocks.fetch_add (1);
            if (proc->getLatencySamples() != shm.pluginLatency.load()) shm.pluginLatency.store (proc->getLatencySamples());
        }
        channel.postDone();
    }

    void startAudio()
    {
        if (! isThreadRunning())
        {
            startRealtimeThread (RealtimeOptions().withPriority (10).withMaximumProcessingTimeMs (5.0));
            if (! isThreadRunning()) startThread (Priority::highest);
        }
    }
    void shutdownAudio()
    {
        if (auto* shm = channel.get()) { shm->quit = 1; }
        signalThreadShouldExit();
        channel.postWork();
        stopThread (2000);
    }

    // waits until the audio thread is between chunks (for prepare / state changes)
    void pauseAudio()
    {
        paused = true;
        for (int i = 0; i < 400 && inProcess.load(); ++i) Thread::sleep (1);
    }

    void onMessageThread (const MemoryBlock& mb)
    {
        MemoryInputStream in (mb, false);
        auto type = in.readInt();
        auto id = in.readInt();
        switch (type)
        {
            case MaxBridge::hello:
                reply (type, id, [] (MemoryOutputStream& o)
                {
                    o.writeInt (MaxBridge::protocolVersion);
                   #if JUCE_INTEL
                    o.writeString ("x86_64");
                   #else
                    o.writeString ("arm64");
                   #endif
                    o.writeInt ((int) getpid());
                });
                break;

            case MaxBridge::scan:
            {
                auto fmt = in.readInt();
                auto path = in.readString();
                String error;
                OwnedArray<PluginDescription> found;
                std::strncpy (SlaveCrash::what, ("scan " + path).toRawUTF8(), sizeof (SlaveCrash::what) - 1);
                if (fmt == MaxBridge::test)
                {
                    auto* d = found.add (new PluginDescription());
                    d->name = "Test Gain"; d->pluginFormatName = "Test"; d->fileOrIdentifier = path; d->uniqueId = 1;
                    d->numInputChannels = d->numOutputChannels = 2; d->manufacturerName = "Max";
                }
                else if (fmt == MaxBridge::vst2)
                {
                    if (auto v = Vst2Instance::load (File (path), 44100.0, 512, error))
                    {
                        auto* d = found.add (new PluginDescription());
                        v->fillInPluginDescription (*d);
                    }
                }
                else if (auto* f = juceFormat (fmt))
                    f->findAllTypesForFile (found, path);
                else error = "this format is not available in Max Bridge";
                XmlElement list ("PLUGINS");
                list.setAttribute ("error", error);
                for (auto* d : found) list.addChildElement (d->createXml().release());
                reply (type, id, [&] (MemoryOutputStream& o) { o.writeString (list.toString()); });
                break;
            }

            case MaxBridge::load:
            {
                auto fmt = in.readInt();
                auto path = in.readString();
                auto uid = in.readInt();
                sampleRate = in.readDouble(); maxBlock = in.readInt();
                auto shmName = in.readString();
                String error;
                std::strncpy (SlaveCrash::what, ("load " + path).toRawUTF8(), sizeof (SlaveCrash::what) - 1);
                if (! channel.open (shmName, error)) { replyLoad (id, error); break; }
                if (fmt == MaxBridge::test) { testPlugin = std::make_unique<TestGain>(); proc = testPlugin.get(); }
                else if (fmt == MaxBridge::vst2)
                {
                    auto v = Vst2Instance::load (File (path), sampleRate, maxBlock, error);
                    vst2 = v.get();
                    plugin = std::move (v);
                    proc = plugin.get();
                }
                else if (auto* f = juceFormat (fmt))
                {
                    OwnedArray<PluginDescription> found;
                    f->findAllTypesForFile (found, path);
                    PluginDescription* pick = nullptr;
                    for (auto* d : found) if (pick == nullptr || d->uniqueId == uid) pick = d;
                    if (pick == nullptr) error = "no plugin found in " + path;
                    else plugin = f->createInstanceFromDescription (*pick, sampleRate, maxBlock, error);
                    proc = plugin.get();
                }
                else error = "this format is not available in Max Bridge";

                if (proc != nullptr)
                {
                    pluginName = proc->getName();
                    std::strncpy (SlaveCrash::what, (pluginName + " (" + path + ")").toRawUTF8(), sizeof (SlaveCrash::what) - 1);
                    proc->enableAllBuses();
                    playHead.shm = channel.get();
                    proc->setPlayHead (&playHead);
                    proc->prepareToPlay (sampleRate, maxBlock);
                    for (auto* p : proc->getParameters()) p->addListener (this);
                    proc->addListener (this);
                    auto* shm = channel.get();
                    shm->numIn = jmin (MaxBridge::maxChannels, proc->getTotalNumInputChannels());
                    shm->numOut = jmin (MaxBridge::maxChannels, proc->getTotalNumOutputChannels());
                    shm->pluginLatency = proc->getLatencySamples();
                    paused = false;
                    startAudio();
                }
                replyLoad (id, error);
                break;
            }

            case MaxBridge::prepare:
            {
                sampleRate = in.readDouble(); maxBlock = in.readInt();
                auto latencyFrames = in.readInt();
                pauseAudio();
                if (proc != nullptr) { proc->releaseResources(); if (auto* s = channel.get()) proc->setNonRealtime (s->nonRealtime.load() != 0); proc->prepareToPlay (sampleRate, maxBlock); }
                if (auto* shm = channel.get())
                {
                    // both sides start again from here: input empty, output primed with `latencyFrames` of silence
                    shm->sampleRate = sampleRate; shm->maxBlock = maxBlock;
                    shm->midiIn.clear(); shm->midiOut.clear();
                    shm->inRead = 0; shm->inWrite = 0;
                    for (int c = 0; c < MaxBridge::maxChannels; ++c) std::memset (shm->audioOut[c], 0, sizeof (shm->audioOut[c]));
                    shm->outRead = 0; shm->outWrite = latencyFrames;
                    channel.drainDone();
                    if (proc != nullptr) shm->pluginLatency = proc->getLatencySamples();
                }
                paused = false;
                reply (type, id, [&] (MemoryOutputStream& o) { o.writeInt (proc != nullptr ? proc->getLatencySamples() : 0); });
                break;
            }

            case MaxBridge::getState:
            {
                MemoryBlock state;
                pauseAudio();
                if (auto* shm = channel.get()) applyParams (*shm);      // changes still in the ring belong in the state
                // (2026-12-26, plugins-27) VST3 / AU: the sound goes on while the state is read, as when the plug-in runs in the app
                // itself (the recovery copy during a long playback stopped it for as long as the plug-in took: a hole in the sound)
                if (vst2 == nullptr) paused = false;
                if (proc != nullptr) proc->getStateInformation (state);
                paused = false;
                reply (type, id, [&] (MemoryOutputStream& o) { MaxBridge::writeBlob (o, state); });
                break;
            }

            case MaxBridge::setState:
            {
                auto state = MaxBridge::readBlob (in);
                if (proc != nullptr && state.getSize() > 0)
                {
                    pauseAudio();
                    proc->setStateInformation (state.getData(), (int) state.getSize());
                    paused = false;
                }
                // every parameter's new value goes back, so the host shows them at once
                reply (type, id, [&] (MemoryOutputStream& o)
                {
                    auto params = proc != nullptr ? proc->getParameters() : Array<AudioProcessorParameter*>();
                    o.writeInt (params.size());
                    for (auto* prm : params) o.writeFloat (prm->getValue());
                });
                break;
            }

            case MaxBridge::paramInfo:
            {
                auto idx = in.readInt();
                String text;
                if (proc != nullptr) if (auto* p = proc->getParameters()[idx]) text = p->getCurrentValueAsText();
                reply (type, id, [&] (MemoryOutputStream& o) { o.writeString (text); });
                break;
            }

            // (2026-12-26, plugins-43) the text of any value (automation, generic controls), and a typed text as a value
            case MaxBridge::paramText:
            {
                const auto idx = in.readInt(); const auto v = in.readFloat();
                auto answer = [this, idx, v]
                {
                    String text;
                    if (proc != nullptr) if (auto* p = proc->getParameters()[idx]) { text = p->getText (v, 64); if (const auto l = p->getLabel(); l.isNotEmpty() && ! text.endsWithIgnoreCase (l)) text << " " << l; }
                    sendMessageToCoordinator (MaxBridge::make (MaxBridge::paramText, 0, [&] (MemoryOutputStream& o) { o.writeInt (idx); o.writeFloat (v); o.writeString (text.trim()); }));
                };
                // (2026-12-26, c7-10) VST2 has only the text of the value it is at: the move (it comes another way) may not be here yet
                auto* now = vst2 != nullptr ? proc->getParameters()[idx] : nullptr;
                if (now != nullptr && std::abs (now->getValue() - v) > 0.0011f) Timer::callAfterDelay (60, answer); else answer();
                break;
            }
            case MaxBridge::paramFromText:
            {
                const auto idx = in.readInt(); const auto text = in.readString(); float v = -1.0f;
                if (proc != nullptr) if (auto* p = proc->getParameters()[idx]) v = p->getValueForText (text);
                reply (type, id, [&] (MemoryOutputStream& o) { o.writeFloat (v); });
                break;
            }

            case MaxBridge::showEditor:
                if (proc != nullptr && window == nullptr && proc->hasEditor())
                    if (auto* ed = proc->createEditorIfNeeded())
                    {
                        auto sendSize = [this] (int w, int h)
                        {
                            sendMessageToCoordinator (MaxBridge::make (MaxBridge::editorSize, 0, [&] (MemoryOutputStream& o) { o.writeInt (w); o.writeInt (h); }));
                        };
                        window = std::make_unique<EditorWindow> (ed, sendSize);
                        sendSize (window->getWidth(), window->getHeight());
                       #if JUCE_MAC
                        // Space in the plugin's window plays / stops Max Studio (the keyboard is in this process)
                        static ::id keyMonitor = nil;
                        if (keyMonitor == nil)
                            keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask: NSEventMaskKeyDown handler: ^NSEvent* (NSEvent* ev)
                            {
                                auto f = [ev modifierFlags] & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagShift);
                                if ([ev keyCode] == 49 && f == 0 && ! [ev isARepeat])
                                {
                                    // (not while the plugin has a text field in use)
                                    if ([[[ev window] firstResponder] isKindOfClass: [NSTextView class]]) return ev;
                                    sendMessageToCoordinator (MaxBridge::make (MaxBridge::hostKey, 0, [t = (double) [ev timestamp]] (MemoryOutputStream& o) { o.writeInt (49); o.writeDouble (t); }));
                                    return nil;
                                }
                                // (2026-12-26, plugins-43) Esc, Undo, Redo and Save are Max Studio's too
                                const auto code = (int) [ev keyCode];
                                const bool cmd = f == NSEventModifierFlagCommand, cmdShift = f == (NSEventModifierFlagCommand | NSEventModifierFlagShift);
                                if ((code == 53 && f == 0) || (code == 6 && (cmd || cmdShift)) || (code == 1 && cmd))
                                {
                                    if ([[[ev window] firstResponder] isKindOfClass: [NSTextView class]]) return ev;
                                    const int k = code + (f != 0 ? 0x10000 : 0) + (cmdShift ? 0x20000 : 0);
                                    if (! [ev isARepeat]) sendMessageToCoordinator (MaxBridge::make (MaxBridge::hostKey, 0, [k, t = (double) [ev timestamp]] (MemoryOutputStream& o) { o.writeInt (k); o.writeDouble (t); }));
                                    return nil;
                                }
                                return ev;
                            }];
                       #endif
                    }
                break;
            case MaxBridge::hideEditor:
                window = nullptr;           // closed: the next open makes a fresh editor (as every host does)
                break;
            case MaxBridge::editorPlace:
            {
                auto x = in.readInt(), y = in.readInt();
                auto visible = in.readBool(), hostActive = in.readBool();
                auto hostWindow = in.readInt64();
                auto level = in.readInt();
                auto ox = in.readInt(), oy = in.readInt();
                if (window != nullptr)
                {
                    window->follow (hostWindow, { ox, oy });
                    window->place (x, y, visible && (hostActive || Process::isForegroundProcess()), hostWindow, level);
                }
                break;
            }
            case MaxBridge::setBypass:
                if (auto* shm = channel.get()) shm->bypass = in.readBool() ? 1 : 0;
                break;
            default: break;
        }
    }

    void replyLoad (int id, const String& error)
    {
        reply (MaxBridge::load, id, [&] (MemoryOutputStream& o)
        {
            o.writeBool (proc != nullptr);
            o.writeString (error);
            o.writeInt (MaxBridge::protocolVersion);
            o.writeString (proc != nullptr ? proc->getName() : String());
            o.writeInt (proc != nullptr ? proc->getTotalNumInputChannels() : 0);
            o.writeInt (proc != nullptr ? proc->getTotalNumOutputChannels() : 0);
            o.writeInt (proc != nullptr ? proc->getLatencySamples() : 0);
            o.writeBool (proc != nullptr && proc->acceptsMidi());
            o.writeBool (proc != nullptr && proc->producesMidi());
            o.writeDouble (proc != nullptr ? proc->getTailLengthSeconds() : 0.0);
            o.writeBool (proc != nullptr && proc->hasEditor());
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
    }

    // a knob moved in the plugin's window (or the plugin changed it): to the DAW
    void parameterValueChanged (int index, float v) override
    {
        if (index == ignoreParam.load()) return;
        if (auto* shm = channel.get())
        {
            const SpinLock::ScopedLockType sl (toHostLock);
            shm->paramsToHost.push ({ index, v });
        }
    }
    void parameterGestureChanged (int index, bool starting) override
    {
        if (auto* shm = channel.get())
        {
            const SpinLock::ScopedLockType sl (toHostLock);
            shm->paramsToHost.push ({ index | (starting ? MaxBridge::gestureBegin : MaxBridge::gestureEnd), 0.0f });
        }
    }
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor* p, const ChangeDetails& d) override
    {
        if (d.latencyChanged)
        {
            if (auto* shm = channel.get()) shm->pluginLatency = p->getLatencySamples();
            sendMessageToCoordinator (MaxBridge::make (MaxBridge::latencyChanged, 0, [p] (MemoryOutputStream& o) { o.writeInt (p->getLatencySamples()); }));
        }
    }
};

//==============================================================================
class BridgeApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "Max Bridge"; }
    const String getApplicationVersion() override { return "2.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const String& commandLine) override
    {
        SystemStats::setApplicationCrashHandler (SlaveCrash::write);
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
