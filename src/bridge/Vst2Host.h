#pragma once
// Max Bridge: hosting one VST2 plugin (no Steinberg SDK; see Vst2Clean.h). Used inside the x86-64 slave.
#include "Vst2Clean.h"
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#else
 #include <dlfcn.h>
#endif

static_assert (sizeof (void*) != 8 || sizeof (Vst2::Effect) == 192, "Effect layout (64-bit)");

class Vst2Instance : public juce::AudioPluginInstance
{
public:
    // loads the plugin binary and opens the effect; error explains what failed
    static std::unique_ptr<Vst2Instance> load (const juce::File& path, double sr, int block, juce::String& error)
    {
        auto inst = std::unique_ptr<Vst2Instance> (new Vst2Instance (path));
        if (! inst->open (sr, block, error)) return nullptr;
        return inst;
    }

    ~Vst2Instance() override
    {
        if (effect != nullptr)
        {
            editorOpen = false;
            call (Vst2::opMainsChanged, 0, 0);
            call (Vst2::opClose);
            effect = nullptr;
        }
       #if JUCE_MAC
        if (bundle != nullptr) { CFBundleUnloadExecutable (bundle); CFRelease (bundle); }
       #else
        if (lib != nullptr) dlclose (lib);
       #endif
    }

    //==============================================================================
    void fillInPluginDescription (juce::PluginDescription& d) const override
    {
        d.name = name;
        d.descriptiveName = name;
        d.pluginFormatName = "VST";
        d.category = isSynthPlugin() ? "Synth" : "Effect";
        d.manufacturerName = vendor;
        d.version = juce::String (effect != nullptr ? effect->version : 0);
        d.fileOrIdentifier = file.getFullPathName();
        d.lastFileModTime = file.getLastModificationTime();
        d.uniqueId = d.deprecatedUid = effect != nullptr ? effect->uniqueID : 0;
        d.isInstrument = isSynthPlugin();
        d.numInputChannels = effect != nullptr ? effect->numInputs : 0;
        d.numOutputChannels = effect != nullptr ? effect->numOutputs : 0;
        d.hasSharedContainer = false;
    }

    const juce::String getName() const override { return name; }

    void prepareToPlay (double sr, int block) override
    {
        if (effect == nullptr) return;
        call (Vst2::opMainsChanged, 0, 0);
        call (Vst2::opSetSampleRate, 0, 0, nullptr, (float) sr);
        call (Vst2::opSetBlockSize, 0, block);
        sampleRateNow = sr; blockNow = block;
        inPtrs.assign ((size_t) juce::jmax (1, effect->numInputs), nullptr);
        outPtrs.assign ((size_t) juce::jmax (1, effect->numOutputs), nullptr);
        scratch.setSize (juce::jmax (1, effect->numInputs + effect->numOutputs), block, false, true, true);
        call (Vst2::opMainsChanged, 0, 1);
        call (Vst2::opStartProcess);
        setLatencySamples (effect->initialDelay);
    }

