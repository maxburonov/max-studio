#pragma once
// (user 2026-12-22 19:25) The small things that were done by hand every time:
//  - PluginWatch: a plug-in installed while or since Max Studio ran is found and added by itself (Settings > Plugins)
//  - Everyday: the Mac stays awake while a song plays, records or renders; the audio interface is taken again when it comes
//    back; a nearly full disk is said when a recording starts; a long job that ends while another app is in front calls
#include "MacKeys.h"
#include "JobProgress.h"
#include "RenderDialog.h"
#include "Bridge.h"

class PluginWatch : private Timer
{
public:
    PluginWatch (te::Engine& e) : engine (e), pool (ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Plug-in watch")) {}
    ~PluginWatch() override { stopTimer(); pool.removeAllJobs (true, 10000); }

    std::function<void (const String&)> status;
    std::function<bool()> busy;                       // playing, recording, rendering: not now
    std::function<void()> listChanged;

    void start() { startTimer (6000); }
    // the button in Settings: now, whatever the switches say (also what was skipped before)
    void lookNow()
    {
        if (pool.getNumJobs() > 0) { say ("Already looking for new plug-ins"); return; }
        say (String (CharPointer_UTF8 ("Looking for new plug-ins\xe2\x80\xa6")));
        run (true);
    }

    // what was looked at and gave nothing (path + its time), so it is not scanned at every start
    static File seenFile() { return Settings::appDataDir().getChildFile ("plugin-watch.txt"); }
    static int64 stampOf (const File& f) { return jmax (f.getLastModificationTime().toMilliseconds(), f.getCreationTime().toMilliseconds()); }
    static String keyOf (const String& path) { return File::isAbsolutePath (path) ? path + "|" + String (stampOf (File (path))) : path + "|0"; }

    // the plug-ins of one format in its folders that the list does not have, or has in an older version (tests call this too)
    static StringArray newOnes (KnownPluginList& list, AudioPluginFormat& f, const FileSearchPath& dirs, const StringArray& seen)
    {
        StringArray out;
        const auto blocked = list.getBlacklistedFiles();
        for (auto& p : f.searchPathsForPlugins (dirs, true, false))
            if (! blocked.contains (p) && ! BridgeSupport::isBlacklisted (p) && ! seen.contains (keyOf (p)) && ! list.isListingUpToDate (p, f)) out.addIfNotAlreadyThere (p);
        return out;
    }
    static FileSearchPath foldersOf (AudioPluginFormat& f)
    {
        auto dirs = f.getDefaultLocationsToSearch();
        if (const auto extra = Prefs::S().getString ("plugins.extraFolder"); extra.isNotEmpty() && File (extra).isDirectory()) dirs.addIfNotAlreadyThere (File (extra));
        return dirs;
    }

private:
    te::Engine& engine;
    ThreadPool pool;
    std::atomic<double> fileStarted { 0 };
    std::atomic<bool> hung { false };
    int64 lastPrint = 0, donePrint = 0;
    int tick = 0;

    void say (const String& s) { if (status) status (s); }

    // cheap: the times of the plug-in folders and of the vendors' folders in them (an installer changes one of them)
    static int64 folderPrint (const std::vector<FileSearchPath>& all)
    {
        uint64 h = 17;
        for (auto& dirs : all)
        {
            for (int i = 0; i < dirs.getNumPaths(); ++i)
            {
                h = h * 31 + (uint64) dirs[i].getLastModificationTime().toMilliseconds();
                for (const auto& d : RangedDirectoryIterator (dirs[i], false, "*", File::findDirectories))
                    h = h * 31 + (uint64) d.getModificationTime().toMilliseconds() + (uint64) d.getFile().hashCode64();
            }
        }
        return (int64) h;
    }

    void timerCallback() override
    {
        if (pool.getNumJobs() > 0)
        {
            // one plug-in that never answers: given up (it goes to the blocked ones), and no more looking until the next start
            if (const double t = fileStarted.load(); t > 0 && Time::getMillisecondCounterHiRes() - t > 120000.0) { hung = true; if (auto* j = pool.getJob (0)) j->signalJobShouldExit(); }
            return;
        }
        startTimer (20000);
        if (hung || ! Prefs::flag ("plugins.autoScan") || (busy && busy())) return;
        // (2026-12-23, his Mac's log: the screen stood still 150 - 170 ms again and again, about 2 900 plug-ins) the folders are read in the
        // background, only the answer comes back here
        std::vector<FileSearchPath> all;
        for (auto* f : engine.getPluginManager().pluginFormatManager.getFormats()) all.push_back (foldersOf (*f));
        pool.addJob ([w = WeakReference<PluginWatch> (this), all = std::move (all)]() -> void
        {
            const auto print = folderPrint (all);
            MessageManager::callAsync ([w, print] { if (w != nullptr) w->foldersRead (print); });
        });
    }

    void foldersRead (int64 now)
    {
        if (hung || (busy && busy())) return;
        if (now == donePrint) { lastPrint = now; return; }
        // changed: not while an installer is still writing - the same twice in a row (at the start: at once)
        if (donePrint != 0 && now != lastPrint) { lastPrint = now; startTimer (5000); return; }
        lastPrint = donePrint = now;
        run (false);
    }

    void run (bool all)
    {
        startTimer (20000);
        pool.addJob ([this, all]() -> void
        {
            auto& pm = engine.getPluginManager();
            auto& list = pm.knownPluginList;
            StringArray seen; if (! all) { seen.addLines (seenFile().loadFileAsString()); seen.removeEmptyStrings(); }
            const bool first = ! all && ! seenFile().existsAsFile() && list.getNumTypes() > 0;
            int64 newest = 0; if (first) for (auto& d : list.getTypes()) newest = jmax (newest, d.lastInfoUpdateTime.toMilliseconds());
            StringArray found, failed;
            auto* job = ThreadPoolJob::getCurrentThreadPoolJob();
            const auto before = namesOf (list);
            for (auto* f : pm.pluginFormatManager.getFormats())
            {
                if (! f->canScanForPlugins()) continue;
                for (auto& path : newOnes (list, *f, foldersOf (*f), seen))
                {
                    if (job != nullptr && job->shouldExit()) break;
                    // the first time with a list made by hand: what was there when it was made and is not in it gave nothing then
                    if (first && File::isAbsolutePath (path) && stampOf (File (path)) < newest) { seen.add (keyOf (path)); continue; }
                    fileStarted = Time::getMillisecondCounterHiRes();
                    OwnedArray<PluginDescription> got;
                    list.scanAndAddFile (path, true, got, *f);
                    fileStarted = 0;
                    if (got.isEmpty()) seen.addIfNotAlreadyThere (keyOf (path));
                    if (list.getBlacklistedFiles().contains (path) || BridgeSupport::isBlacklisted (path)) failed.add (File::createFileWithoutCheckingPath (path).getFileNameWithoutExtension());
                }
            }
            for (auto& n : namesOf (list)) if (! before.contains (n)) found.add (n);
            if (! all || ! seen.isEmpty()) seenFile().replaceWithText (seen.joinIntoString ("\n") + "\n");
            // uninstalled: out of the lists (only when its folder is there - a drive that is not plugged in is not an uninstall)
            StringArray gone;
            if (Prefs::flag ("plugins.forget"))
                for (auto& d : list.getTypes())
                    if (File::isAbsolutePath (d.fileOrIdentifier))
                        if (const File b (d.fileOrIdentifier); ! b.exists())
                            if (const auto root = rootOf (b); root.isDirectory()) { list.removeType (d); gone.addIfNotAlreadyThere (d.name); }
            MessageManager::callAsync ([w = WeakReference<PluginWatch> (this), found, failed, gone, all]
            {
                if (w == nullptr) return;
                String s;
                if (! found.isEmpty()) s = (found.size() == 1 ? "New plug-in added: " : String (found.size()) + " new plug-ins added: ") + short3 (found);
                if (! failed.isEmpty()) s << (s.isEmpty() ? "" : "   ") << "Blocked (crashed while being looked at): " << short3 (failed);
                if (! gone.isEmpty()) s << (s.isEmpty() ? "" : "   ") << "Uninstalled, taken out of the lists: " << short3 (gone);
                if (s.isEmpty() && all) s = "No new plug-ins";
                if (s.isNotEmpty()) w->say (s);
                if ((! found.isEmpty() || ! gone.isEmpty()) && w->listChanged) w->listChanged();
            });
        });
    }
    static StringArray namesOf (KnownPluginList& l) { StringArray a; for (auto& d : l.getTypes()) a.addIfNotAlreadyThere (d.name + " (" + d.pluginFormatName + ")"); return a; }
    static String short3 (const StringArray& a) { StringArray b (a); const int more = b.size() - 3; if (more > 0) b.removeRange (3, more); return b.joinIntoString (", ") + (more > 0 ? " and " + String (more) + " more" : String()); }
    // the plug-in folder a bundle is in: ".../Plug-Ins/VST3", or for another place the folder just over it
    static File rootOf (const File& b)
    {
        for (auto d = b.getParentDirectory(); d != d.getParentDirectory(); d = d.getParentDirectory())
            if (d.getParentDirectory().getFileName() == "Plug-Ins") return d;
        return b.getParentDirectory();
    }
    JUCE_DECLARE_WEAK_REFERENCEABLE (PluginWatch)
};

class Everyday : private Timer
{
public:
    Everyday (Project& p) : project (p) {}
    ~Everyday() override { stopTimer(); if (awake) { Desktop::setScreenSaverEnabled (true); maxKeepAwake (false); } }
    std::function<void (const String&, bool error)> status;
    void start() { startTimer (1000); }

private:
    Project& project;
    bool awake = false, wasRecording = false;
    double workSince = 0;
    AudioDeviceManager::AudioDeviceSetup last, lost;
    String lastType;
    int tick = 0;

