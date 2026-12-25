#pragma once
// Max Studio <-> Max Bridge, protocol version 5.
//
// One bridge process ("slave") per plugin instance. Two channels:
//  - CONTROL: JUCE ChildProcess pipe. Request / reply messages (int32 type, int32 id, payload) for everything that
//    is not audio: scan, load, prepare, state, editor, shutdown. Replies carry (type | replyFlag) and the same id.
//  - AUDIO: one shared-memory block per plugin (SharedBlock below) with single-producer / single-consumer
//    lock-free rings for audio, MIDI, parameter changes and the transport, plus two named semaphores
//    (host -> slave "work", slave -> host "done"). The DAW's audio thread only copies into / out of the rings
//    and posts a semaphore: no allocation, no locks, no waiting (in real time).
//
// Real time: the rings are pipelined one block deep (the output ring starts with `maxBlock` samples of
// silence), so the DAW never waits for the slave; the extra latency is reported for delay compensation.
// A slave that is late only causes missing samples (silence), never a blocked DAW. Offline rendering
// waits for each block instead (exact, still with the same latency).

#include <atomic>
#include <cstring>

namespace MaxBridge
{
    static constexpr int protocolVersion = 7;
    static constexpr const char* commandLineId = "maxbridge-7f3a";

    // ---- control messages
    enum Type : int
    {
        hello = 1,         //                                  -> protocolVersion, slave arch, pid
        scan,              // format, path                     -> XML list of PluginDescription
        load,              // format, path, uid, sr, maxBlock, shmName
                           //                                  -> ok, error, name, ins, outs, latency, midiIn, midiOut, tail, hasEditor, params...
        prepare,           // sampleRate, maxBlock             -> ok        (the host resets the rings after the reply)
        getState,          //                                  -> blob
        setState,          // blob                             -> numParams, values (the host shows them at once)
        showEditor,        // (no reply)
        hideEditor,        // (no reply)
        setBypass,         // bool (no reply)
        latencyChanged,    // from the slave, unasked: samples
        paramInfo,         // index                            -> text of the current value
        editorPlace,       // x, y, visible, hostActive, hostWindowNumber (int64), hostWindowLevel,
                           // offsetX, offsetY (the editor's place inside the host window's frame)  (no reply)
                           //   the plugin's window sits exactly in Max Studio's plugin window, as if it were inside it
        editorSize,        // from the slave, unasked: w, h of the plugin's window
        hostKey,           // from the slave, unasked: a key pressed in the plugin's window that is Max Studio's (Space; 2026-12-26: Esc,
                           // Cmd+Z, Cmd+Shift+Z, Cmd+S): the Mac key code, + 0x10000 with Cmd, + 0x20000 with Shift
        paramText,         // index, value (no reply)          -> from the slave as the same message: index, value, its text
        paramFromText,     // index, text                      -> the value
        replyFlag = 0x1000
    };

    enum Format : int { vst3 = 0, au = 1, vst2 = 2, test = 9 };

    inline const char* formatName (int f)
    {
        switch (f) { case vst3: return "VST3 (Intel)"; case au: return "AU (Intel)"; case vst2: return "VST (Intel)"; default: return "Test"; }
    }

    inline juce::MemoryBlock make (int type, int id, std::function<void (juce::MemoryOutputStream&)> payload = {})
    {
        juce::MemoryOutputStream o;
        o.writeInt (type);
        o.writeInt (id);
        if (payload) payload (o);
        return o.getMemoryBlock();
    }

    inline void writeBlob (juce::MemoryOutputStream& o, const juce::MemoryBlock& b) { o.writeInt ((int) b.getSize()); o.write (b.getData(), b.getSize()); }
    inline juce::MemoryBlock readBlob (juce::MemoryInputStream& in)
    {
        auto n = in.readInt();
        juce::MemoryBlock b;
        if (n > 0 && n <= in.getNumBytesRemaining()) { b.setSize ((size_t) n); in.read (b.getData(), n); }
        return b;
    }

    //==============================================================================
    // shared memory layout (fixed size, plain data, the same on both sides: x86-64 and arm64 are both 64-bit LE)
    static constexpr uint32_t shmMagic = 0x4d534231;        // "MSB1"
    static constexpr int maxChannels = 16;
    static constexpr int ringFrames = 32768;                // per channel, power of two (plenty for blocks up to 8192)
    static constexpr int midiRingSize = 2048;
    static constexpr int paramRingSize = 4096;