    void releaseResources() override
    {
        if (effect == nullptr) return;
        call (Vst2::opStopProcess);
        call (Vst2::opMainsChanged, 0, 0);
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const int n = buffer.getNumSamples();
        if (effect == nullptr || n == 0) { buffer.clear(); return; }
        if (n > scratch.getNumSamples()) scratch.setSize (scratch.getNumChannels(), n, false, true, true);
        updateTime (n);

        // MIDI in (preallocated list, up to 512 events per block)
        int ne = 0;
        for (auto m : midi)
        {
            if (ne >= (int) midiEvents.size() || m.numBytes > 3) continue;
            auto& e = midiEvents[(size_t) ne];
            std::memset (&e, 0, sizeof (e));
            e.type = Vst2::eventMidi; e.byteSize = sizeof (Vst2::MidiEvent);
            e.deltaFrames = juce::jlimit (0, n - 1, m.samplePosition);
            for (int i = 0; i < m.numBytes; ++i) e.midiData[i] = (char) m.data[i];
            eventList->events[ne] = reinterpret_cast<Vst2::Event*> (&e);
            ++ne;
        }
        if (ne > 0) { eventList->numEvents = ne; call (Vst2::opProcessEvents, 0, 0, eventList); }
        midi.clear();

        // separate input / output buffers (a plugin may write outputs before reading all inputs)
        const int ins = effect->numInputs, outs = effect->numOutputs;
        for (int c = 0; c < ins; ++c)
        {
            auto* d = scratch.getWritePointer (c);
            if (c < buffer.getNumChannels()) std::memcpy (d, buffer.getReadPointer (c), (size_t) n * sizeof (float));
            else std::memset (d, 0, (size_t) n * sizeof (float));
            inPtrs[(size_t) c] = d;
        }
        for (int c = 0; c < outs; ++c)
        {
            auto* d = scratch.getWritePointer (ins + c);
            std::memset (d, 0, (size_t) n * sizeof (float));
            outPtrs[(size_t) c] = d;
        }
        if (bypassed.load())
        {
            for (int c = 0; c < outs && c < ins; ++c) std::memcpy (outPtrs[(size_t) c], inPtrs[(size_t) c], (size_t) n * sizeof (float));
        }
        else if (effect->processReplacing != nullptr && (effect->flags & Vst2::flagCanReplacing) != 0)
            effect->processReplacing (effect, ins > 0 ? inPtrs.data() : nullptr, outPtrs.data(), n);
        else if (effect->processReplacing != nullptr)
            effect->processReplacing (effect, ins > 0 ? inPtrs.data() : nullptr, outPtrs.data(), n);

        for (int c = 0; c < buffer.getNumChannels(); ++c)
        {
            if (c < outs) std::memcpy (buffer.getWritePointer (c), outPtrs[(size_t) c], (size_t) n * sizeof (float));
            else buffer.clear (c, 0, n);
        }
        // MIDI the plugin sent during the block
        {
            const juce::SpinLock::ScopedLockType sl (midiOutLock);
            midi.swapWith (pendingMidiOut);
            pendingMidiOut.clear();
        }
        if (effect->initialDelay != getLatencySamples()) setLatencySamples (effect->initialDelay);
    }

    double getTailLengthSeconds() const override
    {
        auto t = effect != nullptr ? (int) const_cast<Vst2Instance*> (this)->call (Vst2::opGetTailSize) : 0;
        return t > 1 ? t / juce::jmax (1.0, sampleRateNow) : 0.0;
    }
    bool acceptsMidi() const override { return isSynthPlugin() || canDo ("receiveVstMidiEvent") || canDo ("receiveVstEvents"); }
    bool producesMidi() const override { return canDo ("sendVstMidiEvent") || canDo ("sendVstEvents"); }
    bool isSynthPlugin() const { return effect != nullptr && (effect->flags & Vst2::flagIsSynth) != 0; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override
    {
       #if JUCE_MAC
        return effect != nullptr && (effect->flags & Vst2::flagHasEditor) != 0;
       #else
        return false;
       #endif
    }

    int getNumPrograms() override { return effect != nullptr ? juce::jmax (1, effect->numPrograms) : 1; }
    int getCurrentProgram() override { return effect != nullptr ? (int) call (Vst2::opGetProgram) : 0; }
    void setCurrentProgram (int i) override { if (effect != nullptr) call (Vst2::opSetProgram, 0, i); }
    const juce::String getProgramName (int i) override
    {
        char buf[256] = {};
        if (effect != nullptr && call (Vst2::opGetProgramNameIndexed, i, -1, buf) != 0) return juce::String (juce::CharPointer_UTF8 (buf));
        if (i == getCurrentProgram()) { call (Vst2::opGetProgramName, 0, 0, buf); return juce::String (juce::CharPointer_UTF8 (buf)); }
        return {};
    }
    void changeProgramName (int, const juce::String&) override {}

    // state: the plugin's own chunk if it has one, else every parameter value
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        dest.reset();
        if (effect == nullptr) return;
        juce::MemoryOutputStream o (dest, false);
        if ((effect->flags & Vst2::flagProgramChunks) != 0)
        {
            void* data = nullptr;
            auto size = call (Vst2::opGetChunk, 0, 0, &data);
            o.writeInt (1);
            o.writeInt (getCurrentProgram());
            o.writeInt ((int) size);
            if (data != nullptr && size > 0) o.write (data, (size_t) size);
        }
        else
        {
            o.writeInt (2);
            o.writeInt (getCurrentProgram());
            o.writeInt (effect->numParams);
            for (int i = 0; i < effect->numParams; ++i) o.writeFloat (effect->getParameter (effect, i));
        }
    }