    static bool working()
    {
        if (RenderView::busy()) return true;
        auto& r = Jobs::Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        return ! r.jobs.empty();
    }

    void timerCallback() override
    {
        if (project.getEditPtr() == nullptr) return;
        auto& tr = project.getEdit().getTransport();
        const bool rec = tr.isRecording(), work = working();

        const bool want = Prefs::flag ("system.awake") && (tr.isPlaying() || rec || work);
        if (want != awake) { awake = want; Desktop::setScreenSaverEnabled (! awake); maxKeepAwake (awake); }      // (app-13: the first lets go when another app is in front)

        if (rec && ! wasRecording && Prefs::flag ("rec.diskWarn"))
        {
            const auto dir = project.hasFile() ? project.getFile().getParentDirectory() : File::getSpecialLocation (File::userMusicDirectory);
            const auto freeB = dir.getBytesFreeOnVolume();
            if (freeB > 0 && freeB < (int64) 5 * 1000 * 1000 * 1000 && status)
                status ("The disk is nearly full: " + String (freeB / 1.0e9, 1) + " GB left", true);
        }
        wasRecording = rec;

        // a long job ended while he works in another app
        const auto now = Time::getMillisecondCounterHiRes();
        if (work && workSince == 0) workSince = now;
        if (! work && workSince > 0)
        {
            if (now - workSince > 15000.0 && Prefs::flag ("jobs.call") && ! maxFrontIsUs()) maxJobDone();
            workSince = 0;
        }
        if (++tick % 2 == 0 && ! rec) device (tr.isPlaying());
    }