    // single producer / single consumer ring of fixed-size items
    template <typename Item, int Size>
    struct Ring
    {
        static_assert ((Size & (Size - 1)) == 0, "power of two");
        std::atomic<int64_t> write { 0 }, read { 0 };
        Item items[Size];

        int available() const noexcept    { return (int) (write.load (std::memory_order_acquire) - read.load (std::memory_order_acquire)); }
        bool push (const Item& it) noexcept
        {
            auto w = write.load (std::memory_order_relaxed);
            if (w - read.load (std::memory_order_acquire) >= Size) return false;       // full: dropped
            items[w & (Size - 1)] = it;
            write.store (w + 1, std::memory_order_release);
            return true;
        }
        bool pop (Item& it) noexcept
        {
            auto r = read.load (std::memory_order_relaxed);
            if (write.load (std::memory_order_acquire) - r <= 0) return false;
            it = items[r & (Size - 1)];
            read.store (r + 1, std::memory_order_release);
            return true;
        }
        bool peek (Item& it) const noexcept
        {
            auto r = read.load (std::memory_order_relaxed);
            if (write.load (std::memory_order_acquire) - r <= 0) return false;
            it = items[r & (Size - 1)];
            return true;
        }
        void clear() noexcept { read.store (write.load()); }
    };

    struct MidiItem  { int64_t pos; int32_t size; uint8_t data[4]; };       // pos: in stream samples
    struct ParamItem { int32_t index; float value; };
    // paramsToHost carries where a knob move begins and ends too (value unused): these bits on top of the index
    static constexpr int32_t gestureBegin = 0x40000000, gestureEnd = 0x20000000, indexMask = 0x1fffffff;

    struct Transport
    {
        double ppq = 0, bpm = 120, ppqBar = 0, loopStartPpq = 0, loopEndPpq = 0, timeSec = 0;
        int64_t timeSamples = 0;
        int32_t num = 4, den = 4;
        int32_t playing = 0, recording = 0, looping = 0, valid = 0;
    };

    struct SharedBlock
    {
        uint32_t magic = shmMagic;
        int32_t version = protocolVersion;
        int32_t numIn = 2, numOut = 2, maxBlock = 512;
        double sampleRate = 44100.0;

        // audio: frames written / read, per direction (all channels move together)
        std::atomic<int64_t> inWrite { 0 }, inRead { 0 }, outWrite { 0 }, outRead { 0 };
        float audioIn [maxChannels][ringFrames];
        float audioOut[maxChannels][ringFrames];

        Ring<MidiItem, midiRingSize> midiIn, midiOut;
        // DAW -> plugin: one ring per producer thread (the DAW's audio thread: automation; its message thread: UI)
        Ring<ParamItem, paramRingSize> paramsToPlugin, paramsToPluginUi, paramsToHost;

        // transport (seqlock: odd = being written)
        std::atomic<uint32_t> transportSeq { 0 };
        Transport transport;

        std::atomic<int32_t> bypass { 0 }, nonRealtime { 0 }, pluginLatency { 0 }, slaveLate { 0 };
        std::atomic<int64_t> processedBlocks { 0 }, heartbeat { 0 };
        std::atomic<int32_t> quit { 0 };

        // host side, audio thread
        int inSpace() const noexcept  { return ringFrames - (int) (inWrite.load (std::memory_order_acquire) - inRead.load (std::memory_order_acquire)); }
        int outAvail() const noexcept { return (int) (outWrite.load (std::memory_order_acquire) - outRead.load (std::memory_order_acquire)); }
        int inAvail() const noexcept  { return (int) (inWrite.load (std::memory_order_acquire) - inRead.load (std::memory_order_acquire)); }
        int outSpace() const noexcept { return ringFrames - outAvail(); }

