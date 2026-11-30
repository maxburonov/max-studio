#pragma once
// included from Main.cpp, after MaxScriptHost.h and ScriptsWindow.h
// Import scripts from a public GitHub repository (design/scripts_window_v1.png, window B; user 2026-11-30 / 12-01).
// What it does: downloads the repo's zip, reads ONLY the .lua files and the licence file out of it (no other file is written, paths with ".."
// are refused), sorts every script as NEW / ALREADY HAVE (the same function is in the library or twice in the repo) / BUILT-IN / NOT COMPATIBLE
// (written for another program's API), and lets the user pick. Nothing is run on the project; picked scripts are copied into
// Scripts/<owner>_<repo>/ with the licence and a note of where they came from. Then the normal duplicate-free scan lists them.
namespace ScriptsImport
{
    enum class Status { New, AlreadyHave, BuiltIn, NotCompatible };
    struct Candidate { String rel, title, about, text, note; Status status = Status::New; bool pick = false; };
    struct Fetched
    {
        bool ok = false;
        String error, owner, repo, ref, sha, licenceId, licenceText;
        std::vector<Candidate> items;
    };

    // "owner/repo", "https://github.com/owner/repo", ".../repo.git", ".../tree/<ref>" -> owner, repo, ref
    inline bool parseAddress (String s, String& owner, String& repo, String& ref)
    {
        s = s.trim();
        for (const char* p : { "https://github.com/", "http://github.com/", "github.com/", "www.github.com/" })
            if (s.startsWithIgnoreCase (p)) { s = s.substring ((int) std::strlen (p)); break; }
        auto parts = StringArray::fromTokens (s, "/", {});
        parts.removeEmptyStrings();
        if (parts.size() < 2) return false;
        owner = parts[0]; repo = parts[1].endsWith (".git") ? parts[1].dropLastCharacters (4) : parts[1];
        ref = parts.size() >= 4 && parts[2] == "tree" ? parts.joinIntoString ("/", 3) : String();
        auto okName = [] (const String& n) { for (auto c : n) if (! (CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_' || c == '.')) return false; return n.isNotEmpty(); };
        return okName (owner) && okName (repo);
    }

    inline String licenceOf (const String& text)
    {
        if (text.containsIgnoreCase ("MIT License") || text.containsIgnoreCase ("Permission is hereby granted, free of charge")) return "MIT";
        if (text.containsIgnoreCase ("GNU AFFERO")) return "AGPL";
        if (text.containsIgnoreCase ("GNU LESSER")) return "LGPL";
        if (text.containsIgnoreCase ("GNU GENERAL PUBLIC")) return "GPL";
        if (text.containsIgnoreCase ("Apache License")) return "Apache-2.0";
        if (text.containsIgnoreCase ("Mozilla Public")) return "MPL";
        if (text.containsIgnoreCase ("BSD")) return "BSD";
        if (text.containsIgnoreCase ("unlicense") || text.containsIgnoreCase ("public domain")) return "public domain";
        return "see the licence file";
    }

    // blocking: run it on a background thread
    inline Fetched fetch (const String& owner, const String& repo, const String& ref)
    {
        Fetched f; f.owner = owner; f.repo = repo; f.ref = ref;
        // (the archive address, not the API: no request limit; "HEAD" is the default branch)
        URL url ("https://github.com/" + owner + "/" + repo + "/archive/" + (ref.isNotEmpty() ? ref : String ("HEAD")) + ".zip");
        auto opts = URL::InputStreamOptions (URL::ParameterHandling::inAddress).withConnectionTimeoutMs (15000).withNumRedirectsToFollow (5)
                        .withExtraHeaders ("User-Agent: MaxStudio\r\n");
        std::unique_ptr<InputStream> in = url.createInputStream (opts);
        if (in == nullptr) { f.error = "Could not reach GitHub: check the address and your connection."; return f; }
        if (auto* web = dynamic_cast<WebInputStream*> (in.get()))
        {
            const int code = web->getStatusCode();
            if (code == 404) { f.error = "No public repository " + owner + "/" + repo + (ref.isNotEmpty() ? " (" + ref + ")" : String()) + "."; return f; }
            if (code >= 400) { f.error = "GitHub answered " + String (code) + "."; return f; }
        }
        constexpr size_t limit = 30u * 1024u * 1024u;
        MemoryBlock zipData;
        in->readIntoMemoryBlock (zipData, (ssize_t) limit + 1);
        if (zipData.getSize() > limit) { f.error = "The repository is larger than 30 MB: too big to import here."; return f; }
        if (zipData.getSize() == 0) { f.error = "GitHub sent nothing."; return f; }

        MemoryInputStream zipIn (zipData, false);
        ZipFile zip (zipIn);
        const int n = zip.getNumEntries();
        if (n <= 0) { f.error = "That is not a repository zip."; return f; }
        std::vector<Candidate> found;
        for (int i = 0; i < jmin (n, 6000); ++i)
        {
            auto* e = zip.getEntry (i);
            if (e == nullptr) continue;
            String name = e->filename.replaceCharacter ('\\', '/');
            if (i == 0 || f.sha.isEmpty())
            {
                const auto root = name.upToFirstOccurrenceOf ("/", false, false);          // <repo>-<branch, tag or commit>
                const auto tail = root.fromLastOccurrenceOf ("-", false, false);
                if (tail.length() >= 7 && tail.containsOnly ("0123456789abcdef")) f.sha = tail;
            }
            name = name.fromFirstOccurrenceOf ("/", false, false);                           // the root folder of the zip is not part of the path
            if (name.isEmpty() || name.endsWithChar ('/') || name.contains ("..") || name.startsWithChar ('/')) continue;
            const auto lower = name.toLowerCase();
            const bool isLua = lower.endsWith (".lua");
            const bool isLicence = ! name.contains ("/") && (lower.startsWith ("license") || lower.startsWith ("licence") || lower.startsWith ("copying"));
            if (! isLua && ! isLicence) continue;
            if (e->uncompressedSize > (isLua ? 256 * 1024 : 64 * 1024)) continue;
            if (isLua && (int) found.size() >= 400) continue;
            std::unique_ptr<InputStream> s (zip.createStreamForEntry (i));
            if (s == nullptr) continue;
            const auto text = s->readEntireStreamAsString();
            if (isLicence) { if (f.licenceText.isEmpty()) { f.licenceText = text; f.licenceId = licenceOf (text); } continue; }
            Candidate c; c.rel = name; c.text = text;
            found.push_back (std::move (c));
        }
        if (found.empty()) { f.error = "No Lua scripts in " + owner + "/" + repo + "."; return f; }
        std::sort (found.begin(), found.end(), [] (const Candidate& a, const Candidate& b) { return a.rel < b.rel; });

        // sort them out: against the library the user has and against each other
        MaxScriptApp::Store have; have.rescan();
        maxscript::Library probe = have.library;                       // (a copy: only for asking "is this one new?")
        for (auto& c : found)
        {
            const auto src = c.text.toStdString();
            const auto t = maxscript::Library::header (src, "title"), a = maxscript::Library::header (src, "about");
            c.title = t.empty() ? File (c.rel).getFileNameWithoutExtension() : String (t); c.about = String (a);
            const auto r = probe.add ("repo/" + c.rel.toStdString(), src);
            if (r.status == maxscript::AddStatus::SyntaxError) { c.status = Status::NotCompatible; c.note = "does not compile"; continue; }
            if (r.status == maxscript::AddStatus::SameAsBuiltin) { c.status = Status::BuiltIn; c.note = "same as the built-in command \"" + String (r.other) + "\""; continue; }
            if (r.status == maxscript::AddStatus::DuplicateOf)
            {
                c.status = Status::AlreadyHave;
                c.note = String (r.other).startsWith ("repo/") ? "same function as " + String (r.other).substring (5) + " in this repository" : "same function as \"" + String (r.other) + "\" in your library";
                continue;
            }
            const auto comp = maxscript::checkCompat (src);
            if (! comp.ok) { c.status = Status::NotCompatible; c.note = String (comp.reason); probe.remove ("repo/" + c.rel.toStdString()); continue; }
            c.status = Status::New; c.pick = true; c.note = c.about.isNotEmpty() ? c.about : c.rel;
        }
        f.items = std::move (found);
        f.ok = true;
        return f;
    }

    // copies the picked scripts into Scripts/<owner>_<repo>/ (their folders kept), with the licence and where they came from;
    // returns how many were written. Existing files are not overwritten with other text: they get _2, _3 ...
    inline int addPicked (const Fetched& f)
    {
        auto safe = [] (String s) { String o; for (auto c : s) o << String::charToString (CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_' ? c : (juce_wchar) '_'); return o; };
        const auto dir = MaxScriptApp::folder().getChildFile (safe (f.owner) + "_" + safe (f.repo));
        dir.createDirectory();
        int written = 0;
        for (auto& c : f.items)
        {
            if (! c.pick) continue;
            auto target = dir.getChildFile (c.rel);
            if (! target.getFullPathName().startsWith (dir.getFullPathName() + File::getSeparatorString())) continue;        // (stays inside the folder)
            target.getParentDirectory().createDirectory();
            if (target.existsAsFile() && target.loadFileAsString() == c.text) { ++written; continue; }
            for (int k = 2; target.existsAsFile(); ++k) target = target.getParentDirectory().getChildFile (target.getFileNameWithoutExtension() + "_" + String (k) + ".lua");
            if (target.replaceWithText (c.text)) ++written;
        }
        if (f.licenceText.isNotEmpty()) dir.getChildFile ("LICENSE.txt").replaceWithText (f.licenceText);
        dir.getChildFile ("_source.txt").replaceWithText ("https://github.com/" + f.owner + "/" + f.repo + "\nref " + (f.ref.isNotEmpty() ? f.ref : String ("default branch")) + (f.sha.isNotEmpty() ? " (commit " + f.sha + ")" : String())
                                                         + "\nlicence " + (f.licenceId.isNotEmpty() ? f.licenceId : String ("not stated")) + "\nimported " + Time::getCurrentTime().toString (true, true) + "\n");
        return written;
    }

    //==========================================================================
    class ImportPanel : public Component, private ListBoxModel
    {
    public:
        std::function<void()> onAdded;

        ImportPanel()
        {
            address.setTextToShowWhenEmpty ("owner/repo  or  https://github.com/owner/repo", P().text3);
            ref.setTextToShowWhenEmpty ("branch / tag (optional)", P().text3);
            address.onReturnKey = [this] { get(); };
            getB.setButtonText ("Get"); getB.onClick = [this] { get(); };
            addB.onClick = [this] { add(); };
            cancelB.setButtonText ("Close"); cancelB.onClick = [this] { if (auto* w = findParentComponentOfClass<DocumentWindow>()) w->closeButtonPressed(); };
            getB.setColour (TextButton::buttonColourId, P().accent); addB.setColour (TextButton::buttonColourId, P().accent);
            for (auto* c : std::initializer_list<Component*> { &address, &ref, &getB, &addB, &cancelB, &list }) addAndMakeVisible (c);
            list.setRowHeight (52); list.setColour (ListBox::backgroundColourId, P().bg1);
            addB.setEnabled (false); addB.setButtonText ("Add scripts");
            setSize (540, 640);
        }
        ~ImportPanel() override { alive.reset(); if (worker != nullptr && worker->joinable()) worker->detach(); }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg2);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("GitHub address (public repository)", 14, 10, getWidth() - 28, 16, Justification::centredLeft);
            g.setColour (error.isNotEmpty() ? P().red : P().text2);
            g.drawFittedText (statusLine(), 14, 84, getWidth() - 28, 34, Justification::centredLeft, 2);
            auto n = noteR.toFloat();
            g.setColour (P().green.withAlpha (0.12f)); g.fillRoundedRectangle (n, 10.0f);
            g.setColour (P().green.withAlpha (0.55f)); g.drawRoundedRectangle (n.reduced (0.5f), 10.0f, 1.0f);
            g.setColour (P().text2); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawFittedText ("Nothing runs on your project on import. Read a script (and its licence) in the Scripts window, then press Run. "
                              "Each repository gets its own folder, so an update replaces the old text and never adds a copy.", noteR.reduced (12, 8), Justification::topLeft, 4);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (14, 0);
            auto top = r.removeFromTop (60).withTrimmedTop (30);
            getB.setBounds (top.removeFromRight (64)); top.removeFromRight (8);
            ref.setBounds (top.removeFromRight (150)); top.removeFromRight (8);
            address.setBounds (top);
            r.removeFromTop (60);
            auto bottom = r.removeFromBottom (44);
            addB.setBounds (bottom.removeFromRight (150).reduced (0, 6)); bottom.removeFromRight (8);
            cancelB.setBounds (bottom.removeFromRight (80).reduced (0, 6));
            noteR = r.removeFromBottom (84).reduced (0, 4);
            list.setBounds (r.reduced (0, 4));
        }

    private:
        TextEditor address, ref; TextButton getB, addB, cancelB; ListBox list { "found", this };
        Fetched fetched; String error, statusLineOverride; bool busy = false;
        Rectangle<int> noteR;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);
        std::unique_ptr<std::thread> worker;

        String statusLine() const
        {
            if (busy) return "Downloading from GitHub...";
            if (error.isNotEmpty()) return error;
            if (statusLineOverride.isNotEmpty()) return statusLineOverride;
            if (! fetched.ok) return {};
            int n = 0, nn = 0; for (auto& c : fetched.items) { ++n; if (c.status == Status::New) ++nn; }
            return String (n) + " scripts found, " + String (nn) + " new" + (fetched.sha.isNotEmpty() ? " - commit " + fetched.sha : fetched.ref.isNotEmpty() ? " - " + fetched.ref : String (" - default branch"))
                 + " - licence: " + (fetched.licenceId.isNotEmpty() ? fetched.licenceId : String ("not stated"));
        }
        int picked() const { int k = 0; for (auto& c : fetched.items) if (c.pick) ++k; return k; }
        void refreshAdd() { const int k = picked(); addB.setEnabled (k > 0); addB.setButtonText (k > 0 ? "Add " + String (k) + (k == 1 ? " script" : " scripts") : String ("Add scripts")); }

        void get()
        {
            String owner, repo, tree;
            if (busy) return;
            if (! parseAddress (address.getText(), owner, repo, tree)) { error = "Type an address like owner/repo."; fetched = {}; list.updateContent(); repaint(); return; }
            const auto want = ref.getText().trim().isNotEmpty() ? ref.getText().trim() : tree;
            busy = true; error = {}; statusLineOverride = {}; fetched = {}; list.updateContent(); refreshAdd(); repaint();
            if (worker != nullptr && worker->joinable()) worker->join();
            std::weak_ptr<bool> life = alive;
            worker = std::make_unique<std::thread> ([this, life, owner, repo, want]
            {
                auto res = std::make_shared<Fetched> (fetch (owner, repo, want));
                MessageManager::callAsync ([this, life, res]
                {
                    if (life.expired()) return;
                    busy = false; fetched = std::move (*res); error = fetched.ok ? String() : fetched.error;
                    list.updateContent(); list.repaint(); refreshAdd(); repaint();
                });
            });
        }
        void add()
        {
            const int n = addPicked (fetched);
            error = {}; fetched.items.erase (std::remove_if (fetched.items.begin(), fetched.items.end(), [] (const Candidate& c) { return c.pick; }), fetched.items.end());
            list.updateContent(); list.repaint(); refreshAdd();
            statusLineOverride = String (n) + " scripts added to Scripts/" + fetched.owner + "_" + fetched.repo;
            if (onAdded) onAdded();
            repaint();
        }

        int getNumRows() override { return (int) fetched.items.size(); }
        void listBoxItemClicked (int row, const MouseEvent&) override
        {
            if (row >= 0 && row < (int) fetched.items.size() && fetched.items[(size_t) row].status == Status::New)
            { fetched.items[(size_t) row].pick = ! fetched.items[(size_t) row].pick; list.repaintRow (row); refreshAdd(); }
        }
        void paintListBoxItem (int row, Graphics& g, int w, int h, bool) override
        {
            if (row >= (int) fetched.items.size()) return;
            const auto& c = fetched.items[(size_t) row];
            const bool isNew = c.status == Status::New;
            g.setColour (P().line); g.drawHorizontalLine (h - 1, 0.0f, (float) w);
            auto box = Rectangle<float> (12.0f, ((float) h - 16.0f) * 0.5f, 16.0f, 16.0f);
            if (isNew)
            {
                g.setColour (c.pick ? P().accent : P().bg3); g.fillRoundedRectangle (box, 4.0f);
                g.setColour (c.pick ? P().accent : P().text3); g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.5f);
                if (c.pick) { g.setColour (Colours::white); g.drawText ("v", box.toNearestInt(), Justification::centred); }
            }
            const float a = isNew ? 1.0f : 0.65f;
            g.setColour (P().text.withAlpha (a)); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            g.drawText (c.title, 40, 8, w - 170, 18, Justification::centredLeft, true);
            g.setColour (P().text3.withAlpha (a)); g.setFont (FontOptions (UI::fs (11.5f)));
            g.drawText (c.note, 40, 27, w - 170, 16, Justification::centredLeft, true);
            const char* tag = c.status == Status::New ? "NEW" : c.status == Status::AlreadyHave ? "ALREADY HAVE" : c.status == Status::BuiltIn ? "BUILT-IN" : "NOT COMPATIBLE";
            const Colour tc = c.status == Status::New ? P().green : c.status == Status::NotCompatible ? P().red : P().accent;
            const float tw = GlyphArrangement::getStringWidth (FontOptions (UI::fs (10.5f), Font::bold), tag) + 18.0f;
            auto pill = Rectangle<float> ((float) w - tw - 12.0f, ((float) h - 20.0f) * 0.5f, tw, 20.0f);
            g.setColour (tc.withAlpha (0.18f)); g.fillRoundedRectangle (pill, 10.0f);
            g.setColour (tc.withAlpha (0.7f)); g.drawRoundedRectangle (pill.reduced (0.5f), 10.0f, 1.0f);
            g.setColour (tc.brighter (0.5f)); g.setFont (FontOptions (UI::fs (10.5f), Font::bold)); g.drawText (tag, pill, Justification::centred);
        }
    };
}