    void setStateInformation (const void* data, int size) override
    {
        if (effect == nullptr || size < 8) return;
        juce::MemoryInputStream in (data, (size_t) size, false);
        auto kind = in.readInt();
        auto program = in.readInt();
        if (kind == 1)
        {
            auto len = in.readInt();
            juce::MemoryBlock chunk;
            if (len > 0 && len <= in.getNumBytesRemaining()) { chunk.setSize ((size_t) len); in.read (chunk.getData(), len); }
            if (effect->numPrograms > 1) call (Vst2::opSetProgram, 0, program);
            if (chunk.getSize() > 0) call (Vst2::opSetChunk, 0, (Vst2::VstIntPtr) chunk.getSize(), chunk.getData());
        }
        else if (kind == 2)
        {
            if (effect->numPrograms > 1) call (Vst2::opSetProgram, 0, program);
            auto n = in.readInt();
            for (int i = 0; i < n && i < effect->numParams && ! in.isExhausted(); ++i) effect->setParameter (effect, i, in.readFloat());
        }
        for (auto* p : getParameters()) p->sendValueChangedMessageToListeners (p->getValue());
    }

    void setBypassed (bool b) { bypassed = b; }

    //==============================================================================
    // the host side of the callback (any thread)
    Vst2::VstIntPtr hostCallback (int32_t op, int32_t index, Vst2::VstIntPtr value, void* ptr, float opt)
    {
        switch (op)
        {
            case Vst2::hostAutomate:
                if (auto* p = dynamic_cast<Param*> (getParameters()[index])) p->fromPlugin (opt);
                return 1;
            case Vst2::hostBeginEdit:
                if (auto* p = getParameters()[index]) p->beginChangeGesture();
                return 1;
            case Vst2::hostEndEdit:
                if (auto* p = getParameters()[index]) p->endChangeGesture();
                return 1;
            case Vst2::hostGetTime:              return (Vst2::VstIntPtr) &timeInfo;
            case Vst2::hostProcessEvents:
            {
                if (auto* evs = static_cast<Vst2::Events*> (ptr))
                {
                    const juce::SpinLock::ScopedLockType sl (midiOutLock);
                    for (int i = 0; i < evs->numEvents; ++i)
                        if (evs->events[i] != nullptr && evs->events[i]->type == Vst2::eventMidi)
                        {
                            auto* me = reinterpret_cast<Vst2::MidiEvent*> (evs->events[i]);
                            pendingMidiOut.addEvent (juce::MidiMessage ((juce::uint8) me->midiData[0], (juce::uint8) me->midiData[1], (juce::uint8) me->midiData[2]), me->deltaFrames);
                        }
                }
                return 1;
            }
            case Vst2::hostIOChanged:
                if (effect != nullptr) setLatencySamples (effect->initialDelay);
                return 1;
            case Vst2::hostSizeWindow:
                if (onSizeWindow) juce::MessageManager::callAsync ([this, w = index, h = (int) value] { if (onSizeWindow) onSizeWindow (w, h); });
                return 1;
            case Vst2::hostGetSampleRate:        return (Vst2::VstIntPtr) sampleRateNow;
            case Vst2::hostGetBlockSize:         return (Vst2::VstIntPtr) blockNow;
            case Vst2::hostGetInputLatency:
            case Vst2::hostGetOutputLatency:     return 0;
            case Vst2::hostGetCurrentProcessLevel: return juce::MessageManager::existsAndIsCurrentThread() ? 1 : 2;
            case Vst2::hostGetAutomationState:   return 1;
            case Vst2::hostGetVendorString:      if (ptr) std::strcpy (static_cast<char*> (ptr), "Max"); return 1;
            case Vst2::hostGetProductString:     if (ptr) std::strcpy (static_cast<char*> (ptr), "Max Studio"); return 1;
            case Vst2::hostGetVendorVersion:     return 1000;
            case Vst2::hostCanDo:
            {
                juce::String s (static_cast<const char*> (ptr));
                for (auto* yes : { "sendVstEvents", "sendVstMidiEvent", "receiveVstEvents", "receiveVstMidiEvent",
                                   "sendVstTimeInfo", "sizeWindow", "supplyIdle", "startStopProcess" })
                    if (s == yes) return 1;
                return 0;
            }
            case Vst2::hostGetLanguage:          return 1;     // English
            case Vst2::hostUpdateDisplay:        updateHostDisplay(); return 1;
            case Vst2::hostIdle:                 return 1;
            default: break;
        }
        juce::ignoreUnused (value);
        return 0;
    }

    Vst2::Effect* getEffect() const noexcept { return effect; }
    void setTransport (const juce::AudioPlayHead::PositionInfo& p) { position = p; }
    std::function<void (int, int)> onSizeWindow;
    std::atomic<bool> editorOpen { false };

