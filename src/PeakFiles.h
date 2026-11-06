#pragma once
#include "Common.h"

//==============================================================================
// Peak files (as Reaper's .reapeaks): every audio file's waveform is worked out once, in the background, and kept on
// disk: in the project's own folder (<project>/Peaks/<name>-<key>.maxpeaks, so they travel with the project) or, for a
// project not saved yet, in Max Studio/Peaks. Four levels of min / max (64, 512, 4096 and 32768 samples a peak),
// so drawing at any zoom reads a handful of numbers a pixel - nothing is worked out again on zoom in or out.
namespace Peaks
{
    constexpr int numLevels = 4;
    constexpr int spp[numLevels] = { 64, 512, 4096, 32768 };

    struct Data
    {
        int numChannels = 1;
        double sampleRate = 44100.0;
        int64 length = 0;
        int64 fileSize = 0, fileTime = 0;          // the audio file these peaks were made from
        String source;                             // its path (relative to the project folder when inside it)
        // [level][channel] interleaved min,max as int16
        std::vector<int16> mm[numLevels][2];

        int64 count (int level) const { return (int64) mm[level][0].size() / 2; }

        // min / max of [t0, t1) seconds on a channel; false when nothing fits
        bool getMinMax (double t0, double t1, int ch, float& mn, float& mx) const
        {
            ch = jlimit (0, numChannels - 1, ch);
            const double s0 = t0 * sampleRate, s1 = t1 * sampleRate, span = s1 - s0;
            int lv = 0;
            while (lv + 1 < numLevels && (double) spp[lv + 1] <= span) ++lv;
            const auto& v = mm[lv][ch];
            const int64 n = count (lv);
            if (n <= 0) return false;
            int64 a = (int64) std::floor (s0 / spp[lv]), b = (int64) std::ceil (s1 / spp[lv]);
            a = jlimit ((int64) 0, n - 1, a); b = jlimit (a + 1, n, b);
            int lo = 32767, hi = -32768;
            for (int64 i = a; i < b; ++i) { lo = jmin (lo, (int) v[(size_t) (i * 2)]); hi = jmax (hi, (int) v[(size_t) (i * 2 + 1)]); }
            mn = (float) lo / 32767.0f; mx = (float) hi / 32767.0f;
            return true;
        }
    };

    class Cache : private Thread
    {
    public:
        static Cache& get() { static Cache c; return c; }

        // ready peaks of the file, or nullptr (then they are being made; onReady is called when they are)
        std::shared_ptr<const Data> find (const File& f, AudioFormatManager& formats)
        {
            if (! f.existsAsFile()) return nullptr;
            const auto dir = projectDir;
            const auto key = keyOf (f, dir);
            const int64 size = f.getSize(), time = f.getLastModificationTime().toMilliseconds();
            // a file still being written (recording, a bounce, a render): no peaks until it has been quiet for 2 s
            // (making them from a growing file would start again with every new block)
            if (Time::currentTimeMillis() - time < 2000) return nullptr;
            {
                const ScopedLock sl (lock);
                if (auto it = ready.find (key); it != ready.end() && it->second->fileSize == size && it->second->fileTime == time) return it->second;
                if (failed.count (key + String (size) + "/" + String (time)) > 0) return nullptr;
                for (auto& j : queue) if (j.key == key) return nullptr;
                if (key == busyKey) return nullptr;
                queue.push_back ({ key, f, &formats, dir });
            }
            notify();
            return nullptr;
        }
        std::function<void()> onReady;              // (message thread)
        std::atomic<uint32> generation { 0 };      // goes up whenever a file's peaks become ready

        static File folder()
        {
            static const File d = [] { auto f = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("Peaks"); f.createDirectory(); return f; }();
            return d;
        }
        // the open project's folder (message thread; empty = not saved yet): its peaks are kept in <folder>/Peaks
        void setProjectFolder (const File& dir) { projectDir = dir; }
        static File folderFor (const File& projectFolder)
        {
            if (projectFolder == File() || ! projectFolder.isDirectory()) return folder();
            auto d = projectFolder.getChildFile ("Peaks");
            d.createDirectory();
            return d;
        }
        // Housekeeping (in the background): a peak file whose audio file is gone is deleted - in the project's Peaks
        // folder also the ones of files the project no longer uses (`used`: the full paths it uses now; empty = keep
        // those); in Max Studio/Peaks the ones of deleted files and of an older format
        void tidy (const File& projectFolder, const StringArray& used)
        {
            { const ScopedLock sl (lock); Job j; j.tidy = true; j.projectFolder = projectFolder; j.used = used; queue.push_back (j); }
            notify();
        }
        int tidyNow (const File& projectFolder, const StringArray& used)
        {
            int removed = 0;
            auto sweep = [&] (const File& dir, const File& base, bool checkUsed)
            {
                if (! dir.isDirectory()) return;
                for (auto& pf : dir.findChildFiles (File::findFiles, false, "*"))
                {
                    if (pf.getFileName().endsWith (".maxpeaks.part")) { if (Time::getCurrentTime() - pf.getLastModificationTime() > RelativeTime::minutes (10)) { pf.deleteFile(); ++removed; } continue; }
                    if (! pf.hasFileExtension ("maxpeaks")) continue;
                    const auto src = sourceOf (pf);
                    File f;
                    if (src.isNotEmpty()) f = File::isAbsolutePath (src) ? File (src) : base.getChildFile (src);
                    const bool gone = src.isEmpty() || ! f.existsAsFile();
                    const bool unused = checkUsed && ! used.isEmpty() && ! used.contains (f.getFullPathName());
                    if (gone || unused)
                    {
                        pf.deleteFile(); ++removed;
                        const ScopedLock sl (lock);
                        ready.erase (pf.getFileNameWithoutExtension());
                    }
                }
            };
            if (projectFolder != File()) sweep (projectFolder.getChildFile ("Peaks"), projectFolder, true);
            sweep (folder(), {}, false);
            return removed;
        }

