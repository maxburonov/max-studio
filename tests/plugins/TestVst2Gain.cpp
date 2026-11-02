// Max Bridge test plugin, VST2 ABI (our clean-room header only): stereo gain (param 0, default 0.5 -> x0.5),
// 32 samples of latency, MIDI through (every note is echoed to the output, transposed +12).
#include "../../src/bridge/Vst2Clean.h"
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <cmath>
using namespace Vst2;

namespace
{
    struct Plug
    {
        Effect fx {};
        HostCallback host = nullptr;
        float gain = 0.5f;
        float delay[2][32] {};
        int pos = 0;
        MidiEvent out[64] {};
        int numOut = 0;
    };

    Plug* self (Effect* e) { return static_cast<Plug*> (e->object); }

    VstIntPtr dispatch (Effect* e, int32_t op, int32_t index, VstIntPtr value, void* ptr, float)
    {
        auto* p = self (e);
        switch (op)
        {
            case opClose: delete p; return 1;
            case opGetParamName:    std::strcpy ((char*) ptr, "Gain"); return 1;
            case opGetParamLabel:   std::strcpy ((char*) ptr, "x"); return 1;
            case opGetParamDisplay: std::snprintf ((char*) ptr, 8, "%.2f", p->gain * 2.0f); return 1;
            case opGetEffectName:   std::strcpy ((char*) ptr, "Test VST2 Gain"); return 1;
            case opGetVendorString: std::strcpy ((char*) ptr, "Max Studio"); return 1;
            case opGetProductString:std::strcpy ((char*) ptr, "Test VST2 Gain"); return 1;
            case opGetVstVersion:   return 2400;
            case opCanBeAutomated:  return 1;
            case opCanDo:
                return (ptr != nullptr && (std::strcmp ((char*) ptr, "receiveVstMidiEvent") == 0 || std::strcmp ((char*) ptr, "sendVstMidiEvent") == 0
                                           || std::strcmp ((char*) ptr, "receiveVstEvents") == 0 || std::strcmp ((char*) ptr, "sendVstEvents") == 0)) ? 1 : 0;
            case opProcessEvents:
            {
                auto* ev = (Events*) ptr;
                p->numOut = 0;
                for (int i = 0; i < ev->numEvents && p->numOut < 64; ++i)
                    if (ev->events[i]->type == eventMidi)
                    {
                        auto m = *(MidiEvent*) ev->events[i];
                        if ((m.midiData[0] & 0xe0) == 0x80) m.midiData[1] = (char) std::min (127, m.midiData[1] + 12);
                        p->out[p->numOut++] = m;
                    }
                return 1;
            }
            default: (void) index; (void) value; return 0;
        }
    }

    void setParam (Effect* e, int32_t, float v) { self (e)->gain = v; }
    float getParam (Effect* e, int32_t) { return self (e)->gain; }

    void process (Effect* e, float** in, float** out, int32_t n)
    {
        auto* p = self (e);
        auto g = p->gain * 2.0f * 0.5f;      // default 0.5 -> x0.5, 1.0 -> x1
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < 2; ++c)
            {
                auto x = in[c][i];
                out[c][i] = p->delay[c][p->pos] * g;
                p->delay[c][p->pos] = x;
            }
            p->pos = (p->pos + 1) % 32;
        }
        if (p->numOut > 0 && p->host != nullptr)
        {
            struct { int32_t num; VstIntPtr res; Event* ev[64]; } list { p->numOut, 0, {} };
            for (int i = 0; i < p->numOut; ++i) list.ev[i] = (Event*) &p->out[i];
            p->host (e, hostProcessEvents, 0, 0, &list, 0.0f);
            p->numOut = 0;
        }
    }
}

extern "C" __attribute__ ((visibility ("default"))) Effect* VSTPluginMain (HostCallback host)
{
    if (host == nullptr || host (nullptr, hostVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;
    auto* p = new Plug();
    p->host = host;
    auto& e = p->fx;
    e.magic = effectMagic;
    e.dispatcher = dispatch;
    e.setParameter = setParam;
    e.getParameter = getParam;
    e.numPrograms = 1;
    e.numParams = 1;
    e.numInputs = 2;
    e.numOutputs = 2;
    e.flags = flagCanReplacing;
    e.initialDelay = 32;
    e.object = p;
    e.uniqueID = ('M' << 24) | ('S' << 16) | ('t' << 8) | 'g';
    e.version = 1;
    e.processReplacing = process;
    return &e;
}
