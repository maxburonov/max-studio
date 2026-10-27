#pragma once
// Max Studio <-> Max Bridge (the x86-64 helper that runs Intel-only VST3 plugins under Rosetta).
// One helper process per plugin. Messages are MemoryBlocks: int32 type, int32 request id, payload.
// A reply has type (request type | replyFlag) and the same id.

namespace MaxBridge
{
    static constexpr const char* commandLineId = "maxbridge-7f3a";

    enum Type : int
    {
        scan = 1,          // path                         -> XML list of PluginDescription
        load,              // path, uid, sampleRate, block -> ok, error, name, ins, outs, latency, params (name, default, steps, label)
        prepare,           // sampleRate, block            -> ok
        process,           // numSamples, numCh, floats (channel after channel), numMidi, (pos, size, bytes)...
                           //                              -> numCh, floats, numParamChanges, (index, value)...
        getState,          //                              -> blob
        setState,          // blob                         -> ok
        setParam,          // index, value                 (no reply)
        showEditor,        // (no reply)
        hideEditor,        // (no reply)
        paramChanged,      // from the helper, unasked: index, value (the user turned a knob in its window)
        latencyChanged,    // from the helper, unasked: samples
        replyFlag = 0x1000
    };

    inline MemoryBlock make (int type, int id, std::function<void (MemoryOutputStream&)> payload = {})
    {
        MemoryOutputStream o;
        o.writeInt (type);
        o.writeInt (id);
        if (payload) payload (o);
        return o.getMemoryBlock();
    }

    inline void writeBlob (MemoryOutputStream& o, const MemoryBlock& b) { o.writeInt ((int) b.getSize()); o.write (b.getData(), b.getSize()); }
    inline MemoryBlock readBlob (MemoryInputStream& in)
    {
        auto n = in.readInt();
        MemoryBlock b;
        if (n > 0 && n <= in.getNumBytesRemaining()) { b.setSize ((size_t) n); in.read (b.getData(), n); }
        return b;
    }

    // which CPU a bundle's main binary was built for (Mach-O header; universal = several)
    struct Archs { bool arm64 = false, x86_64 = false; };
    inline Archs archsOf (const File& bundleOrBinary)
    {
        Archs a;
        auto f = bundleOrBinary;
        if (f.isDirectory())
        {
            auto macos = f.getChildFile ("Contents/MacOS");
            auto exe = macos.getChildFile (f.getFileNameWithoutExtension());
            if (! exe.existsAsFile())
                for (auto& c : macos.findChildFiles (File::findFiles, false)) { exe = c; break; }
            f = exe;
        }
        FileInputStream in (f);
        if (! in.openedOk()) return a;
        auto magic = (uint32) in.readIntBigEndian();
        auto note = [&a] (uint32 cpu) { if (cpu == 0x0100000Cu) a.arm64 = true; if (cpu == 0x01000007u) a.x86_64 = true; };
        if (magic == 0xCAFEBABEu || magic == 0xCAFEBABFu)          // universal
        {
            auto n = (uint32) in.readIntBigEndian();
            for (uint32 i = 0; i < jmin (n, 16u); ++i)
            {
                note ((uint32) in.readIntBigEndian());
                in.skipNextBytes (magic == 0xCAFEBABFu ? 28 : 16);
            }
        }
        else if (magic == 0xCFFAEDFEu || magic == 0xCEFAEDFEu)      // thin, little-endian
            note ((uint32) in.readInt());
        return a;
    }

    // a VST3 that only has Intel code: this Apple Silicon build can't load it in-process
    inline bool needsBridge (const File& vst3)
    {
       #if JUCE_MAC && JUCE_ARM
        auto a = archsOf (vst3);
        return a.x86_64 && ! a.arm64;
       #else
        juce::ignoreUnused (vst3);
        return false;
       #endif
    }
}