        // (for tests) make the peaks now, on this thread
        std::shared_ptr<const Data> makeNow (const File& f, AudioFormatManager& formats)
        {
            auto d = build (f, formats, keyOf (f, projectDir), projectDir);
            if (d != nullptr) { const ScopedLock sl (lock); ready[keyOf (f, projectDir)] = d; }
            return d;
        }

    private:
        struct Job { String key; File file; AudioFormatManager* formats = nullptr; File projectFolder; bool tidy = false; StringArray used; };
        File projectDir;
        CriticalSection lock;
        std::map<String, std::shared_ptr<const Data>> ready;
        std::set<String> failed;
        std::deque<Job> queue;
        String busyKey;

        Cache() : Thread ("Max Studio peaks") { startThread (Thread::Priority::low); }
        ~Cache() override { stopThread (4000); }

        // a file inside the project is known by its path in the project (the folder can move to another drive)
        static String keyOf (const File& f, const File& projectFolder)
        {
            const auto where = (projectFolder != File() && f.isAChildOf (projectFolder)) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName();
            return f.getFileNameWithoutExtension().retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-").substring (0, 40)
                   + "-" + String::toHexString (where.hashCode64());
        }

        void run() override
        {
            while (! threadShouldExit())
            {
                Job job;
                {
                    const ScopedLock sl (lock);
                    if (! queue.empty()) { job = queue.front(); queue.pop_front(); busyKey = job.key; }
                }
                if (job.tidy) { tidyNow (job.projectFolder, job.used); { const ScopedLock sl (lock); busyKey = {}; } continue; }
                if (job.formats == nullptr) { wait (500); continue; }
                auto d = build (job.file, *job.formats, job.key, job.projectFolder);
                {
                    const ScopedLock sl (lock);
                    busyKey = {};
                    if (d != nullptr) ready[job.key] = d;
                    else failed.insert (job.key + String (job.file.getSize()) + "/" + String (job.file.getLastModificationTime().toMilliseconds()));
                }
                if (d != nullptr)
                {
                    ++generation;
                    MessageManager::callAsync ([] { if (auto& f = Cache::get().onReady) f(); });
                }
            }
        }