    Vst2::VstIntPtr call (int32_t op, int32_t index = 0, Vst2::VstIntPtr value = 0, void* ptr = nullptr, float opt = 0.0f)
    {
        return effect != nullptr ? effect->dispatcher (effect, op, index, value, ptr, opt) : 0;
    }

private:
    struct Param : public juce::AudioPluginInstance::HostedParameter
    {
        Param (Vst2Instance& o, int i) : owner (o), index (i) {}
        float getValue() const override { return owner.effect != nullptr ? owner.effect->getParameter (owner.effect, index) : 0.0f; }
        void setValue (float v) override { if (owner.effect != nullptr) owner.effect->setParameter (owner.effect, index, v); }
        void fromPlugin (float v) { sendValueChangedMessageToListeners (v); }
        float getDefaultValue() const override { return defaultValue; }
        juce::String getName (int maxLen) const override { return owner.paramString (Vst2::opGetParamName, index).substring (0, maxLen); }
        juce::String getLabel() const override { return owner.paramString (Vst2::opGetParamLabel, index); }
        juce::String getText (float, int) const override { return owner.paramString (Vst2::opGetParamDisplay, index); }
        // (2026-12-26, c7-10) VST2 cannot read a text: a plain number 0..1 is the value, for anything else -1 (not understood)
        float getValueForText (const juce::String& t) const override
        {
            const auto s = t.trim();
            const float v = s.containsAnyOf ("0123456789") && s.containsOnly ("0123456789.") ? s.getFloatValue() : -1.0f;
            return v <= 1.0f ? v : -1.0f;
        }
        bool isAutomatable() const override { return owner.call (Vst2::opCanBeAutomated, index) != 0 || true; }
        juce::String getParameterID() const override { return juce::String (index); }
        Vst2Instance& owner;
        int index;
        float defaultValue = 0.0f;
    };

    explicit Vst2Instance (const juce::File& f) : file (f)
    {
        midiEvents.resize (512);
        eventStorage.calloc (sizeof (Vst2::Events) + sizeof (Vst2::Event*) * 512);
        eventList = reinterpret_cast<Vst2::Events*> (eventStorage.get());
    }

    static Vst2::VstIntPtr callbackEntry (Vst2::Effect* e, int32_t op, int32_t index, Vst2::VstIntPtr value, void* ptr, float opt)
    {
        if (op == Vst2::hostVersion) return 2400;
        if (e != nullptr && e->hostReserved1 != 0)
            return reinterpret_cast<Vst2Instance*> (e->hostReserved1)->hostCallback (op, index, value, ptr, opt);
        if (op == Vst2::hostCurrentId) return 0;
        if (op == Vst2::hostGetSampleRate) return 44100;
        if (op == Vst2::hostGetBlockSize) return 512;
        if (op == Vst2::hostCanDo) return 0;
        return 0;
    }

    bool open (double sr, int block, juce::String& error)
    {
        Vst2::EntryProc entry = nullptr;
       #if JUCE_MAC
        auto url = CFURLCreateFromFileSystemRepresentation (nullptr, (const UInt8*) file.getFullPathName().toRawUTF8(),
                                                            (CFIndex) file.getFullPathName().getNumBytesAsUTF8(), file.isDirectory());
        bundle = url != nullptr ? CFBundleCreate (nullptr, url) : nullptr;
        if (url != nullptr) CFRelease (url);
        if (bundle == nullptr) { error = "not a plugin bundle: " + file.getFullPathName(); return false; }
        CFErrorRef cfErr = nullptr;
        if (! CFBundleLoadExecutableAndReturnError (bundle, &cfErr))
        {
            error = "the plugin's code could not be loaded";
            if (cfErr != nullptr)
            {
                if (auto desc = CFErrorCopyDescription (cfErr)) { error << ": " << juce::String::fromCFString (desc); CFRelease (desc); }
                CFRelease (cfErr);
            }
            return false;
        }
        for (auto* sym : { "VSTPluginMain", "main_macho", "main" })
            if (entry == nullptr)
                if (auto cfs = CFStringCreateWithCString (nullptr, sym, kCFStringEncodingUTF8))
                {
                    entry = (Vst2::EntryProc) CFBundleGetFunctionPointerForName (bundle, cfs);
                    CFRelease (cfs);
                }
       #else
        lib = dlopen (file.getFullPathName().toRawUTF8(), RTLD_NOW | RTLD_LOCAL);
        if (lib == nullptr) { error = juce::String ("the plugin's code could not be loaded: ") + dlerror(); return false; }
        for (auto* sym : { "VSTPluginMain", "main" })
            if (entry == nullptr) entry = (Vst2::EntryProc) dlsym (lib, sym);
       #endif
        if (entry == nullptr) { error = "no VST2 entry point (VSTPluginMain) in the plugin"; return false; }
        effect = entry (&callbackEntry);
        if (effect == nullptr || effect->magic != Vst2::effectMagic) { error = "the plugin did not return a VST2 effect"; effect = nullptr; return false; }
        effect->hostReserved1 = reinterpret_cast<Vst2::VstIntPtr> (this);
        call (Vst2::opOpen);

        char buf[256] = {};
        if (call (Vst2::opGetEffectName, 0, 0, buf) != 0 && buf[0] != 0) name = juce::String (juce::CharPointer_UTF8 (buf));
        if (name.isEmpty()) { std::memset (buf, 0, sizeof (buf)); call (Vst2::opGetProductString, 0, 0, buf); name = juce::String (juce::CharPointer_UTF8 (buf)); }
        if (name.isEmpty()) name = file.getFileNameWithoutExtension();
        std::memset (buf, 0, sizeof (buf));
        call (Vst2::opGetVendorString, 0, 0, buf);
        vendor = juce::String (juce::CharPointer_UTF8 (buf));

        for (int i = 0; i < effect->numParams; ++i)
        {
            auto* p = new Param (*this, i);
            p->defaultValue = effect->getParameter (effect, i);
            addHostedParameter (std::unique_ptr<HostedParameter> (p));
        }
        setPlayConfigDetails (effect->numInputs, effect->numOutputs, sr, block);
        prepareToPlay (sr, block);
        return true;
    }

