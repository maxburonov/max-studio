#pragma once
// A minimal, clean-room description of the VST 2.x binary interface, written for Max Bridge from public
// knowledge of the ABI (struct layout, opcode numbers and calling convention that every VST2 host and plugin
// agree on). No Steinberg SDK file was used or copied. Only what Max Bridge needs is here; names are our own.
#include <cstdint>

namespace Vst2
{
    using VstIntPtr = intptr_t;
    struct Effect;

    using HostCallback   = VstIntPtr (*) (Effect*, int32_t opcode, int32_t index, VstIntPtr value, void* ptr, float opt);
    using DispatcherProc = VstIntPtr (*) (Effect*, int32_t opcode, int32_t index, VstIntPtr value, void* ptr, float opt);
    using ProcessProc    = void (*) (Effect*, float** inputs, float** outputs, int32_t sampleFrames);
    using ProcessDblProc = void (*) (Effect*, double** inputs, double** outputs, int32_t sampleFrames);
    using SetParamProc   = void (*) (Effect*, int32_t index, float value);
    using GetParamProc   = float (*) (Effect*, int32_t index);
    using EntryProc      = Effect* (*) (HostCallback);

    constexpr int32_t effectMagic = ('V' << 24) | ('s' << 16) | ('t' << 8) | 'P';

    // the plugin object every VST2 plugin returns from its entry point
    struct Effect
    {
        int32_t magic;
        DispatcherProc dispatcher;
        ProcessProc processDeprecated;
        SetParamProc setParameter;
        GetParamProc getParameter;
        int32_t numPrograms;
        int32_t numParams;
        int32_t numInputs;
        int32_t numOutputs;
        int32_t flags;
        VstIntPtr hostReserved1;      // the host may keep its own pointer here
        VstIntPtr hostReserved2;
        int32_t initialDelay;         // latency in samples
        int32_t realQualities;
        int32_t offQualities;
        float ioRatio;
        void* object;
        void* user;
        int32_t uniqueID;
        int32_t version;
        ProcessProc processReplacing;
        ProcessDblProc processDoubleReplacing;
        char future[56];
    };

    // Effect::flags
    enum : int32_t
    {
        flagHasEditor     = 1 << 0,
        flagCanReplacing  = 1 << 4,
        flagProgramChunks = 1 << 5,
        flagIsSynth       = 1 << 8,
        flagNoSoundInStop = 1 << 9,
        flagCanDoubleReplacing = 1 << 12
    };

    // host -> plugin (dispatcher opcodes)
    enum : int32_t
    {
        opOpen = 0, opClose = 1, opSetProgram = 2, opGetProgram = 3, opSetProgramName = 4, opGetProgramName = 5,
        opGetParamLabel = 6, opGetParamDisplay = 7, opGetParamName = 8,
        opSetSampleRate = 10, opSetBlockSize = 11, opMainsChanged = 12,
        opEditGetRect = 13, opEditOpen = 14, opEditClose = 15, opEditIdle = 19,
        opGetChunk = 23, opSetChunk = 24,
        opProcessEvents = 25, opCanBeAutomated = 26,
        opGetProgramNameIndexed = 29,
        opGetPlugCategory = 35,
        opSetBypass = 44,
        opGetEffectName = 45, opGetVendorString = 47, opGetProductString = 48, opGetVendorVersion = 49,
        opCanDo = 51, opGetTailSize = 52,
        opGetParameterProperties = 56, opGetVstVersion = 58,
        opStartProcess = 71, opStopProcess = 72
    };

    // plugin -> host (callback opcodes)
    enum : int32_t
    {
        hostAutomate = 0, hostVersion = 1, hostCurrentId = 2, hostIdle = 3,
        hostGetTime = 7, hostProcessEvents = 8,
        hostIOChanged = 13, hostSizeWindow = 15, hostGetSampleRate = 16, hostGetBlockSize = 17,
        hostGetInputLatency = 18, hostGetOutputLatency = 19,
        hostGetCurrentProcessLevel = 23, hostGetAutomationState = 24,
        hostGetVendorString = 32, hostGetProductString = 33, hostGetVendorVersion = 34,
        hostCanDo = 37, hostGetLanguage = 38, hostGetDirectory = 41, hostUpdateDisplay = 42,
        hostBeginEdit = 43, hostEndEdit = 44
    };

    // MIDI events
    enum : int32_t { eventMidi = 1, eventSysex = 6 };

    struct Event
    {
        int32_t type;
        int32_t byteSize;
        int32_t deltaFrames;
        int32_t flags;
        char data[16];
    };

    struct MidiEvent
    {
        int32_t type;             // eventMidi
        int32_t byteSize;         // sizeof (MidiEvent)
        int32_t deltaFrames;      // offset in the block
        int32_t flags;
        int32_t noteLength;
        int32_t noteOffset;
        char midiData[4];
        char detune;
        char noteOffVelocity;
        char reserved1;
        char reserved2;
    };

    // a list of events; the array really holds numEvents pointers (declared with 2, as the ABI does)
    struct Events
    {
        int32_t numEvents;
        VstIntPtr reserved;
        Event* events[2];
    };

    // musical time for the plugin (hostGetTime)
    struct TimeInfo
    {
        double samplePos;
        double sampleRate;
        double nanoSeconds;
        double ppqPos;
        double tempo;
        double barStartPos;
        double cycleStartPos;
        double cycleEndPos;
        int32_t timeSigNumerator;
        int32_t timeSigDenominator;
        int32_t smpteOffset;
        int32_t smpteFrameRate;
        int32_t samplesToNextClock;
        int32_t flags;
    };

    enum : int32_t
    {
        timeChanged = 1, timePlaying = 1 << 1, timeCycleActive = 1 << 2, timeRecording = 1 << 3,
        timeNanosValid = 1 << 8, timePpqValid = 1 << 9, timeTempoValid = 1 << 10, timeBarsValid = 1 << 11,
        timeCycleValid = 1 << 12, timeSigValid = 1 << 13
    };

    struct Rect { int16_t top, left, bottom, right; };

    static_assert (sizeof (MidiEvent) == 32, "MidiEvent layout");
    static_assert (sizeof (TimeInfo) == 88, "TimeInfo layout");
}
