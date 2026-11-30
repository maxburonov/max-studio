#include "maxengine/Player.h"
#include "maxengine/Resample.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace maxengine
{
    namespace
    {
        constexpr long long controlStep = 32;      // frames between two automation values (0.67 ms at 48 kHz)

        // Where a clip's times fall between frames (measured against the reference, cases 08 - 11): the clip plays the
        // frames [round (start), round (end)); frame i reads the source frame nearest its own time in the clip,
        // round (i - start + offset) with start and offset NOT rounded first (kept as i + floor (offset - start + 0.5),
        // the same for every frame) - no interpolation, the audio is never resampled by a fraction of a frame. The fades count from the rounded edges. (The reference bends a fade's
        // first block by the start's fraction - a slope 0.4 % off in case 08, and different at another block size;
        // ours does not depend on the block size, so such fades sit ~90 dB under instead of at the rounding floor.)
        struct PClip
        {
            StreamSource* src = nullptr;
            StreamSource::Cursor* cursor = nullptr;
            double fadeInS = 0, fadeOutS = 0;         // in frames, not rounded
            long long srcShift = 0;                   // the source frame of timeline frame 0: floor (offset - start + 0.5), in frames
            long long start = 0, end = 0;             // the frames it plays
            float gain = 1;
            float balL = 1, balR = 1;                 // the clip's pan on a stereo source (1 - pan, 1 + pan)
            long long loopFrom = 0, loopLen = 0;      // a looped clip: the source frames [loopFrom, loopFrom + loopLen) repeat (loopLen 0: not looped)
            StreamSource::Cursor* home = nullptr;     // a looped clip: keeps the loop's start loaded
            // the source frame the clip plays at timeline frame i (before the loop: i + srcShift)
            long long sourceAt (long long i) const
            {
                const long long q = i + srcShift;
                if (loopLen <= 0) return q;
                long long m = (q - 0) % loopLen; if (m < 0) m += loopLen;
                return loopFrom + m;
            }
            Fade fadeInType = Fade::linear, fadeOutType = Fade::linear;
        };

        // a fixed delay for one stereo signal (delay compensation): in goes a block (or silence), out comes the block
        // from `frames` earlier. It knows when it holds only silence, so quiet paths cost nothing.
        struct DelayLine
        {
            int frames = 0;
            std::vector<float> bl, br; size_t at = 0;
            long long quietFor = 1LL << 40;          // frames of silence pushed since the last sound
            void setFrames (int f) { frames = f; bl.assign ((size_t) std::max (1, f), 0.0f); br = bl; at = 0; quietFor = 1LL << 40; }
            // adds the delayed signal x gain into outL / outR; inL == nullptr: silence comes in. True when it added sound.
            bool run (const float* inL, const float* inR, float gain, float* outL, float* outR, int n)
            {
                if (inL == nullptr && quietFor >= frames) return false;
                for (int i = 0; i < n; ++i)
                {
                    outL[i] += bl[at] * gain; outR[i] += br[at] * gain;
                    bl[at] = inL != nullptr ? inL[i] : 0.0f; br[at] = inL != nullptr ? inR[i] : 0.0f;
                    if (++at == bl.size()) at = 0;
                }
                quietFor = inL != nullptr ? 0 : quietFor + n;
                return true;
            }
        };

        // what comes into a node from another: its output (tap -1: a folder's child) or the signal at one of its
        // sends (tap = the send's number), times a gain, delayed so that every input of the node is equally late
        struct Feed { int from = 0; int tap = -1; float gain = 1; int latency = 0; DelayLine line; };
        // the signal where a send takes it, kept for the bus that reads it
        struct Tap { std::vector<float> l, r; bool used = false, sounded = false; int latency = 0; };
        // one step of a node's chain; `latency`: how late the signal is where the step starts
        struct Step { Track::Step::Kind kind = Track::Step::fader; int index = 0; int latency = 0; };
        // an insert's key (side-chain): another node's output, delayed until it is as late as the insert's own input
        struct KeyIn { int from = 0; DelayLine line; std::vector<float> l, r; };

        // A node: one track (or folder, or bus track). In: its clips + its feeds (a folder's children, a bus's sends),
        // summed in a fixed order. Then its chain: inserts, sends (taps) and the fader in the track's own order.
        // a MIDI message on the timeline (frames of the project)
        struct MidiAt { long long frame = 0; unsigned char status = 0, data1 = 0, data2 = 0; int order = 0; };

        struct PNode
        {
            std::vector<PClip> clips;
            std::vector<MidiAt> midi;           // the track's MIDI clips as messages, by frame (note-off before note-on at one frame)
            std::vector<MidiEvent> blockMidi;   // the messages of one block for one insert (capacity = all of them: no allocation)
            std::vector<Feed> feeds;        // in track order
            std::vector<std::unique_ptr<Processor>> inserts;
            std::vector<std::unique_ptr<KeyIn>> keys;       // one per insert, null where it has no side-chain
            std::vector<Step> steps;
            std::vector<Tap> taps;          // one per send of the track
            int faderLatency = 0;
            // delay compensation: how late this node's signal is where its inputs meet (the latest input sets it; the
            // clips are simply read that much later, the feeds go through delay lines), and after its inserts
            int inLatency = 0, outLatency = 0;
            DelayLine masterLine;           // to the master: until all its inputs are equally late
            float l = 1, r = 1;
            // automation: the gains are worked out every `controlStep` frames of the TIMELINE (frame 0, 32, 64 ... - so
            // the block size changes nothing) and run in straight lines between
            bool automated = false;
            std::vector<AutoPoint> volAuto, panAuto;
            double staticDb = 0, staticPan = 0, sampleRate = 48000;
            PanLaw law = PanLaw::linear; bool stereoSource = false;
            void gainsAt (long long frame, float& gl, float& gr) const
            {
                const double time = (double) frame / sampleRate;
                trackGains (volAuto.empty() ? staticDb : automationValue (volAuto, time, true),
                            panAuto.empty() ? staticPan : automationValue (panAuto, time, false), law, stereoSource, gl, gr);
            }
            bool toMaster = false;          // audible and not inside a folder: the master adds it
            bool silent = false;            // muted (or not soloed): nothing leaves it - its output and all its sends are silence (case 19)
            std::vector<float> ol, orr;              // this block: the signal as it goes down the chain, at the end the output
            std::vector<float> sl, sr;               // a clip's source frames for this block
            bool sounded = false;           // this block's output has something
            bool made = false;              // ... or would have, were the node heard: what a key (side-chain) listens to
        };
    }

    struct Player::Impl
    {
        std::map<std::string, std::unique_ptr<StreamSource>> files;
        bool realTime = false;
        int aheadChunks = 4; long long aheadFrames = 0;
        static constexpr long long farAway = -(1LL << 50);
        std::atomic<bool> playing { true };
        std::atomic<long long> epoch { 0 };       // grows with every block (the sources free memory by it)
        // the loader (real time only): reads the files' pieces ahead of the cursors
        std::thread loader;
        std::mutex loadMutex; std::condition_variable loadCv;
        void loaderLoop()
        {
            for (;;)
            {
                { std::unique_lock<std::mutex> lock (loadMutex); loadCv.wait_for (lock, std::chrono::milliseconds (5)); }
                if (quit.load (std::memory_order_acquire)) return;
                serviceAll();
            }
        }
        // one piece per source per round, until nothing is missing (so no source waits behind another's long list)
        void serviceAll()
        {
            for (bool again = true; again && ! quit.load (std::memory_order_acquire);)
            {
                again = false;
                for (auto& [k, src] : files) { (void) k; again = src->service (aheadChunks, epoch.load (std::memory_order_acquire)) || again; }
            }
        }
        // the cursors as they stand at output frame `frame` (playing clips at their place, coming ones at their start)
        void aimCursors (long long frame)
        {
            for (auto& t : nodes)
                for (auto& c : t.clips)
                {
                    const long long c0 = frame - t.inLatency;
                    const bool live = c0 < c.end && (c0 >= c.start || c.start - c0 < aheadFrames);
                    c.cursor->pos.store (! live ? farAway : c.sourceAt (std::max (c0, c.start)), std::memory_order_release);
                    if (c.home != nullptr) c.home->pos.store (live ? c.loopFrom : farAway, std::memory_order_release);
                }
        }
        std::vector<PNode> nodes;           // in the order they run: every node after the ones that feed it
        std::vector<int> levelEnd;          // nodes [levelEnd[k - 1], levelEnd[k]) do not feed each other: one parallel step
        std::vector<int> masterOrder;       // the nodes the master adds, in track order
        float ml = 1, mr = 1;
        std::vector<std::unique_ptr<Processor>> masterInserts;      // on the tracks' sum, before the master volume
        std::vector<int> masterInsertLatency;                       // how late the sum is where each starts
        double sampleRate = 48000;
        int latency = 0;                    // the master's: every node reaching it is made this late

        // the block being worked on
        long long b0 = 0; int n = 0;
        std::atomic<int> next { 0 }, limit { 0 }, done { 0 };
        std::vector<std::thread> workers;
        // Waking the workers: a condition variable notified WITHOUT its mutex (the audio thread never takes a lock), so
        // a worker just about to sleep can miss a notify - it then wakes by itself within 2 ms; meanwhile the audio
        // thread simply does those tasks itself. (std::counting_semaphore was used first. On 2026-11-21 one run of the
        // tests - of about 110 - hung for 10 minutes; not caught again, so the cause is not proven. The suspect: a
        // worker that never woke for the destructor's join. With this form 150 runs of the whole suite passed, and a
        // missed wake cannot hang anything by design: quit is set under the mutex, and every sleep ends in 2 ms.)
        std::mutex sleepMutex;
        std::condition_variable sleepCv;
        std::atomic<bool> quit { false };
        void wakeWorkers (int count) { if (count == 1) sleepCv.notify_one(); else if (count > 1) sleepCv.notify_all(); }

        void runNode (PNode& t)
        {
            // the input: clips, then feeds, into the output buffer
            bool any = false;
            auto begin = [&] { if (! any) { std::fill (t.ol.begin(), t.ol.begin() + n, 0.0f); std::fill (t.orr.begin(), t.orr.begin() + n, 0.0f); any = true; } };
            const long long c0 = b0 - t.inLatency;          // the timeline frame the clips play at this block's start
            for (auto& c : t.clips)
            {
                const long long a = std::max (c0, c.start), e = std::min (c0 + n, c.end);
                if (e <= a)
                {
                    // not playing now: about to (its first piece is asked for ahead of time), or over (its pieces can go)
                    const bool coming = c.start >= c0 + n && c.start - (c0 + n) < aheadFrames;
                    const long long want = coming ? c.sourceAt (c.start) : farAway;
                    if (c.cursor->pos.load (std::memory_order_relaxed) != want) c.cursor->pos.store (want, std::memory_order_release);
                    if (c.home != nullptr) { const long long h = coming ? c.loopFrom : farAway; if (c.home->pos.load (std::memory_order_relaxed) != h) c.home->pos.store (h, std::memory_order_release); }
                    continue;
                }
                begin();
                const int count = (int) (e - a);
                if (c.loopLen <= 0) c.src->read (*c.cursor, a + c.srcShift, count, t.sl.data(), t.sr.data(), ! realTime);
                else
                {
                    // a looped clip: read up to the loop's end, then again from its start
                    if (c.home != nullptr && c.home->pos.load (std::memory_order_relaxed) != c.loopFrom) c.home->pos.store (c.loopFrom, std::memory_order_release);
                    for (int done = 0; done < count;)
                    {
                        const long long at = c.sourceAt (a + done);
                        const int piece = (int) std::min<long long> (count - done, c.loopFrom + c.loopLen - at);
                        c.src->read (*c.cursor, at, piece, t.sl.data() + done, t.sr.data() + done, ! realTime);
                        done += piece;
                    }
                }
                float* ol = t.ol.data() + (a - c0); float* orr = t.orr.data() + (a - c0);
                const bool fades = (c.fadeInS > 0 && (double) (a - c.start) < c.fadeInS) || (c.fadeOutS > 0 && (double) (c.end - e + 1) <= c.fadeOutS);
                const float gl = c.gain * c.balL, gr = c.gain * c.balR;
                if (! fades) for (int k = 0; k < count; ++k) { ol[k] += t.sl[(size_t) k] * gl; orr[k] += t.sr[(size_t) k] * gr; }
                else
                    for (int k = 0; k < count; ++k)
                    {
                        const long long i = a + k, in = i - c.start;              // frames into the clip
                        float g = c.gain;
                        if (c.fadeInS > 0 && (double) in < c.fadeInS) g *= fadeGain (c.fadeInType, (float) ((double) in / c.fadeInS));
                        if (c.fadeOutS > 0 && (double) (c.end - i) <= c.fadeOutS) g *= fadeGain (c.fadeOutType, (float) ((double) (c.end - i) / c.fadeOutS));
                        ol[k] += t.sl[(size_t) k] * g * c.balL; orr[k] += t.sr[(size_t) k] * g * c.balR;
                    }
            }
            for (auto& f : t.feeds)
            {
                const auto& src = nodes[(size_t) f.from];
                const bool has = f.tap >= 0 ? src.taps[(size_t) f.tap].sounded : src.sounded;
                const float* sl = f.tap >= 0 ? src.taps[(size_t) f.tap].l.data() : src.ol.data(); const float* sr = f.tap >= 0 ? src.taps[(size_t) f.tap].r.data() : src.orr.data();
                if (f.line.frames > 0)
                {
                    if (! has && f.line.quietFor >= f.line.frames) continue;
                    begin();
                    f.line.run (has ? sl : nullptr, has ? sr : nullptr, f.gain, t.ol.data(), t.orr.data(), n);
                    continue;
                }
                if (! has) continue;
                begin();
                if (f.gain == 1.0f) for (int i = 0; i < n; ++i) { t.ol[(size_t) i] += sl[i]; t.orr[(size_t) i] += sr[i]; }
                else                for (int i = 0; i < n; ++i) { t.ol[(size_t) i] += sl[i] * f.gain; t.orr[(size_t) i] += sr[i] * f.gain; }
            }
            // the chain. Inserts always run (a reverb's tail, a delay's echoes go on after the input stops).
            for (auto& st : t.steps)
            {
                if (st.kind == Track::Step::insert)
                {
                    begin();
                    ProcessContext pc; pc.timelineFrame = b0 - st.latency; pc.sampleRate = t.sampleRate; pc.rendering = ! realTime; pc.playing = playing.load (std::memory_order_relaxed);
                    KeyIn* key = t.keys[(size_t) st.index].get();
                    if (t.inserts[(size_t) st.index]->acceptsMidi())
                    {
                        // an instrument: the MIDI of the timeline frames this block covers AS IT HEARS THEM (its own latency taken off)
                        t.blockMidi.clear();
                        const long long m0 = pc.timelineFrame, m1 = m0 + n;
                        auto it = std::lower_bound (t.midi.begin(), t.midi.end(), m0, [] (const MidiAt& a, long long f) { return a.frame < f; });
                        for (; it != t.midi.end() && it->frame < m1; ++it) t.blockMidi.push_back ({ (int) (it->frame - m0), it->status, it->data1, it->data2 });
                        t.inserts[(size_t) st.index]->processMidi (t.ol.data(), t.orr.data(), n, t.blockMidi.data(), (int) t.blockMidi.size(), pc);
                        continue;
                    }
                    if (key == nullptr) { t.inserts[(size_t) st.index]->process (t.ol.data(), t.orr.data(), n, pc); continue; }
                    const auto& src = nodes[(size_t) key->from];
                    const float* kl = nullptr; const float* kr = nullptr;
                    if (key->line.frames > 0)
                    {
                        if (src.made || key->line.quietFor < key->line.frames)
                        {
                            std::fill (key->l.begin(), key->l.begin() + n, 0.0f); std::fill (key->r.begin(), key->r.begin() + n, 0.0f);
                            key->line.run (src.made ? src.ol.data() : nullptr, src.made ? src.orr.data() : nullptr, 1.0f, key->l.data(), key->r.data(), n);
                            kl = key->l.data(); kr = key->r.data();
                        }
                    }
                    else if (src.made) { kl = src.ol.data(); kr = src.orr.data(); }
                    t.inserts[(size_t) st.index]->processKeyed (t.ol.data(), t.orr.data(), kl, kr, n, pc);
                }
                else if (st.kind == Track::Step::send)
                {
                    auto& tap = t.taps[(size_t) st.index];
                    if (! tap.used) continue;
                    tap.sounded = any && ! t.silent;
                    if (tap.sounded) { std::copy (t.ol.begin(), t.ol.begin() + n, tap.l.begin()); std::copy (t.orr.begin(), t.orr.begin() + n, tap.r.begin()); }
                }
                else if (any && ! t.automated) for (int i = 0; i < n; ++i) { t.ol[(size_t) i] *= t.l; t.orr[(size_t) i] *= t.r; }
                else if (any)
                {
                    // (the signal at the fader is faderLatency late: the curve is read that much earlier)
                    const long long shift = t.faderLatency;
                    long long f = b0 - shift;
                    const long long end = f + n;
                    while (f < end)
                    {
                        const long long seg = f - (((f % controlStep) + controlStep) % controlStep), segEnd = std::min (seg + controlStep, end);
                        float l0, r0, l1, r1;
                        t.gainsAt (seg, l0, r0); t.gainsAt (seg + controlStep, l1, r1);
                        const float dl = (l1 - l0) / (float) controlStep, dr = (r1 - r0) / (float) controlStep;
                        for (; f < segEnd; ++f)
                        {
                            const float x = (float) (f - seg);
                            t.ol[(size_t) (f + shift - b0)] *= l0 + dl * x; t.orr[(size_t) (f + shift - b0)] *= r0 + dr * x;
                        }
                    }
                }
            }
            t.sounded = any && ! t.silent;
            t.made = any;
        }
        // takes tasks while there are some under the limit (a task is taken by one thread only: compare-and-swap)
        void drain()
        {
            for (;;)
            {
                int i = next.load (std::memory_order_acquire);
                if (i >= limit.load (std::memory_order_acquire)) return;
                if (! next.compare_exchange_weak (i, i + 1, std::memory_order_acq_rel)) continue;
                runNode (nodes[(size_t) i]);
                done.fetch_add (1, std::memory_order_acq_rel);
            }
        }
        void workerLoop()
        {
            for (;;)
            {
                {
                    std::unique_lock<std::mutex> lock (sleepMutex);
                    sleepCv.wait_for (lock, std::chrono::milliseconds (2), [this]
                    {
                        return quit.load (std::memory_order_acquire) || next.load (std::memory_order_acquire) < limit.load (std::memory_order_acquire);
                    });
                }
                if (quit.load (std::memory_order_acquire)) return;
                drain();
            }
        }
    };

    Player::Player (const Project& p, const Options& opt) : d (std::make_unique<Impl>())
    {
        const double sr = p.sampleRate;
        const int maxBlock = opt.maxBlockSize, threads = opt.threads;
        const auto& factory = opt.processors;
        d->realTime = opt.realTime; d->aheadChunks = std::max (1, opt.aheadChunks);
        d->aheadFrames = (long long) std::max (64, opt.chunkFrames);
        for (auto& [key, file] : p.sources)
        {
            (void) file;
            const auto path = p.sourcePath (key);
            std::unique_ptr<FileReader> reader = opt.readers ? opt.readers (path) : nullptr;
            if (reader == nullptr) reader = openWavReader (path);
            reader = resampled (std::move (reader), sr);       // a file at another rate: converted where it is read
            d->files[key] = std::make_unique<StreamSource> (std::move (reader), opt.chunkFrames);
        }
        // a reversed clip reads a reversed copy of its file (made when the file is read, not copied: it is the same reader backwards)
        for (auto& t : p.tracks)
            for (auto& c : t.clips)
            {
                const auto key = c.source + "\x01rev";
                if (! c.reversed || d->files.count (key)) continue;
                const auto path = p.sourcePath (c.source);
                std::unique_ptr<FileReader> reader = opt.readers ? opt.readers (path) : nullptr;
                if (reader == nullptr) reader = openWavReader (path);
                reader = resampled (std::move (reader), sr);
                d->files[key] = std::make_unique<StreamSource> (reversedReader (std::move (reader)), opt.chunkFrames);
            }
        const int count = (int) p.tracks.size();
        auto parentOf = [&] (int i) { return p.tracks[(size_t) i].parent; };

        // heard or not (the rules the app has today): a track is muted by itself or any folder above it; when
        // anything is soloed, a track plays only if it is soloed, or a folder above it is, or (a folder) anything
        // inside it is. A track that is not heard sends nothing either, before or after the fader (case 19).
        bool anySolo = false;
        for (auto& t : p.tracks) anySolo = anySolo || t.solo;
        std::vector<char> heard ((size_t) count, 1);
        for (int i = 0; i < count; ++i)
        {
            bool muted = false, solo = p.tracks[(size_t) i].solo;
            for (int a = i; a >= 0; a = parentOf (a)) muted = muted || p.tracks[(size_t) a].mute;
            for (int a = parentOf (i); a >= 0; a = parentOf (a)) solo = solo || p.tracks[(size_t) a].solo;
            if (p.tracks[(size_t) i].folder)
                for (int k = 0; k < count && ! solo; ++k)
                    for (int a = parentOf (k); a >= 0; a = parentOf (a)) if (a == i && p.tracks[(size_t) k].solo) solo = true;
            heard[(size_t) i] = ! muted && (! anySolo || solo);
        }

        // the feeds: a folder's children (after their faders), a bus track's sends
        std::vector<std::vector<Feed>> feeds ((size_t) count);
        std::vector<std::vector<char>> tapped ((size_t) count);
        for (int i = 0; i < count; ++i) tapped[(size_t) i].assign (p.tracks[(size_t) i].sends.size(), 0);
        for (int i = 0; i < count; ++i)
        {
            auto& t = p.tracks[(size_t) i];
            if (t.parent >= 0) feeds[(size_t) t.parent].push_back ({ i, -1, 1.0f });
        }
        for (int r = 0; r < count; ++r)
        {
            const int bus = p.tracks[(size_t) r].returnBus;
            if (bus < 0) continue;
            for (int i = 0; i < count; ++i)
                for (int k = 0; k < (int) p.tracks[(size_t) i].sends.size(); ++k)
                {
                    auto& s = p.tracks[(size_t) i].sends[(size_t) k];
                    if (s.bus == bus && ! s.mute && i != r)
                    {
                        feeds[(size_t) r].push_back ({ i, k, (float) std::pow (10.0, s.gainDb / 20.0) });
                        tapped[(size_t) i][(size_t) k] = 1;
                    }
                }
        }
        // the keys (side-chains): the keyed track runs after the track it listens to, like after a feed
        std::vector<std::vector<int>> keyFrom ((size_t) count);
        for (int i = 0; i < count; ++i)
            for (auto& in : p.tracks[(size_t) i].inserts)
            {
                if (in.sidechain < 0) continue;
                if (in.sidechain >= count || in.sidechain == i) throw std::runtime_error ("track " + p.tracks[(size_t) i].name + ": its side-chain must be another track");
                keyFrom[(size_t) i].push_back (in.sidechain);
            }
        // the order: a node after everything that feeds it (a loop of sends cannot be played: refused)
        std::vector<int> level ((size_t) count, -1);
        for (int pass = 0, left = count; left > 0; ++pass)
        {
            if (pass > count) throw std::runtime_error ("the sends or side-chains make a loop (a bus sent back into itself, two tracks keyed by each other)");
            for (int i = 0; i < count; ++i)
            {
                if (level[(size_t) i] >= 0) continue;
                int lv = 0; bool ready = true;
                for (auto& f : feeds[(size_t) i]) { if (level[(size_t) f.from] < 0 || level[(size_t) f.from] > pass - 1) ready = false; else lv = std::max (lv, level[(size_t) f.from] + 1); }
                for (int from : keyFrom[(size_t) i]) { if (level[(size_t) from] < 0 || level[(size_t) from] > pass - 1) ready = false; else lv = std::max (lv, level[(size_t) from] + 1); }
                if (ready && lv <= pass) { level[(size_t) i] = lv; --left; }
            }
        }
        std::vector<int> order ((size_t) count), place ((size_t) count);
        for (int i = 0; i < count; ++i) order[(size_t) i] = i;
        std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return level[(size_t) a] < level[(size_t) b]; });
        for (int k = 0; k < count; ++k) place[(size_t) order[(size_t) k]] = k;

        d->nodes.resize ((size_t) count);
        for (int k = 0; k < count; ++k)
        {
            const int i = order[(size_t) k];
            auto& t = p.tracks[(size_t) i];
            auto& node = d->nodes[(size_t) k];
            // the pan rule: a stereo source is balanced, a mono one takes the law. Stereo: a folder; a track with any
            // stereo clip (a muted one too). A track with no clips - a bus track - counts as mono, as in the app today.
            bool stereo = t.folder || ! t.midiClips.empty();       // (an instrument's sound is stereo)
            for (auto& c : t.clips) stereo = stereo || d->files.at (c.source)->channels() > 1;
            trackGains (t.volumeDb, t.pan, p.panLaw, stereo, node.l, node.r);
            node.automated = ! t.volumeAutomation.empty() || ! t.panAutomation.empty();
            node.volAuto = t.volumeAutomation; node.panAuto = t.panAutomation;
            node.staticDb = t.volumeDb; node.staticPan = t.pan; node.sampleRate = sr; node.law = p.panLaw; node.stereoSource = stereo;
            for (auto& c : t.clips)
            {
                if (c.mute || c.length <= 0) continue;
                PClip pc;
                pc.src = d->files.at (c.reversed ? c.source + "\x01rev" : c.source).get();
                pc.cursor = pc.src->addCursor();
                pc.start = std::llround (c.start * sr); pc.end = std::llround ((c.start + c.length) * sr);
                pc.srcShift = (long long) std::floor (c.offset * sr - c.start * sr + 0.5);
                // reversed: the same frames backwards - frame i of the clip plays source frame (srcShift + end + start - 1 - i), which in
                // the reversed file (frame j = total - 1 - source frame) is i + (total - srcShift - start - end)
                if (c.reversed) pc.srcShift = pc.src->frames() - pc.srcShift - pc.start - pc.end;
                if (c.loopLength > 0 && ! c.reversed)
                {
                    pc.loopFrom = (long long) std::llround (c.loopStart * sr); pc.loopLen = std::max<long long> (1, (long long) std::llround (c.loopLength * sr));
                    pc.home = pc.src->addCursor();
                    // the clip plays source frame loopFrom + ((i + srcShift) mod loopLen): srcShift as it was is already (offset - start) in frames
                }
                // a stereo source is balanced by the clip's pan, a mono one ignores it
                if (pc.src->channels() > 1 && c.pan != 0)
                { const float pn = (float) std::max (-1.0, std::min (1.0, std::abs (c.pan) < 0.01 ? 0.0 : c.pan)); pc.balL = 1.0f - pn; pc.balR = 1.0f + pn; }
                pc.gain = (float) std::pow (10.0, c.gainDb / 20.0);
                pc.fadeInS = c.fadeIn * sr; pc.fadeOutS = c.fadeOut * sr;
                pc.fadeInType = c.fadeInType; pc.fadeOutType = c.fadeOutType;
                node.clips.push_back (pc);
            }
            // the MIDI clips as messages: a note plays from round (start) to round (end), cut at its clip's end, at least one frame
            for (auto& mc : t.midiClips)
            {
                if (mc.mute || mc.length <= 0) continue;
                const long long clipEnd = std::llround ((mc.start + mc.length) * sr);
                for (auto& m : mc.notes)
                {
                    if (m.velocity <= 0 || m.note < 0 || m.note > 127) continue;
                    const long long on = std::llround ((mc.start + m.start) * sr);
                    if (on >= clipEnd) continue;
                    const long long off = std::min (clipEnd, std::max (on + 1, std::llround ((mc.start + m.start + m.length) * sr)));
                    const unsigned char ch = (unsigned char) (m.channel & 15);
                    node.midi.push_back ({ off, (unsigned char) (0x80 | ch), (unsigned char) m.note, 0, 0 });
                    node.midi.push_back ({ on, (unsigned char) (0x90 | ch), (unsigned char) m.note, (unsigned char) std::min (127, m.velocity), 1 });
                }
            }
            std::stable_sort (node.midi.begin(), node.midi.end(), [] (const MidiAt& a, const MidiAt& b) { return a.frame != b.frame ? a.frame < b.frame : a.order < b.order; });
            node.blockMidi.reserve (node.midi.size() + 1);
            for (auto& in : t.inserts)
            {
                std::unique_ptr<Processor> proc = factory ? factory (in) : nullptr;
                if (proc == nullptr) proc = makeBuiltIn (in);
                if (proc == nullptr) throw std::runtime_error ("track " + t.name + ": no processor of the type " + in.type);
                proc->prepare (sr, std::max (1, maxBlock));
                node.inserts.push_back (std::move (proc));
            }
            // how late: the latest input sets the node's own time; the others wait in delay lines
            for (auto f : feeds[(size_t) i])
            {
                const auto& src = d->nodes[(size_t) place[(size_t) f.from]];       // (built already: it runs before this one)
                f.from = place[(size_t) f.from];
                f.latency = f.tap >= 0 ? src.taps[(size_t) f.tap].latency : src.outLatency;
                node.inLatency = std::max (node.inLatency, f.latency);
                node.feeds.push_back (std::move (f));
            }
            // a key later than the insert's own input would have the key behind the signal: the whole node then
            // starts that much later (its clips are read later, its feeds wait longer)
            {
                int before = 0;         // the inserts' own latency up to each insert of the chain
                for (auto& st : t.resolvedChain())
                {
                    if (st.kind != Track::Step::insert) continue;
                    const int from = t.inserts[(size_t) st.index].sidechain;
                    if (from >= 0) node.inLatency = std::max (node.inLatency, d->nodes[(size_t) place[(size_t) from]].outLatency - before);
                    before += std::max (0, node.inserts[(size_t) st.index]->latencyFrames());
                }
            }
            for (auto& f : node.feeds) f.line.setFrames (node.inLatency - f.latency);
            node.ol.assign ((size_t) std::max (1, maxBlock), 0.0f); node.orr = node.ol;
            node.taps.resize (t.sends.size());
            node.keys.resize (node.inserts.size());
            int late = node.inLatency;
            for (auto& st : t.resolvedChain())
            {
                node.steps.push_back ({ st.kind, st.index, late });
                if (st.kind == Track::Step::insert && t.inserts[(size_t) st.index].sidechain >= 0)
                {
                    auto key = std::make_unique<KeyIn>();
                    key->from = place[(size_t) t.inserts[(size_t) st.index].sidechain];
                    key->line.setFrames (late - d->nodes[(size_t) key->from].outLatency);
                    key->l = node.ol; key->r = node.ol;
                    node.keys[(size_t) st.index] = std::move (key);
                }
                if (st.kind == Track::Step::insert) late += std::max (0, node.inserts[(size_t) st.index]->latencyFrames());
                else if (st.kind == Track::Step::fader) node.faderLatency = late;
                else
                {
                    auto& tap = node.taps[(size_t) st.index];
                    tap.latency = late; tap.used = tapped[(size_t) i][(size_t) st.index] != 0;
                    if (tap.used) { tap.l = node.ol; tap.r = node.ol; }
                }
            }
            node.outLatency = late;
            node.silent = ! heard[(size_t) i];
            node.toMaster = t.parent < 0;
            if (! node.clips.empty()) { node.sl = node.ol; node.sr = node.ol; }
            if (k + 1 == count || level[(size_t) order[(size_t) k + 1]] != level[(size_t) i]) d->levelEnd.push_back (k + 1);
        }
        for (int i = 0; i < count; ++i) if (d->nodes[(size_t) place[(size_t) i]].toMaster) d->masterOrder.push_back (place[(size_t) i]);
        for (int k : d->masterOrder) d->latency = std::max (d->latency, d->nodes[(size_t) k].outLatency);
        for (int k : d->masterOrder) d->nodes[(size_t) k].masterLine.setFrames (d->latency - d->nodes[(size_t) k].outLatency);
        d->sampleRate = sr;
        for (auto& in : p.masterInserts)
        {
            std::unique_ptr<Processor> proc = factory ? factory (in) : nullptr;
            if (proc == nullptr) proc = makeBuiltIn (in);
            if (in.sidechain >= 0) throw std::runtime_error ("the master: an insert there cannot have a side-chain yet");
            if (proc == nullptr) throw std::runtime_error ("the master: no processor of the type " + in.type);
            proc->prepare (sr, std::max (1, maxBlock));
            d->masterInsertLatency.push_back (d->latency);
            d->latency += std::max (0, proc->latencyFrames());
            d->masterInserts.push_back (std::move (proc));
        }
        trackGains (p.masterVolumeDb, 0.0, PanLaw::linear, true, d->ml, d->mr);
        for (int i = 0; i < threads; ++i) d->workers.emplace_back ([impl = d.get()] { impl->workerLoop(); });
        if (d->realTime)
        {
            d->aimCursors (0);
            for (auto& [k, src] : d->files) { (void) k; src->preload (d->aheadChunks, 0); }
            d->loader = std::thread ([impl = d.get()] { impl->loaderLoop(); });
        }
    }

    void Player::setPosition (long long frame)
    {
        pos = frame;
        for (auto& t : d->nodes) for (auto& in : t.inserts) if (in->acceptsMidi()) in->reset();       // (what was held is let go)
        if (! d->realTime) return;
        d->aimCursors (frame);
        d->serviceAll();
    }

    void Player::setPlaying (bool on) { d->playing.store (on, std::memory_order_relaxed); }

    long long Player::underruns() const { long long n = 0; for (auto& [k, src] : d->files) { (void) k; n += src->misses(); } return n; }

    Player::~Player()
    {
        { std::lock_guard<std::mutex> lock (d->sleepMutex); d->quit.store (true, std::memory_order_release); }
        d->sleepCv.notify_all();
        for (auto& w : d->workers) w.join();
        { std::lock_guard<std::mutex> lock (d->loadMutex); }
        d->loadCv.notify_all();
        if (d->loader.joinable()) d->loader.join();
    }

    int Player::latency() const { return d->latency; }

    void Player::process (float* left, float* right, int n)
    {
        auto& s = *d;
        // nothing can be taken while the block is set up: the limit first, then the counters
        s.limit.store (0, std::memory_order_release);
        s.next.store (0, std::memory_order_release);
        s.done.store (0, std::memory_order_release);
        s.b0 = pos; s.n = n;
        s.epoch.fetch_add (1, std::memory_order_acq_rel);
        int begin = 0;
        for (int end : s.levelEnd)
        {
            s.limit.store (end, std::memory_order_release);
            const int helpers = std::min ((int) s.workers.size(), std::max (0, end - begin - 1));
            s.wakeWorkers (helpers);
            s.drain();
            while (s.done.load (std::memory_order_acquire) < end) std::this_thread::yield();
            begin = end;
        }
        std::fill (left, left + n, 0.0f); std::fill (right, right + n, 0.0f);
        for (int k : s.masterOrder)         // in track order: the same sum whatever the threads did
        {
            auto& t = s.nodes[(size_t) k];
            if (t.masterLine.frames > 0) t.masterLine.run (t.sounded ? t.ol.data() : nullptr, t.sounded ? t.orr.data() : nullptr, 1.0f, left, right, n);
            else if (t.sounded) for (int i = 0; i < n; ++i) { left[i] += t.ol[(size_t) i]; right[i] += t.orr[(size_t) i]; }
        }
        for (size_t k = 0; k < s.masterInserts.size(); ++k)
        {
            ProcessContext pc; pc.timelineFrame = pos - s.masterInsertLatency[k]; pc.sampleRate = s.sampleRate; pc.rendering = ! s.realTime; pc.playing = s.playing.load (std::memory_order_relaxed);
            s.masterInserts[k]->process (left, right, n, pc);
        }
        if (s.ml != 1.0f || s.mr != 1.0f) for (int i = 0; i < n; ++i) { left[i] *= s.ml; right[i] *= s.mr; }
        pos += n;
        // the files: in real time the loader is told there is work (no lock taken); a render looks after them here
        if (s.realTime) s.loadCv.notify_one();
        else for (auto& [k, src] : s.files) { (void) k; src->service (1, s.epoch.load (std::memory_order_acquire)); }
    }
}
