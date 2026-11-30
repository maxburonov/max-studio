#include "maxengine/Source.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace maxengine
{
    namespace
    {
        // a WAV file read in pieces: PCM 16 / 24 / 32, 32-bit float
        struct WavReader : FileReader
        {
            FILE* f = nullptr;
            double rate = 0; int chans = 0, bits = 0, format = 0; long long total = 0, dataAt = 0;
            std::vector<unsigned char> raw;
            ~WavReader() override { if (f != nullptr) std::fclose (f); }
            double sampleRate() const override { return rate; }
            int channels() const override { return chans; }
            long long frames() const override { return total; }
            bool read (long long start, int n, float* const* dest) override
            {
                const size_t bytes = (size_t) bits / 8, frame = bytes * (size_t) chans;
                raw.resize ((size_t) n * frame);
                if (std::fseek (f, (long) (dataAt + start * (long long) frame), SEEK_SET) != 0) return false;
                if (std::fread (raw.data(), frame, (size_t) n, f) != (size_t) n) return false;
                for (int i = 0; i < n; ++i)
                    for (int c = 0; c < chans; ++c)
                    {
                        const unsigned char* p = raw.data() + ((size_t) i * (size_t) chans + (size_t) c) * bytes;
                        float v = 0;
                        if (format == 3) std::memcpy (&v, p, 4);
                        else if (bits == 16) { int16_t x; std::memcpy (&x, p, 2); v = (float) x / 32768.0f; }
                        else if (bits == 24) v = (float) ((int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8) / 8388608.0f;
                        else { int32_t x; std::memcpy (&x, p, 4); v = (float) ((double) x / 2147483648.0); }
                        dest[c][i] = v;
                    }
                return true;
            }
        };
    }

    std::unique_ptr<FileReader> openWavReader (const std::string& path)
    {
        auto r = std::make_unique<WavReader>();
        r->f = std::fopen (path.c_str(), "rb");
        if (r->f == nullptr) throw std::runtime_error ("cannot open " + path);
        unsigned char h[12];
        if (std::fread (h, 1, 12, r->f) != 12 || std::memcmp (h, "RIFF", 4) != 0 || std::memcmp (h + 8, "WAVE", 4) != 0)
            throw std::runtime_error (path + " is not a WAV file");
        for (;;)
        {
            unsigned char ch[8];
            if (std::fread (ch, 1, 8, r->f) != 8) throw std::runtime_error (path + ": no audio data");
            uint32_t size; std::memcpy (&size, ch + 4, 4);
            if (std::memcmp (ch, "fmt ", 4) == 0)
            {
                unsigned char b[40] = {};
                const size_t take = std::min<size_t> (size, sizeof (b));
                if (std::fread (b, 1, take, r->f) != take) throw std::runtime_error (path + ": a short format chunk");
                uint16_t fmt, chans, bits; uint32_t rate;
                std::memcpy (&fmt, b, 2); std::memcpy (&chans, b + 2, 2); std::memcpy (&rate, b + 4, 4); std::memcpy (&bits, b + 14, 2);
                if (fmt == 0xfffe && take >= 26) std::memcpy (&fmt, b + 24, 2);
                r->format = fmt; r->chans = chans; r->rate = rate; r->bits = bits;
                std::fseek (r->f, (long) (size - take + (size & 1)), SEEK_CUR);
            }
            else if (std::memcmp (ch, "data", 4) == 0)
            {
                if (r->chans <= 0 || r->bits <= 0) throw std::runtime_error (path + ": the data comes before the format");
                const bool ok = (r->format == 3 && r->bits == 32) || (r->format == 1 && (r->bits == 16 || r->bits == 24 || r->bits == 32));
                if (! ok) throw std::runtime_error (path + ": a WAV format we do not read (format " + std::to_string (r->format) + ", " + std::to_string (r->bits) + " bit)");
                r->dataAt = std::ftell (r->f);
                // (the size in the header can be wrong for files cut short: what is really there counts)
                std::fseek (r->f, 0, SEEK_END);
                const long long have = std::ftell (r->f) - r->dataAt;
                r->total = std::min<long long> (size, have) / ((r->bits / 8) * r->chans);
                return r;
            }
            else std::fseek (r->f, (long) (size + (size & 1)), SEEK_CUR);
        }
    }

    StreamSource::StreamSource (std::unique_ptr<FileReader> r, int chunkFrames)
        : reader (std::move (r)), chunk (std::max (64, chunkFrames))
    {
        rate = reader->sampleRate(); chans = reader->channels(); total = reader->frames();
        if (chans < 1) throw std::runtime_error ("a source with no channels");
        slots = std::vector<std::atomic<float*>> ((size_t) ((total + chunk - 1) / chunk));
        for (auto& s : slots) s.store (nullptr);
    }

    StreamSource::~StreamSource()
    {
        for (auto& s : slots) delete[] s.load();
        for (auto& [p, e] : retired) { (void) e; delete[] p; }
        for (auto* p : spare) delete[] p;
    }

    StreamSource::Cursor* StreamSource::addCursor() { std::lock_guard<std::mutex> lock (io); cursors.emplace_back(); return &cursors.back(); }

    // (under `io`) reads one chunk from the file
    float* StreamSource::load (long long c)
    {
        float* mem = nullptr;
        if (! spare.empty()) { mem = spare.back(); spare.pop_back(); }
        else mem = new float[(size_t) chans * (size_t) chunk];
        const long long start = c * chunk;
        const int n = (int) std::min<long long> (chunk, total - start);
        std::vector<float*> dest ((size_t) chans);
        for (int k = 0; k < chans; ++k) dest[(size_t) k] = mem + (size_t) k * (size_t) chunk;
        if (n < chunk) for (int k = 0; k < chans; ++k) std::fill (dest[(size_t) k] + std::max (0, n), dest[(size_t) k] + chunk, 0.0f);
        if (n > 0 && ! reader->read (start, n, dest.data()))
            for (int k = 0; k < chans; ++k) std::fill (dest[(size_t) k], dest[(size_t) k] + chunk, 0.0f);      // an unreadable piece plays as silence
        return mem;
    }

    void StreamSource::read (Cursor& cur, long long start, int n, float* left, float* right, bool wait)
    {
        cur.pos.store (start, std::memory_order_release);
        long long at = start; int done = 0;
        while (done < n)
        {
            if (at < 0 || at >= total)
            {
                const int k = at < 0 ? (int) std::min<long long> (n - done, -at) : n - done;
                std::fill (left + done, left + done + k, 0.0f); std::fill (right + done, right + done + k, 0.0f);
                done += k; at += k; continue;
            }
            const long long c = at / chunk; const int in = (int) (at - c * chunk);
            const int k = (int) std::min<long long> (std::min<long long> (n - done, chunk - in), total - at);
            float* p = slots[(size_t) c].load (std::memory_order_acquire);
            if (p == nullptr && wait)
            {
                std::lock_guard<std::mutex> lock (io);
                p = slots[(size_t) c].load (std::memory_order_acquire);
                if (p == nullptr) { p = load (c); slots[(size_t) c].store (p, std::memory_order_release); }
            }
            if (p == nullptr)
            {
                std::fill (left + done, left + done + k, 0.0f); std::fill (right + done, right + done + k, 0.0f);
                missed.fetch_add (k, std::memory_order_relaxed);
            }
            else
            {
                std::memcpy (left + done, p + in, (size_t) k * sizeof (float));
                std::memcpy (right + done, p + (chans > 1 ? (size_t) chunk : 0) + in, (size_t) k * sizeof (float));
            }
            done += k; at += k;
        }
    }

    bool StreamSource::service (int ahead, long long epoch)
    {
        std::lock_guard<std::mutex> lock (io);
        // free what was taken away two blocks ago or more
        for (size_t i = 0; i < retired.size();)
            if (retired[i].second + 2 <= epoch) { spare.push_back (retired[i].first); retired[i] = retired.back(); retired.pop_back(); }
            else ++i;
        while (spare.size() > 4) { delete[] spare.back(); spare.pop_back(); }
        const long long count = (long long) slots.size();
        std::vector<char> wanted ((size_t) count, 0);
        long long toLoad = -1;
        for (auto& cur : cursors)
        {
            const long long pos = cur.pos.load (std::memory_order_acquire);
            if (pos < -(long long) chunk * (ahead + 1) || pos >= total) continue;          // not near the file
            const long long c = std::max (0LL, pos) / chunk;
            for (long long k = std::max (0LL, c - 1); k <= std::min (count - 1, c + ahead); ++k)
            {
                wanted[(size_t) k] = 1;
                // the nearest missing chunk first (the one being played before the ones ahead)
                if (toLoad < 0 && k >= c && slots[(size_t) k].load (std::memory_order_acquire) == nullptr) toLoad = k;
            }
        }
        for (long long k = 0; k < count; ++k)
            if (! wanted[(size_t) k])
                if (float* p = slots[(size_t) k].exchange (nullptr, std::memory_order_acq_rel)) retired.push_back ({ p, epoch });
        if (toLoad < 0)
            for (long long k = 0; k < count && toLoad < 0; ++k)
                if (wanted[(size_t) k] && slots[(size_t) k].load (std::memory_order_acquire) == nullptr) toLoad = k;
        if (toLoad < 0) return false;
        slots[(size_t) toLoad].store (load (toLoad), std::memory_order_release);
        return true;
    }

    namespace
    {
        struct ReversedReader : FileReader
        {
            std::unique_ptr<FileReader> in;
            explicit ReversedReader (std::unique_ptr<FileReader> r) : in (std::move (r)) {}
            double sampleRate() const override { return in->sampleRate(); }
            int channels() const override { return in->channels(); }
            long long frames() const override { return in->frames(); }
            bool read (long long start, int n, float* const* dest) override
            {
                // reversed frames [start, start + n) are the file's frames (total - start - n, total - start], backwards
                if (! in->read (in->frames() - start - n, n, dest)) return false;
                for (int c = 0; c < in->channels(); ++c) std::reverse (dest[c], dest[c] + n);
                return true;
            }
        };
    }
    std::unique_ptr<FileReader> reversedReader (std::unique_ptr<FileReader> in) { return std::make_unique<ReversedReader> (std::move (in)); }
}