        std::shared_ptr<const Data> build (const File& f, AudioFormatManager& formats, const String& key, const File& projectFolder)
        {
            auto pf = folderFor (projectFolder).getChildFile (key + ".maxpeaks");
            const int64 size = f.getSize(), time = f.getLastModificationTime().toMilliseconds();
            if (auto d = load (pf); d != nullptr && d->fileSize == size && d->fileTime == time) return d;
            // made before the project was saved (Max Studio/Peaks): taken into the project folder
            if (projectFolder != File())
                if (auto d = load (folder().getChildFile (keyOf (f, {}) + ".maxpeaks")); d != nullptr && d->fileSize == size && d->fileTime == time)
                {
                    save (pf, *d);
                    return d;
                }
            std::unique_ptr<AudioFormatReader> rd (formats.createReaderFor (f));
            if (rd == nullptr || rd->lengthInSamples <= 0) return nullptr;
            auto d = std::make_shared<Data>();
            d->numChannels = (int) jlimit (1u, 2u, rd->numChannels);
            d->sampleRate = rd->sampleRate > 0 ? rd->sampleRate : 44100.0;
            d->length = rd->lengthInSamples;
            d->fileSize = size; d->fileTime = time;
            d->source = (projectFolder != File() && f.isAChildOf (projectFolder)) ? f.getRelativePathFrom (projectFolder) : f.getFullPathName();
            const int block = spp[0] * 2048;
            AudioBuffer<float> buf ((int) jmax (1u, rd->numChannels), block);
            const int64 n0 = (d->length + spp[0] - 1) / spp[0];
            for (int c = 0; c < d->numChannels; ++c) d->mm[0][c].resize ((size_t) n0 * 2);
            int64 pos = 0, peak = 0;
            while (pos < d->length)
            {
                if (threadShouldExit() && Thread::getCurrentThread() == this) return nullptr;
                const int num = (int) jmin ((int64) block, d->length - pos);
                rd->read (&buf, 0, num, pos, true, true);
                for (int s = 0; s < num; s += spp[0], ++peak)
                {
                    const int e = jmin (num, s + spp[0]);
                    for (int c = 0; c < d->numChannels; ++c)
                    {
                        const float* p = buf.getReadPointer (jmin (c, buf.getNumChannels() - 1));
                        float lo = p[s], hi = p[s];
                        for (int i = s + 1; i < e; ++i) { lo = jmin (lo, p[i]); hi = jmax (hi, p[i]); }
                        d->mm[0][c][(size_t) (peak * 2)]     = (int16) jlimit (-32767, 32767, (int) std::floor (lo * 32767.0f));
                        d->mm[0][c][(size_t) (peak * 2 + 1)] = (int16) jlimit (-32767, 32767, (int) std::ceil (hi * 32767.0f));
                    }
                }
                pos += num;
            }
            for (int lv = 1; lv < numLevels; ++lv)
            {
                const int k = spp[lv] / spp[lv - 1];
                const int64 nPrev = d->count (lv - 1), n = (nPrev + k - 1) / k;
                for (int c = 0; c < d->numChannels; ++c)
                {
                    auto& src = d->mm[lv - 1][c]; auto& dst = d->mm[lv][c];
                    dst.resize ((size_t) n * 2);
                    for (int64 i = 0; i < n; ++i)
                    {
                        int lo = 32767, hi = -32768;
                        for (int64 j = i * k; j < jmin (nPrev, (i + 1) * k); ++j) { lo = jmin (lo, (int) src[(size_t) (j * 2)]); hi = jmax (hi, (int) src[(size_t) (j * 2 + 1)]); }
                        dst[(size_t) (i * 2)] = (int16) lo; dst[(size_t) (i * 2 + 1)] = (int16) hi;
                    }
                }
            }
            save (pf, *d);
            return d;
        }

        static void save (const File& pf, const Data& d)
        {
            auto tmp = pf.getSiblingFile (pf.getFileName() + ".part");
            {
                FileOutputStream out (tmp);
                if (! out.openedOk()) return;
                out.truncate();
                out.write ("MXPK", 4); out.writeInt (3);
                out.writeInt (d.numChannels); out.writeDouble (d.sampleRate); out.writeInt64 (d.length);
                out.writeInt64 (d.fileSize); out.writeInt64 (d.fileTime);
                out.writeString (d.source);
                for (int lv = 0; lv < numLevels; ++lv)
                {
                    out.writeInt64 (d.count (lv));
                    for (int c = 0; c < d.numChannels; ++c) out.write (d.mm[lv][c].data(), d.mm[lv][c].size() * sizeof (int16));
                }
            }
            tmp.moveFileTo (pf);
        }
        // the audio file a peak file was made from (only the header is read); empty = an older format or unreadable
        static String sourceOf (const File& pf)
        {
            FileInputStream in (pf);
            if (! in.openedOk()) return {};
            char magic[4] {};
            if (in.read (magic, 4) != 4 || std::memcmp (magic, "MXPK", 4) != 0 || in.readInt() != 3) return {};
            in.readInt(); in.readDouble(); in.readInt64(); in.readInt64(); in.readInt64();
            return in.readString();
        }
        static std::shared_ptr<const Data> load (const File& pf)
        {
            if (! pf.existsAsFile()) return nullptr;
            FileInputStream in (pf);
            if (! in.openedOk()) return nullptr;
            char magic[4] {};
            if (in.read (magic, 4) != 4 || std::memcmp (magic, "MXPK", 4) != 0 || in.readInt() != 3) return nullptr;
            auto d = std::make_shared<Data>();
            d->numChannels = jlimit (1, 2, in.readInt()); d->sampleRate = in.readDouble(); d->length = in.readInt64();
            d->fileSize = in.readInt64(); d->fileTime = in.readInt64();
            d->source = in.readString();
            for (int lv = 0; lv < numLevels; ++lv)
            {
                const int64 n = in.readInt64();
                if (n < 0 || n > (int64) 1 << 30) return nullptr;
                for (int c = 0; c < d->numChannels; ++c)
                {
                    d->mm[lv][c].resize ((size_t) n * 2);
                    const auto bytes = (int) (n * 2 * (int64) sizeof (int16));
                    if (in.read (d->mm[lv][c].data(), bytes) != bytes) return nullptr;
                }
            }
            return d;
        }
    };
}