    // the interface was switched off or unplugged, the system's own output took over: when it is back, it is taken again
    void device (bool playing)
    {
        auto& dm = project.engine.getDeviceManager().deviceManager;
        const auto now = dm.getAudioDeviceSetup();
        const auto type = dm.getCurrentAudioDeviceType();
        auto* t = dm.getCurrentDeviceTypeObject();
        if (t == nullptr) return;
        if (type != lastType) { lastType = type; last = now; lost = {}; return; }
        if (now.outputDeviceName != last.outputDeviceName)
        {
            // gone from the list = lost; still there = he chose another one himself
            lost = last.outputDeviceName.isNotEmpty() && ! t->getDeviceNames (false).contains (last.outputDeviceName) ? last : AudioDeviceManager::AudioDeviceSetup();
            last = now;
            if (lost.outputDeviceName.isNotEmpty() && status) status (lost.outputDeviceName + " is gone - playing through " + (now.outputDeviceName.isEmpty() ? String ("nothing") : now.outputDeviceName), true);
            return;
        }
        last = now;
        if (lost.outputDeviceName.isEmpty() || playing || ! Prefs::flag ("audio.reconnect")) return;
        if (! t->getDeviceNames (false).contains (lost.outputDeviceName)) return;
        const auto want = lost;
        lost = {};
        const auto err = dm.setAudioDeviceSetup (want, true);
        last = dm.getAudioDeviceSetup();
        if (status) status (err.isEmpty() ? want.outputDeviceName + " is back" : want.outputDeviceName + " is back but could not be opened: " + err, err.isNotEmpty());
    }
};
