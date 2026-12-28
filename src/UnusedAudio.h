#pragma once
// File > Clean Unused Audio... (user 2026-11-13: "proyektda ishlatilmagan audiolarni clean qilib yuborishi ham kerak").
// Safe by design (review 2026-11-14, D / W12):
//   - an audio file in the project's folder counts as USED when its name appears anywhere in this project's state
//     (clips, takes, comp lanes, Match files, sampler / rack samples, plug-in states we can read) or in ANY project
//     file in the folder: other versions, Backups, the recovery copy, templates - folders are shared;
//   - the project's Renders folder is never touched (2026-12-26);
//   - files changed in the last 24 hours are always kept (a take recorded and undone today, a recording in progress);
//   - nothing is deleted: the files go to the Trash, and a list of them is written next to the project;
//   - the list is shown first, nothing moves until "Move to Trash" is pressed.
// A third-party sampler that keeps a sample from this folder inside its own (closed) state cannot be seen: the
// dialog says so, and the Trash keeps the file.
#include "Common.h"

namespace UnusedAudio
{
    inline bool isAudio (const File& f)
    {
        static const StringArray exts { ".wav", ".aif", ".aiff", ".flac", ".mp3", ".ogg", ".m4a", ".caf", ".w64" };
        return exts.contains (f.getFileExtension().toLowerCase());
    }

    inline bool isProjectFile (const File& f)
    {
        static const StringArray exts { ".maxs", ".tracktionedit", ".maxtemplate", ".xml" };
        return exts.contains (f.getFileExtension().toLowerCase());
    }

    // every string the tree holds (properties of every node), lower case, one per line
    inline void collectStrings (const ValueTree& v, String& out)
    {
        for (int i = 0; i < v.getNumProperties(); ++i)
        {
            const auto& val = v[v.getPropertyName (i)];
            if (val.isString()) out << val.toString().toLowerCase() << "\n";
        }
        for (const auto& c : v) collectStrings (c, out);
    }

    inline String composed (const String& s)
    {
       #if JUCE_MAC
        return s.convertToPrecomposedUnicode();
       #else
        return s;
       #endif
    }
    // a file's name as a project file may hold it: plain, and as XML writes it ("&" = "&amp;", a letter outside ASCII =
    // "&#1042;"); small and capital letters have different numbers there. All in lower case, as the text searched.
    inline StringArray writtenForms (const String& fileName)
    {
        StringArray out;
        for (auto n : { fileName, composed (fileName), fileName.toLowerCase(), fileName.toUpperCase() })
        {
            out.addIfNotAlreadyThere (n.toLowerCase());
            XmlElement x ("a"); x.setAttribute ("n", n);
            const auto s = x.toString (XmlElement::TextFormat().singleLine().withoutHeader());
            out.addIfNotAlreadyThere (s.fromFirstOccurrenceOf ("n=\"", false, false).upToLastOccurrenceOf ("\"", false, false).toLowerCase());
        }
        return out;
    }

    inline bool namedIn (const String& refs, const File& f)
    {
        const auto name = f.getFileName().toLowerCase();
        return refs.contains (name) || refs.contains (composed (name));
    }

    struct Result
    {
        Array<File> unused;
        int64 unusedBytes = 0;
        int used = 0, keptRecent = 0, projectFilesRead = 0;
    };

    // `projectRefs`: collectStrings of the open project's state (taken on the message thread); `alsoRead`: project
    // files outside the folder that may refer to it (the recovery copy). Runs on any thread: it reads files only.
    inline Result scan (const File& folder, const String& projectRefs, const Array<File>& alsoRead)
    {
        Result r;
        Array<File> candidates;
        const auto renders = folder.getChildFile ("Renders");       // (2026-12-26, render-settings-3) finished masters and stems: no project refers to them
        for (auto& f : folder.findChildFiles (File::findFiles, true))
        {
            if (f.isAChildOf (renders) ||f.getFullPathName().contains ("/_to_delete") || f.getFileName().startsWithChar ('.')) continue;
            if (isAudio (f)) candidates.add (f);
        }
        const auto dayAgo = Time::getCurrentTime() - RelativeTime::days (1.0);
        Array<File> open;
        for (auto& f : candidates)
        {
            if (namedIn (projectRefs, f)) { ++r.used; continue; }
            if (f.getLastModificationTime() > dayAgo || f.getCreationTime() > dayAgo) { ++r.keptRecent; continue; }
            open.add (f);
        }
        Array<File> projects;
        for (auto& f : folder.findChildFiles (File::findFiles, true)) if (isProjectFile (f)) projects.add (f);
        for (auto& f : alsoRead) if (f.existsAsFile()) projects.addIfNotAlreadyThere (f);
        for (auto& p : projects)
        {
            if (open.isEmpty()) break;
            const auto text = p.loadFileAsString().toLowerCase();
            ++r.projectFilesRead;
            for (int i = open.size(); --i >= 0;)
                for (auto& form : writtenForms (open[i].getFileName()))
                    if (text.contains (form)) { ++r.used; open.remove (i); break; }
        }
        r.unused = open;
        for (auto& f : r.unused) r.unusedBytes += f.getSize();
        return r;
    }

    // moves the files to the Trash and writes the list beside the project; returns how many went
    inline int moveToTrash (const File& folder, const Array<File>& files, StringArray& failed)
    {
        StringArray lines { "Max Studio: audio files moved to the Trash by Clean Unused Audio on " + Time::getCurrentTime().toString (true, true),
                            "Put them back from the Trash (Finder: right-click > Put Back) if one is needed.", "" };
        int n = 0;
        for (auto& f : files)
        {
            const auto path = f.getFullPathName();
            if (f.moveToTrash()) { lines.add (path); ++n; }
            else failed.add (f.getFileName());
        }
        if (n > 0)
            folder.getNonexistentChildFile ("Unused audio moved to Trash " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M"), ".txt", false)
                  .replaceWithText (lines.joinIntoString ("\n") + "\n");
        return n;
    }
}