    bool canDo (const char* what) const
    {
        return effect != nullptr && const_cast<Vst2Instance*> (this)->call (Vst2::opCanDo, 0, 0, const_cast<char*> (what)) > 0;
    }

    juce::String paramString (int32_t op, int index) const
    {
        char buf[256] = {};
        const_cast<Vst2Instance*> (this)->call (op, index, 0, buf);
        return juce::String (juce::CharPointer_UTF8 (buf)).trim();
    }

    void updateTime (int n)
    {
        if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) position = *p;       // (2026-12-24: it stayed at 120 BPM, bar 1)
        std::memset (&timeInfo, 0, sizeof (timeInfo));
        timeInfo.sampleRate = sampleRateNow;
        timeInfo.samplePos = (double) position.getTimeInSamples().orFallback (0);
        timeInfo.nanoSeconds = juce::Time::getMillisecondCounterHiRes() * 1.0e6;
        timeInfo.ppqPos = position.getPpqPosition().orFallback (0.0);
        timeInfo.tempo = position.getBpm().orFallback (120.0);
        timeInfo.barStartPos = position.getPpqPositionOfLastBarStart().orFallback (0.0);
        if (auto loop = position.getLoopPoints()) { timeInfo.cycleStartPos = loop->ppqStart; timeInfo.cycleEndPos = loop->ppqEnd; }
        auto sig = position.getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature());
        timeInfo.timeSigNumerator = sig.numerator; timeInfo.timeSigDenominator = sig.denominator;
        timeInfo.samplesToNextClock = 0;
        timeInfo.flags = Vst2::timeNanosValid | Vst2::timePpqValid | Vst2::timeTempoValid | Vst2::timeBarsValid | Vst2::timeSigValid
                       | (position.getIsPlaying() ? Vst2::timePlaying : 0) | (position.getIsRecording() ? Vst2::timeRecording : 0)
                       | (position.getIsLooping() ? (Vst2::timeCycleActive | Vst2::timeCycleValid) : 0);
        juce::ignoreUnused (n);
    }

    juce::File file;
    juce::String name, vendor;
    Vst2::Effect* effect = nullptr;
   #if JUCE_MAC
    CFBundleRef bundle = nullptr;
   #else
    void* lib = nullptr;
   #endif
    double sampleRateNow = 44100.0;
    int blockNow = 512;
    std::vector<float*> inPtrs, outPtrs;
    juce::AudioBuffer<float> scratch;
    std::vector<Vst2::MidiEvent> midiEvents;
    juce::HeapBlock<char> eventStorage;
    Vst2::Events* eventList = nullptr;
    juce::SpinLock midiOutLock;
    juce::MidiBuffer pendingMidiOut;
    Vst2::TimeInfo timeInfo {};
    juce::AudioPlayHead::PositionInfo position;
    std::atomic<bool> bypassed { false };
};
