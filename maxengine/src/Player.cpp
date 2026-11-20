#include "maxengine/Player.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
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
        // round (i - start + offset) with start and offset NOT rounded first - no interpolation, the audio is never
        // resampled by a fraction of a frame. The fades count from the rounded edges. (The reference bends a fade's
        // first block by the start's fraction - a slope 0.4 % off in case 08, and different at another block size;
        // ours does not depend on the block size, so such fades sit ~90 dB under instead of at the rounding floor.)
        struct PClip
        {
            const Audio* src = nullptr;
            double fadeInS = 0, fadeOutS = 0;         // in frames, not rounded
            double srcAtZero = 0;                     // offset - start in frames: the source position of timeline frame 0
            long long start = 0, end = 0;             // the frames it plays
            float gain = 1;
            Fade fadeInType = Fade::linear, fadeOutType = Fade::linear;
        };

        // what comes into a node from another: its signal before the fader (pre) or after (post), times a gain
        struct Feed { int from = 0; bool pre = false; float gain = 1; };

        // A node: one track (or folder, or bus track). In: its clips + its feeds (a folder's children, a bus's sends),
        // summed in a fixed order. Then the fader and pan. `pre` is kept only when someone taps it.
        struct PNode
        {
            std::vector<PClip> clips;
            std::vector<Feed> feeds;        // in track order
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
            bool keepPre = false;
            std::vector<float> ol, orr, pl, pr;      // this block: the output, and the pre-fader signal
            bool sounded = false;           // this block's output has something
            bool preSounded = false;
        };
    }

    struct Player::Impl
    {
        std::map<std::string, Audio> files;
        std::vector<PNode> nodes;           // in the order they run: every node after the ones that feed it
        std::vector<int> levelEnd;          // nodes [levelEnd[k - 1], levelEnd[k]) do not feed each other: one parallel step
        std::vector<int> masterOrder;       // the nodes the master adds, in track order
        float ml = 1, mr = 1;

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

        void runNode (PNode& t) const
        {
            // the input: clips, then feeds, into the output buffer
            bool any = false;
            auto begin = [&] { if (! any) { std::fill (t.ol.begin(), t.ol.begin() + n, 0.0f); std::fill (t.orr.begin(), t.orr.begin() + n, 0.0f); any = true; } };
            for (auto& c : t.clips)
            {
                const long long a = std::max (b0, c.start), e = std::min (b0 + n, c.end);
                if (e <= a) continue;
                begin();
                const auto& L = c.src->ch[0];
                const auto& R = c.src->ch[c.src->channels() > 1 ? 1 : 0];
                const long long have = (long long) c.src->frames();
                for (long long i = a; i < e; ++i)
                {
                    const long long in = i - c.start;                             // frames into the clip
                    const long long s = std::llround ((double) i + c.srcAtZero);
                    if (s < 0 || s >= have) continue;
                    float g = c.gain;
                    if (c.fadeInS > 0 && (double) in < c.fadeInS) g *= fadeGain (c.fadeInType, (float) ((double) in / c.fadeInS));
                    if (c.fadeOutS > 0 && (double) (c.end - i) <= c.fadeOutS) g *= fadeGain (c.fadeOutType, (float) ((double) (c.end - i) / c.fadeOutS));
                    t.ol[(size_t) (i - b0)] += L[(size_t) s] * g;
                    t.orr[(size_t) (i - b0)] += R[(size_t) s] * g;
                }
            }
            for (auto& f : t.feeds)
            {
                const auto& src = nodes[(size_t) f.from];
                if (! (f.pre ? src.preSounded : src.sounded)) continue;
                begin();
                const float* sl = f.pre ? src.pl.data() : src.ol.data(); const float* sr = f.pre ? src.pr.data() : src.orr.data();
                if (f.gain == 1.0f) for (int i = 0; i < n; ++i) { t.ol[(size_t) i] += sl[i]; t.orr[(size_t) i] += sr[i]; }
                else                for (int i = 0; i < n; ++i) { t.ol[(size_t) i] += sl[i] * f.gain; t.orr[(size_t) i] += sr[i] * f.gain; }
            }
            t.preSounded = any && t.keepPre && ! t.silent;
            if (t.preSounded) { std::copy (t.ol.begin(), t.ol.begin() + n, t.pl.begin()); std::copy (t.orr.begin(), t.orr.begin() + n, t.pr.begin()); }
            t.sounded = any && ! t.silent;
            if (t.sounded && ! t.automated) for (int i = 0; i < n; ++i) { t.ol[(size_t) i] *= t.l; t.orr[(size_t) i] *= t.r; }
            else if (t.sounded)
            {
                long long f = b0;
                while (f < b0 + n)
                {
                    const long long seg = f - (f % controlStep), segEnd = std::min (seg + controlStep, b0 + n);
                    float l0, r0, l1, r1;
                    t.gainsAt (seg, l0, r0); t.gainsAt (seg + controlStep, l1, r1);
                    const float dl = (l1 - l0) / (float) controlStep, dr = (r1 - r0) / (float) controlStep;
                    for (; f < segEnd; ++f)
                    {
                        const float x = (float) (f - seg);
                        t.ol[(size_t) (f - b0)] *= l0 + dl * x; t.orr[(size_t) (f - b0)] *= r0 + dr * x;
                    }
                }
            }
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

    Player::Player (const Project& p, int maxBlock, int threads) : d (std::make_unique<Impl>())
    {
        const double sr = p.sampleRate;
        for (auto& [key, file] : p.sources)
        {
            (void) file;
            auto a = readWav (p.sourcePath (key));
            if (a.sampleRate != sr) throw std::runtime_error ("source " + key + " is at " + std::to_string ((int) a.sampleRate) + " Hz (for now sources play at the project's rate only)");
            if (a.channels() < 1) throw std::runtime_error ("source " + key + " has no channels");
            d->files[key] = std::move (a);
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
        std::vector<char> tapped ((size_t) count, 0);
        for (int i = 0; i < count; ++i)
        {
            auto& t = p.tracks[(size_t) i];
            if (t.parent >= 0) feeds[(size_t) t.parent].push_back ({ i, false, 1.0f });
        }
        for (int r = 0; r < count; ++r)
        {
            const int bus = p.tracks[(size_t) r].returnBus;
            if (bus < 0) continue;
            for (int i = 0; i < count; ++i)
                for (auto& s : p.tracks[(size_t) i].sends)
                    if (s.bus == bus && ! s.mute && i != r)
                    {
                        feeds[(size_t) r].push_back ({ i, s.pre, (float) std::pow (10.0, s.gainDb / 20.0) });
                        if (s.pre) tapped[(size_t) i] = 1;
                    }
        }
        // the order: a node after everything that feeds it (a loop of sends cannot be played: refused)
        std::vector<int> level ((size_t) count, -1);
        for (int pass = 0, left = count; left > 0; ++pass)
        {
            if (pass > count) throw std::runtime_error ("the sends make a loop (a bus sent back into itself)");
            for (int i = 0; i < count; ++i)
            {
                if (level[(size_t) i] >= 0) continue;
                int lv = 0; bool ready = true;
                for (auto& f : feeds[(size_t) i]) { if (level[(size_t) f.from] < 0 || level[(size_t) f.from] > pass - 1) ready = false; else lv = std::max (lv, level[(size_t) f.from] + 1); }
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
            bool stereo = t.folder;
            for (auto& c : t.clips) stereo = stereo || d->files.at (c.source).channels() > 1;
            trackGains (t.volumeDb, t.pan, p.panLaw, stereo, node.l, node.r);
            node.automated = ! t.volumeAutomation.empty() || ! t.panAutomation.empty();
            node.volAuto = t.volumeAutomation; node.panAuto = t.panAutomation;
            node.staticDb = t.volumeDb; node.staticPan = t.pan; node.sampleRate = sr; node.law = p.panLaw; node.stereoSource = stereo;
            for (auto& c : t.clips)
            {
                if (c.mute || c.length <= 0) continue;
                PClip pc;
                pc.src = &d->files.at (c.source);
                pc.start = std::llround (c.start * sr); pc.end = std::llround ((c.start + c.length) * sr);
                pc.srcAtZero = c.offset * sr - c.start * sr;
                pc.gain = (float) std::pow (10.0, c.gainDb / 20.0);
                pc.fadeInS = c.fadeIn * sr; pc.fadeOutS = c.fadeOut * sr;
                pc.fadeInType = c.fadeInType; pc.fadeOutType = c.fadeOutType;
                node.clips.push_back (pc);
            }
            for (auto f : feeds[(size_t) i]) { f.from = place[(size_t) f.from]; node.feeds.push_back (f); }
            node.silent = ! heard[(size_t) i];
            node.toMaster = t.parent < 0;
            node.keepPre = tapped[(size_t) i] != 0;
            node.ol.assign ((size_t) std::max (1, maxBlock), 0.0f); node.orr = node.ol;
            if (node.keepPre) { node.pl = node.ol; node.pr = node.ol; }
            if (k + 1 == count || level[(size_t) order[(size_t) k + 1]] != level[(size_t) i]) d->levelEnd.push_back (k + 1);
        }
        for (int i = 0; i < count; ++i) if (d->nodes[(size_t) place[(size_t) i]].toMaster) d->masterOrder.push_back (place[(size_t) i]);
        trackGains (p.masterVolumeDb, 0.0, PanLaw::linear, true, d->ml, d->mr);
        for (int i = 0; i < threads; ++i) d->workers.emplace_back ([impl = d.get()] { impl->workerLoop(); });
    }

    Player::~Player()
    {
        { std::lock_guard<std::mutex> lock (d->sleepMutex); d->quit.store (true, std::memory_order_release); }
        d->sleepCv.notify_all();
        for (auto& w : d->workers) w.join();
    }

    void Player::process (float* left, float* right, int n)
    {
        auto& s = *d;
        // nothing can be taken while the block is set up: the limit first, then the counters
        s.limit.store (0, std::memory_order_release);
        s.next.store (0, std::memory_order_release);
        s.done.store (0, std::memory_order_release);
        s.b0 = pos; s.n = n;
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
            const auto& t = s.nodes[(size_t) k];
            if (t.sounded) for (int i = 0; i < n; ++i) { left[i] += t.ol[(size_t) i]; right[i] += t.orr[(size_t) i]; }
        }
        if (s.ml != 1.0f || s.mr != 1.0f) for (int i = 0; i < n; ++i) { left[i] *= s.ml; right[i] *= s.mr; }
        pos += n;
    }
}
