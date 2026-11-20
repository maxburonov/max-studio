#include "maxengine/Player.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <vector>

namespace maxengine
{
    namespace
    {
        struct PClip
        {
            const Audio* src = nullptr;
            long long start = 0, end = 0, offset = 0, fadeIn = 0, fadeOut = 0;
            float gain = 1;
            Fade fadeInType = Fade::linear, fadeOutType = Fade::linear;
        };
        struct PTrack
        {
            std::vector<PClip> clips;
            float l = 1, r = 1;
            std::vector<float> bl, br;      // this block's output
            bool sounded = false;           // this block has something
        };
    }

    struct Player::Impl
    {
        std::map<std::string, Audio> files;
        std::vector<PTrack> tracks;         // only the tracks that can sound
        float ml = 1, mr = 1;

        // the block being worked on
        long long b0 = 0; int n = 0;
        std::atomic<int> next { 0 }, done { 0 };
        std::vector<std::thread> workers;
        std::counting_semaphore<> wake { 0 };
        std::atomic<bool> quit { false };

        void runTrack (PTrack& t) const
        {
            t.sounded = false;
            for (auto& c : t.clips)
            {
                const long long a = std::max (b0, c.start), e = std::min (b0 + n, c.end);
                if (e <= a) continue;
                if (! t.sounded) { std::fill (t.bl.begin(), t.bl.begin() + n, 0.0f); std::fill (t.br.begin(), t.br.begin() + n, 0.0f); t.sounded = true; }
                const auto& L = c.src->ch[0];
                const auto& R = c.src->ch[c.src->channels() > 1 ? 1 : 0];
                const long long have = (long long) c.src->frames();
                for (long long i = a; i < e; ++i)
                {
                    const long long s = c.offset + (i - c.start);
                    if (s < 0 || s >= have) continue;
                    float g = c.gain;
                    if (c.fadeIn > 0 && i - c.start < c.fadeIn) g *= fadeGain (c.fadeInType, (float) ((double) (i - c.start) / (double) c.fadeIn));
                    if (c.fadeOut > 0 && c.end - i <= c.fadeOut) g *= fadeGain (c.fadeOutType, (float) ((double) (c.end - i) / (double) c.fadeOut));
                    t.bl[(size_t) (i - b0)] += L[(size_t) s] * g;
                    t.br[(size_t) (i - b0)] += R[(size_t) s] * g;
                }
            }
            if (t.sounded) for (int i = 0; i < n; ++i) { t.bl[(size_t) i] *= t.l; t.br[(size_t) i] *= t.r; }
        }
        // takes tasks until none is left
        void drain()
        {
            const int count = (int) tracks.size();
            for (;;)
            {
                const int i = next.fetch_add (1, std::memory_order_acq_rel);
                if (i >= count) return;
                runTrack (tracks[(size_t) i]);
                done.fetch_add (1, std::memory_order_acq_rel);
            }
        }
        void workerLoop()
        {
            for (;;)
            {
                wake.acquire();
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
        bool anySolo = false;
        for (auto& t : p.tracks) anySolo = anySolo || t.solo;
        for (auto& t : p.tracks)
        {
            if (t.mute || (anySolo && ! t.solo)) continue;
            PTrack pt;
            panGains (t.volumeDb, t.pan, p.panLaw, pt.l, pt.r);
            for (auto& c : t.clips)
            {
                if (c.mute || c.length <= 0) continue;
                PClip pc;
                pc.src = &d->files.at (c.source);
                pc.start = std::llround (c.start * sr); pc.end = std::llround ((c.start + c.length) * sr);
                pc.offset = std::llround (c.offset * sr);
                pc.gain = (float) std::pow (10.0, c.gainDb / 20.0);
                pc.fadeIn = std::llround (c.fadeIn * sr); pc.fadeOut = std::llround (c.fadeOut * sr);
                pc.fadeInType = c.fadeInType; pc.fadeOutType = c.fadeOutType;
                pt.clips.push_back (pc);
            }
            if (pt.clips.empty()) continue;
            pt.bl.assign ((size_t) std::max (1, maxBlock), 0.0f); pt.br = pt.bl;
            d->tracks.push_back (std::move (pt));
        }
        panGains (p.masterVolumeDb, 0.0, PanLaw::linear, d->ml, d->mr);
        for (int i = 0; i < threads; ++i) d->workers.emplace_back ([impl = d.get()] { impl->workerLoop(); });
    }

    Player::~Player()
    {
        d->quit.store (true, std::memory_order_release);
        d->wake.release ((std::ptrdiff_t) d->workers.size());
        for (auto& w : d->workers) w.join();
    }

    void Player::process (float* left, float* right, int n)
    {
        auto& s = *d;
        s.b0 = pos; s.n = n;
        const int count = (int) s.tracks.size();
        s.done.store (0, std::memory_order_release);
        s.next.store (0, std::memory_order_release);
        // (a worker still finishing the block before sees next >= count and takes nothing: b0 / n are only read
        // after a task was taken, and tasks are only there once `next` is back at 0 - stored last)
        const int helpers = std::min ((int) s.workers.size(), std::max (0, count - 1));
        if (helpers > 0) s.wake.release (helpers);
        s.drain();
        while (s.done.load (std::memory_order_acquire) < count) std::this_thread::yield();

        std::fill (left, left + n, 0.0f); std::fill (right, right + n, 0.0f);
        for (auto& t : s.tracks)            // in track order: the same sum whatever the threads did
            if (t.sounded) for (int i = 0; i < n; ++i) { left[i] += t.bl[(size_t) i]; right[i] += t.br[(size_t) i]; }
        if (s.ml != 1.0f || s.mr != 1.0f) for (int i = 0; i < n; ++i) { left[i] *= s.ml; right[i] *= s.mr; }
        pos += n;
    }
}