        // copies n frames of `chans` channels into a ring at position pos
        static void put (float (*ring)[ringFrames], int chans, int64_t pos, const float* const* src, int n) noexcept
        {
            for (int c = 0; c < chans; ++c)
            {
                auto start = (int) (pos & (ringFrames - 1));
                auto first = std::min (n, ringFrames - start);
                if (src != nullptr && src[c] != nullptr)
                {
                    std::memcpy (ring[c] + start, src[c], (size_t) first * sizeof (float));
                    if (n > first) std::memcpy (ring[c], src[c] + first, (size_t) (n - first) * sizeof (float));
                }
                else
                {
                    std::memset (ring[c] + start, 0, (size_t) first * sizeof (float));
                    if (n > first) std::memset (ring[c], 0, (size_t) (n - first) * sizeof (float));
                }
            }
        }
        static void get (const float (*ring)[ringFrames], int chans, int64_t pos, float* const* dst, int n) noexcept
        {
            for (int c = 0; c < chans; ++c)
            {
                auto start = (int) (pos & (ringFrames - 1));
                auto first = std::min (n, ringFrames - start);
                std::memcpy (dst[c], ring[c] + start, (size_t) first * sizeof (float));
                if (n > first) std::memcpy (dst[c] + first, ring[c], (size_t) (n - first) * sizeof (float));
            }
        }

        void writeTransport (const Transport& t) noexcept
        {
            auto s = transportSeq.load (std::memory_order_relaxed);
            transportSeq.store (s + 1, std::memory_order_release);
            std::atomic_thread_fence (std::memory_order_release);
            transport = t;
            std::atomic_thread_fence (std::memory_order_release);
            transportSeq.store (s + 2, std::memory_order_release);
        }
        bool readTransport (Transport& t) const noexcept
        {
            for (int tries = 0; tries < 4; ++tries)
            {
                auto s0 = transportSeq.load (std::memory_order_acquire);
                if (s0 & 1u) continue;
                std::atomic_thread_fence (std::memory_order_acquire);
                t = transport;
                std::atomic_thread_fence (std::memory_order_acquire);
                if (transportSeq.load (std::memory_order_acquire) == s0) return true;
            }
            return false;
        }
    };

    //==============================================================================
    // which CPU a bundle's main binary was built for (Mach-O header; universal = several)
    struct Archs { bool arm64 = false, x86_64 = false, readable = false; };
    inline Archs archsOf (const juce::File& bundleOrBinary)
    {
        Archs a;
        auto f = bundleOrBinary;
        if (f.isDirectory())
        {
            auto macos = f.getChildFile ("Contents/MacOS");
            auto exe = macos.getChildFile (f.getFileNameWithoutExtension());
            if (! exe.existsAsFile())
                for (auto& c : macos.findChildFiles (juce::File::findFiles, false)) { exe = c; break; }
            f = exe;
        }
        juce::FileInputStream in (f);
        if (! in.openedOk()) return a;
        auto magic = (uint32_t) in.readIntBigEndian();
        auto note = [&a] (uint32_t cpu) { if (cpu == 0x0100000Cu) a.arm64 = true; if (cpu == 0x01000007u) a.x86_64 = true; };
        if (magic == 0xCAFEBABEu || magic == 0xCAFEBABFu)          // universal
        {
            auto n = (uint32_t) in.readIntBigEndian();
            for (uint32_t i = 0; i < std::min (n, 16u); ++i)
            {
                note ((uint32_t) in.readIntBigEndian());
                in.skipNextBytes (magic == 0xCAFEBABFu ? 28 : 16);
            }
            a.readable = true;
        }
        else if (magic == 0xCFFAEDFEu || magic == 0xCEFAEDFEu)      // thin, little-endian
        {
            note ((uint32_t) in.readInt());
            a.readable = true;
        }
        return a;
    }

    // a plugin bundle that has only Intel code: this Apple Silicon build can't load it in-process
    inline bool needsBridge (const juce::File& bundle)
    {
       #if JUCE_MAC && JUCE_ARM
        auto a = archsOf (bundle);
        return a.x86_64 && ! a.arm64;
       #else
        juce::ignoreUnused (bundle);
        return false;
       #endif
    }

    inline juce::String archText (const juce::File& bundle)
    {
        auto a = archsOf (bundle);
        if (! a.readable) return "unknown";
        juce::StringArray s;
        if (a.arm64) s.add ("arm64");
        if (a.x86_64) s.add ("x86_64");
        return s.isEmpty() ? juce::String ("other") : s.joinIntoString ("+");
    }
}
