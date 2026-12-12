#pragma once
// included from Main.cpp (after MaxAI.h, AudioToMidi.h, Session.h)

//==============================================================================
// Rebuild Song (user 2026-12-12 07:29 / 07:38, design/rebuild_song_v1.png): a Suno (AI-made) song, dropped on the
// arrangement as stems, is played again by real instruments and samples - one window, one button, no questions.
//   Each stem (an audio track with a clip, not an instrument track) is listed with what it is (AI.h), and:
//   Play it as : Keep as audio | Drums -> MIDI | Melody -> MIDI | Chords -> MIDI (the Audio to MIDI of the app)
//                | Chords -> Pad (user 2026-12-12 08:13: the mixed "Other" stem came out as mush through note-by-note conversion:
//                  the chords are read from the audio instead (ChordAI, with the bass stem in the mix), written as held chords
//                  on a new track with a pad sound - clean)
//   Instrument : drums: a Drum Kit from the user's library (kick / snare / hat found by name) or the built-in Max Drums;
//                melodic: Max Sampler with the built-in 808, or any instrument plug-in there is (Nexus, Kontakt ...) + preset words
//   Human      : quantize strength 0 - 100 % on the new notes (100 = on the grid, less = as played)
//   Original   : Mute (the stem stays for A/B) | Keep | Delete
//   Options    : Instrumental version too (the vocal line -> MIDI -> a lead instrument on its own track, the vocal stays);
//                Listen + Balance at the end (LUFS in the status line).
// The work is done with Max AI's own steps (aiRun: audioToMidi, addPlugin, preset, clip quantize, mute, listen, balance),
// run one after the other here - no brain, one undo step ("Rebuild Song").
namespace Rebuild
{
    struct Host
    {
        std::function<String (const var& step, MaxAI::Done& done)> run;                         // a Max AI step; "" = done, else why not
        std::function<void (std::function<void (bool, const String&, const String&)>)> onAsync; // called back when an async step ends
        std::function<te::Track*()> newTrack;                                                   // the track the last step made ("new")
        std::function<void (te::Track*)> setNewTrack;                                           // a track this window made becomes "new"
        std::function<void (const String& name)> beginUndo;
        std::function<void (const String&)> status;
        std::function<void()> refresh;                                                          // repaint the arrangement
    };

    inline int defaultMode (const String& kind, const String& name)
    {
        // 0 keep, 1 drums, 2 melody, 3 chords (note by note), 4 chords -> pad (read from the audio, held)
        const auto n = name.toLowerCase();
        if (n.contains ("vocal") || n.contains ("vox") || n.contains ("voice") || n.contains ("vokal") || kind == "vocal" || kind == "fx") return 0;
        if (kind == "kick" || kind == "snare" || kind == "hihat" || kind == "drums" || kind == "perc" || n.contains ("drum") || n.contains ("perc")) return 1;
        if (kind == "bass" || kind == "bass808" || n.contains ("bass")) return 2;
        if (n.contains ("other") || n.contains ("mix") || n.contains ("instrumental")) return 4;   // several instruments in one: a pad from the chords
        return NeuralModels::haveNotes() ? 3 : 0;   // keys, synth, pad, guitar, strings, brass ... (user 2026-12-12 08:05)
    }

    // a Drum Kit on the track: the three sounds on the keys Audio to MIDI writes (kick 36, snare 38, hat 42)
    inline bool addKit (te::Edit& e, te::Track& t, const File& kick, const File& snare, const File& hat)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        if (at == nullptr) return false;
        auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get());
        if (s == nullptr) return false;
        at->pluginList.insertPlugin (*s, 0, nullptr);
        const std::pair<int, File> keys[] = { { 36, kick }, { 38, snare }, { 42, hat } };
        for (auto& [key, f] : keys)
        {
            if (! f.existsAsFile()) continue;
            s->addSound (f.getFullPathName(), f.getFileNameWithoutExtension(), 0.0, 0.0, 0.0f);
            const int i = s->getNumSounds() - 1;
            s->setSoundParams (i, key, key, key);
            s->setSoundOpenEnded (i, true);
        }
        return s->getNumSounds() > 0;
    }

    // the built-in 808 as the instrument (what the Beat starter template uses)
    inline bool add808 (te::Edit& e, te::Track& t)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        if (at == nullptr) return false;
        auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get());
        if (s == nullptr) return false;
        at->pluginList.insertPlugin (*s, 0, nullptr);
        s->addSound (Factory::writeSample ("Bass808_wav", "808.wav").getFullPathName(), "808", 0.0, 0.0, 1.0f);
        s->setSoundParams (0, 29, 0, 127);
        return true;
    }

    // the best library sample for a drum, by name (kick / snare / hat); none -> the built-in one
    // "style": words of the song's style (user 2026-12-12 08:11: "deep house", "pop 90s"): a sample whose name or folder has them wins;
    // none with the style -> the best plain one
    inline File librarySample (const String& drum, const String& style = {})
    {
        if (BrowserIndex::Index::get().ready())
        {
            const auto plain = drum == "hat" ? String ("hat closed") : drum;
            for (const auto& q : { style.trim().isNotEmpty() ? style.trim() + " " + plain : String(), plain })
            {
                if (q.isEmpty()) continue;
                const auto words = BrowserIndex::queryWords (q);
                const auto styleWords = BrowserIndex::queryWords (style);
                int best = 0; File pick;
                for (auto& en : BrowserIndex::Index::get().snapshot())
                {
                    if (en.midi) continue;
                    int sc = BrowserIndex::score (en, words);
                    if (sc <= 0) continue;
                    if (q != plain) { bool styled = false; for (auto& w : styleWords) styled = styled || en.hay.contains (w.toLowerCase()); if (! styled) continue; }
                    if (en.hay.contains ("loop")) sc -= 20;
                    if (drum == "hat" && en.hay.contains ("open")) sc -= 10;
                    if (sc > best) { best = sc; pick = en.file; }
                }
                if (pick.existsAsFile()) return pick;
            }
        }
        return drum == "kick" ? Factory::writeSample ("Kick_wav", "Kick.wav") : drum == "snare" ? Factory::writeSample ("Snare_wav", "Snare.wav")
                                                                               : Factory::writeSample ("HatClosed_wav", "HatClosed.wav");
    }

    //==========================================================================
    class Window : public Component, public FileDragAndDropTarget
    {
    public:
        Window (Project& p, Host h) : project (p), host (std::move (h))
        {
            for (auto& c : PluginChoice::all (project.getEdit().engine)) if (c.isInstrument) instruments.addIfNotAlreadyThere (c.name);
            addAndMakeVisible (styleBox); styleBox.addItemList ({ "any style", "Deep House", "House", "Techno", "Trap", "Hip-Hop", "Pop", "Pop 90s", "R&B", "Rock", "Reggaeton", "Afro" }, 1);
            styleBox.setSelectedItemIndex (0, dontSendNotification);
            styleBox.onChange = [this] { styleEdit.setText (styleBox.getSelectedItemIndex() > 0 ? styleBox.getText() : String(), dontSendNotification); };
            addAndMakeVisible (styleEdit); styleEdit.setTextToShowWhenEmpty ("or your own words: 90s, lo-fi, latin ...", P().text3);
            addAndMakeVisible (instrumentalT); instrumentalT.setButtonText ("Instrumental version too: the vocal line is played by");
            addAndMakeVisible (leadBox); for (int i = 0; i < instruments.size(); ++i) leadBox.addItem (instruments[i], i + 1);
            { int sax = -1; for (int i = 0; i < instruments.size(); ++i) if (sax < 0 && (instruments[i].containsIgnoreCase ("sax") || instruments[i].containsIgnoreCase ("nexus") || instruments[i].containsIgnoreCase ("kontakt"))) sax = i;
              leadBox.setSelectedItemIndex (jmax (0, sax), dontSendNotification); }
            addAndMakeVisible (leadPreset); leadPreset.setTextToShowWhenEmpty ("preset words (sax, violin, pluck ...)", P().text3);
            addAndMakeVisible (listenT); listenT.setButtonText ("Then: Listen + Balance (first mix levels), say the LUFS"); listenT.setToggleState (true, dontSendNotification);
            addAndMakeVisible (cancelB); cancelB.onClick = [this] { if (running) { stopAsked = true; return; } if (auto* d = findParentComponentOfClass<DocumentWindow>()) d->closeButtonPressed(); };
            addAndMakeVisible (goB); goB.setToggleState (true, dontSendNotification); goB.onClick = [this] { start(); };
            scan();
            setSize (980, 200 + 66 * jmax (1, (int) rows.size()) + 186);
        }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg1);
            auto r = getLocalBounds();
            // the song line
            auto top = r.removeFromTop (46);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText ("SONG", top.withX (28).withWidth (60), Justification::centredLeft);
            g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
            auto& e = project.getEdit();
            const double bpm = e.tempoSequence.getTempo (0) != nullptr ? e.tempoSequence.getTempo (0)->getBpm() : 0.0;
            const auto key = e.state.getProperty ("maxKey").toString();
            const auto name = project.hasFile() ? project.getFile().getFileNameWithoutExtension() : String ("Untitled");
            g.drawText (name, top.withX (90).withWidth (260), Justification::centredLeft, true);
            g.drawText (String (bpm, bpm == std::floor (bpm) ? 0 : 1) + " BPM" + (key.isNotEmpty() ? "   " + key : String()), top.withX (360).withWidth (160), Justification::centredLeft);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (key.isEmpty() ? (detectedKey.isNotEmpty() ? "key " + detectedKey + " heard in " + detectedFrom + " - set at Rebuild (change it in the top bar if wrong)" : "no key found: set it in the top bar (chords and bass follow it)")
                                      : "from the project - change in the top bar if wrong", top.withX (520).withWidth (430), Justification::centredLeft, true);
            g.setColour (P().line); g.fillRect (28, 46, getWidth() - 56, 1);
            // the table head
            auto head = r.removeFromTop (28);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            const std::pair<int, const char*> cols[] = { { 28, "STEM" }, { 300, "PLAY IT AS" }, { 470, "INSTRUMENT / SOUND" }, { 770, "HUMAN" }, { 862, "ORIGINAL" } };
            for (auto& [x, s] : cols) g.drawText (s, head.withX (x).withWidth (200), Justification::centredLeft);
            g.setColour (P().line); g.fillRect (28, head.getBottom() - 1, getWidth() - 56, 1);
            if (rows.empty())
            {
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (12.0f)));
                g.drawText ("No stems: drop the song's stems (Vocals, Drums, Bass, Other ...) on the arrangement, then open this window again.", r.removeFromTop (80), Justification::centred, true);
            }
            // the footer
            auto foot = getLocalBounds().removeFromBottom (62);
            g.setColour (P().bg2); g.fillRect (foot);
            g.setColour (P().line); g.fillRect (foot.removeFromTop (1));
            g.setColour (running ? P().accent : P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (statusText.isNotEmpty() ? statusText : "MIDI is a sketch: listen, fix wrong notes in the piano roll. Originals stay muted for A/B. One undo step.",
                        foot.withX (28).withWidth (getWidth() - 300), Justification::centredLeft, true);
        }

        void resized() override
        {
            int y = 84;
            for (auto& rw : rows) { rw->box->setBounds (28, y, getWidth() - 56, 58); y += 66; }
            y += 22;
            styleBox.setBounds (28, y - 1, 160, 26); styleEdit.setBounds (196, y - 1, 300, 26); y += 36;
            instrumentalT.setBounds (28, y, 420, 24); leadBox.setBounds (452, y - 1, 200, 26); leadPreset.setBounds (660, y - 1, 260, 26); y += 36;
            listenT.setBounds (28, y, 500, 24);
            auto foot = getLocalBounds().removeFromBottom (62).reduced (28, 15);
            goB.setBounds (foot.removeFromRight (104)); foot.removeFromRight (12);
            cancelB.setBounds (foot.removeFromRight (92));
        }

        // the window takes dropped stems too: they go on the arrangement (as a drop there would), then the table reads them
        std::function<void (const StringArray&)> dropFiles;
        bool isInterestedInFileDrag (const StringArray& files) override { for (auto& f : files) if (BrowserIndex::isAudio (File (f))) return true; return false; }
        void filesDropped (const StringArray& files, int, int) override
        {
            if (running || ! dropFiles) return;
            StringArray audio; for (auto& f : files) if (BrowserIndex::isAudio (File (f))) audio.add (f);
            dropFiles (audio);
            Timer::callAfterDelay (400, [sp = Component::SafePointer<Window> (this)] { if (sp != nullptr) sp->rescan(); });
        }
        void rescan() { rows.clear(); scan(); setSize (980, 200 + 66 * jmax (1, (int) rows.size()) + 186); resized(); repaint(); }

    private:
        struct Row : public Component
        {
            te::AudioTrack* track = nullptr; File file; String kind, label;
            ComboBox mode, inst, orig; Slider human; TextEditor preset; Colour colour;
            Row() { for (auto* c : std::initializer_list<Component*> { &mode, &inst, &orig, &human, &preset }) addAndMakeVisible (c); human.setSliderStyle (Slider::LinearHorizontal); human.setTextBoxStyle (Slider::TextBoxRight, false, 30, 18); human.setRange (0, 100, 1); }
            void paint (Graphics& g) override
            {
                g.setColour (P().bg2); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
                g.setColour (colour); g.fillRoundedRectangle (14.0f, 16.0f, 26.0f, 26.0f, 7.0f);
                g.setColour (P().text); g.setFont (FontOptions (UI::fs (13.0f), Font::bold)); g.drawText (label, 52, 8, 230, 22, Justification::centredLeft, true);
                g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f))); g.drawText (file.getFileName(), 52, 30, 230, 18, Justification::centredLeft, true);
            }
            void resized() override
            {
                mode.setBounds (272, 16, 150, 26); inst.setBounds (442, 16, 200, 26); preset.setBounds (650, 16, 100, 26);
                human.setBounds (742, 14, 92, 30); orig.setBounds (842, 16, 82, 26);
            }
        };
        struct RowHolder { std::unique_ptr<Row> box; };

        Project& project; Host host; StringArray instruments;
        std::vector<std::unique_ptr<RowHolder>> rows;
        ToggleButton instrumentalT, listenT; ComboBox leadBox, styleBox; TextEditor leadPreset, styleEdit;
        String detectedKey, detectedFrom;      // the key read from a stem when the project has none
        UI::FlatButton cancelB { "Cancel" }, goB { "Rebuild" };
        String statusText; bool running = false, stopAsked = false;

        void scan()
        {
            auto& e = project.getEdit();
            for (auto* at : te::getAudioTracks (e))
            {
                if (TrackHelpers::isInstrumentTrack (*at)) continue;
                te::WaveAudioClip* wc = nullptr;
                for (auto* c : at->getClips()) if (wc == nullptr) wc = dynamic_cast<te::WaveAudioClip*> (c);
                if (wc == nullptr) continue;
                auto h = std::make_unique<RowHolder>(); h->box = std::make_unique<Row>();
                auto& r = *h->box;
                r.track = at; r.file = wc->getOriginalFile(); r.colour = TrackHelpers::colourOf (*at);
                const auto res = AI::classify (e.engine, r.file);
                r.kind = res.kind; r.label = at->getName();
                r.mode.addItemList ({ "Keep as audio", "Drums -> MIDI", "Melody -> MIDI", "Chords -> MIDI", "Chords -> Pad" }, 1);
                r.mode.setSelectedItemIndex (defaultMode (r.kind, r.label), dontSendNotification);
                r.mode.onChange = [this, rp = &r] { fillInstruments (*rp); };
                r.orig.addItemList ({ "Mute", "Keep", "Delete" }, 1); r.orig.setSelectedItemIndex (0, dontSendNotification);
                r.human.setValue (r.kind == "bass" || r.kind == "bass808" ? 85 : defaultMode (r.kind, r.label) == 1 ? 70 : 60, dontSendNotification);
                r.preset.setTextToShowWhenEmpty ("preset", P().text3);
                fillInstruments (r);
                addAndMakeVisible (r);
                rows.push_back (std::move (h));
            }
            detectedKey = {}; detectedFrom = {};
            if (e.state.getProperty ("maxKey").toString().isEmpty() && ! rows.empty())
            {
                const Row* from = nullptr;
                for (auto& h : rows) if (from == nullptr && (h->box->kind == "bass" || h->box->kind == "bass808" || h->box->label.containsIgnoreCase ("bass"))) from = h->box.get();
                for (auto& h : rows) if (from == nullptr && h->box->mode.getSelectedItemIndex() == 3) from = h->box.get();
                if (from == nullptr) from = rows.front()->box.get();
                const auto info = Warp::analyse (e.engine, from->file);
                if (info.root >= 0 && info.keyConfidence > 0.4f) { detectedKey = Warp::keyName (info.root, info.minor); detectedFrom = from->file.getFileName(); }
            }
        }

        void fillInstruments (Row& r)
        {
            const int m = r.mode.getSelectedItemIndex();
            r.inst.clear (dontSendNotification);
            if (m == 0) { r.inst.addItem (String (CharPointer_UTF8 ("\xe2\x80\x94  stays as it is")), 1); r.inst.setSelectedItemIndex (0, dontSendNotification); r.inst.setEnabled (false); r.human.setEnabled (false); r.preset.setEnabled (false); r.orig.setSelectedItemIndex (1, dontSendNotification); return; }
            r.inst.setEnabled (true); r.human.setEnabled (m != 4); r.preset.setEnabled (true); r.orig.setSelectedItemIndex (0, dontSendNotification);
            r.preset.setTextToShowWhenEmpty (m == 4 ? "pad" : "preset", P().text3);
            int id = 1;
            if (m == 1) { r.inst.addItem ("Drum Kit - my library (kick / snare / hat)", id++); r.inst.addItem ("Drum Kit - built-in Max Drums", id++); }
            else r.inst.addItem ("Max Sampler - built-in 808", id++);
            for (auto& n : instruments) r.inst.addItem (n, id++);
            int pick = 0;
            if (m == 2 && ! (r.kind == "bass" || r.kind == "bass808")) pick = instruments.isEmpty() ? 0 : 1;
            if (m >= 3) pick = instruments.isEmpty() ? 0 : 1;
            for (int i = 0; i < instruments.size() && m != 1; ++i) if (instruments[i].containsIgnoreCase ("nexus")) { if (m >= 3 || ! (r.kind == "bass" || r.kind == "bass808")) pick = i + 1; break; }
            r.inst.setSelectedItemIndex (pick, dontSendNotification);
        }

        //======================================================================
        // the run: a list of jobs, one after the other; an async one (melody / chords conversion, listen) waits for its end
        struct Job { String label; var step; std::function<String()> own; bool skipRestOnFail = false; int group = -1;
                     std::function<void (std::function<void (const String&)>)> ownAsync; };   // ownAsync: ends later, "" = fine
        std::vector<Job> jobs; size_t at = 0; std::set<int> failedGroups; StringArray notes; int liveTracks = 0;

        void start()
        {
            if (running) return;
            if (rows.empty()) { statusText = "no stems on the arrangement"; repaint(); return; }
            if (project.getEdit().getTransport().isPlaying()) project.getEdit().getTransport().stop (false, false);
            jobs.clear(); at = 0; failedGroups.clear(); notes.clear(); liveTracks = 0;
            int group = 0;
            for (auto& h : rows)
            {
                auto& r = *h->box;
                const int m = r.mode.getSelectedItemIndex();
                if (m != 0) planRow (r, m, r.inst.getText(), r.preset.getText(), (int) r.human.getValue(), group++);
                const int o = r.orig.getSelectedItemIndex();
                if (m != 0 && o == 0) jobs.push_back ({ "Mute " + r.label, stepFor ("mute", r.label, { { "on", true } }) });
                if (m != 0 && o == 2) jobs.push_back ({ "Delete " + r.label, stepFor ("deleteTrack", r.label, {}) });
            }
            if (instrumentalT.getToggleState())
                for (auto& h : rows)
                    if (h->box->kind == "vocal" && h->box->mode.getSelectedItemIndex() == 0)
                    { planRow (*h->box, 2, leadBox.getText(), leadPreset.getText(), 80, group++, " (lead instrument)"); break; }
            if (listenT.getToggleState())
            {
                jobs.push_back ({ "Balance", stepFor ("balance", {}, {}) });
                jobs.push_back ({ "Listen", stepFor ("listen", {}, {}) });
            }
            if (jobs.empty()) { statusText = "nothing to do: every stem is kept as audio"; repaint(); return; }
            if (project.getEdit().state.getProperty ("maxKey").toString().isEmpty() && detectedKey.isNotEmpty())
                jobs.insert (jobs.begin(), { "Key " + detectedKey, stepFor ("key", {}, { { "key", detectedKey } }) });
            host.beginUndo ("Rebuild Song");
            running = true; stopAsked = false; goB.setEnabled (false); cancelB.setButtonText ("Stop");
            for (auto& h : rows) h->box->setEnabled (false);
            next();
        }

        static var stepFor (const String& d, const String& track, std::initializer_list<std::pair<const char*, var>> more)
        {
            auto* o = new DynamicObject();
            o->setProperty ("do", d);
            if (track.isNotEmpty()) o->setProperty ("track", track);
            for (auto& [k, v] : more) o->setProperty (k, v);
            return var (o);
        }

        void planRow (Row& r, int m, const String& inst, const String& preset, int human, int group, const String& suffix = " (live)")
        {
            const auto track = r.label;
            const auto newName = r.label + (m == 4 && suffix == " (live)" ? String (" (pad)") : suffix);
            if (m == 4)
            {
                // the chords read from this stem (+ the bass stem, so the roots are sure), held chords on a new track
                Job j; j.label = "Chords from audio: " + track; j.skipRestOnFail = true; j.group = group;
                auto* row = &r;
                j.ownAsync = [this, row, newName] (std::function<void (const String&)> finish)
                {
                    auto& e = project.getEdit();
                    Array<te::WaveAudioClip*> clips;
                    for (auto* c : row->track->getClips()) if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) clips.add (w);
                    for (auto& h : rows) if (h->box.get() != row && (h->box->kind == "bass" || h->box->kind == "bass808" || h->box->label.containsIgnoreCase ("bass")))
                        for (auto* c : h->box->track->getClips()) if (auto* w = dynamic_cast<te::WaveAudioClip*> (c)) clips.add (w);
                    if (clips.isEmpty()) { finish ("no audio clip on " + row->label); return; }
                    auto job = std::make_shared<Chords::Job> (Chords::prepare (e, clips));
                    auto out = std::make_shared<ChordAI::Analysis>();
                    Component::SafePointer<Window> sp (this);
                    Thread::launch ([job, out, sp, finish, newName]
                    {
                        *out = Chords::analyse (*job);
                        MessageManager::callAsync ([out, sp, finish, newName]
                        {
                            if (sp == nullptr) return;
                            if (out->chords.empty()) { finish ("no chords heard"); return; }
                            auto& e = sp->project.getEdit();
                            Chords::apply (e, *out);
                            auto* t = SamplerTracks::newTrack (e, newName, nullptr);
                            if (t == nullptr) { finish ("could not make the pad track"); return; }
                            const int n = Chords::toMidi (*t, false);
                            if (n == 0) { finish ("no chord notes written"); return; }
                            if (sp->host.setNewTrack) sp->host.setNewTrack (t);
                            sp->notes.add (String ((int) out->chords.size()) + " chords heard in " + newName);
                            finish ({});
                        });
                    });
                };
                jobs.push_back (std::move (j));
            }
            else
            jobs.push_back ({ (m == 1 ? "Drums" : m == 2 ? "Melody" : "Chords") + String (" -> MIDI: ") + track,
                              stepFor ("audioToMidi", track, { { "mode", m == 1 ? "drums" : m == 2 ? "melody" : "poly" } }), nullptr, true, group });
            jobs.push_back ({ "Name " + newName, stepFor ("rename", "new", { { "name", newName } }), nullptr, false, group });
            const auto col = r.colour.toDisplayString (true);
            jobs.push_back ({ "Colour", stepFor ("colour", "new", { { "colour", "#" + col.substring (2) } }), nullptr, false, group });
            if (inst.startsWith ("Drum Kit"))
            {
                const bool lib = inst.contains ("library");
                jobs.push_back ({ "Drum Kit on " + newName, {}, [this, lib]
                {
                    auto* t = host.newTrack(); if (t == nullptr) return String ("no new track");
                    const auto style = styleEdit.getText().trim();
                    auto kick = lib ? librarySample ("kick", style) : Factory::writeSample ("Kick_wav", "Kick.wav");
                    auto snare = lib ? librarySample ("snare", style) : Factory::writeSample ("Snare_wav", "Snare.wav");
                    auto hat = lib ? librarySample ("hat", style) : Factory::writeSample ("HatClosed_wav", "HatClosed.wav");
                    if (! addKit (project.getEdit(), *t, kick, snare, hat)) return String ("the kit could not be made");
                    notes.add ("kit: " + kick.getFileNameWithoutExtension() + " / " + snare.getFileNameWithoutExtension() + " / " + hat.getFileNameWithoutExtension());
                    return String();
                }, false, group });
            }
            else if (inst.startsWith ("Max Sampler"))
                jobs.push_back ({ "808 on " + newName, {}, [this] { auto* t = host.newTrack(); return t != nullptr && add808 (project.getEdit(), *t) ? String() : String ("the 808 could not be made"); }, false, group });
            else
            {
                jobs.push_back ({ inst + " on " + newName, stepFor ("addPlugin", "new", { { "plugin", inst } }), nullptr, false, group });
                const auto pw = preset.trim().isNotEmpty() ? preset.trim() : m == 4 ? String ("pad") : String();
                if (pw.isNotEmpty()) jobs.push_back ({ "Preset " + pw, stepFor ("preset", "new", { { "plugin", inst }, { "name", pw } }), nullptr, false, group });
            }
            if (human < 100 && m != 4) jobs.push_back ({ "Human " + String (human) + " %", stepFor ("clip", "new", { { "op", "quantize" }, { "grid", 0.25 }, { "strength", human / 100.0 } }), nullptr, false, group });
            jobs.push_back ({ "", {}, [this] { ++liveTracks; return String(); }, false, group });
        }

        void next()
        {
            while (at < jobs.size() && jobs[at].group >= 0 && failedGroups.count (jobs[at].group)) ++at;
            if (stopAsked || at >= jobs.size()) { finish(); return; }
            auto& j = jobs[at];
            if (j.label.isNotEmpty()) { statusText = "Step " + String ((int) at + 1) + "/" + String ((int) jobs.size()) + ": " + j.label; repaint(); }
            MaxAI::Done done;
            String err;
            if (j.ownAsync)
            {
                const size_t mine = at;
                j.ownAsync ([sp = Component::SafePointer<Window> (this), mine] (const String& why)
                {
                    if (sp == nullptr) return;
                    if (why.isNotEmpty()) sp->failed (sp->jobs[mine], why);
                    sp->at = mine + 1; sp->next();
                });
                return;
            }
            if (j.own) err = j.own();
            else err = host.run (j.step, done);
            if (err.isNotEmpty()) { failed (j, err); ++at; next(); return; }
            if (done.async)
            {
                const size_t mine = at;
                host.onAsync ([sp = Component::SafePointer<Window> (this), mine] (bool ok, const String& info, const String& why)
                {
                    if (sp == nullptr) return;      // the window was closed meanwhile: the conversion still lands on the arrangement
                    if (! ok) sp->failed (sp->jobs[mine], why);
                    else if (sp->jobs[mine].step.getProperty ("do", var()).toString() == "listen") sp->notes.add (loudnessOf (info));
                    sp->at = mine + 1; sp->next();
                });
                return;
            }
            if (done.info.isNotEmpty() && j.step.getProperty ("do", var()).toString() == "listen") notes.add (done.info);
            ++at;
            MessageManager::callAsync ([sp = Component::SafePointer<Window> (this)] { if (sp != nullptr) sp->next(); });
        }

        // the "loudness ... LUFS" line of a listen report
        static String loudnessOf (const String& info)
        {
            for (auto& l : StringArray::fromLines (info)) if (l.contains ("LUFS")) return l.trim();
            return "listened";
        }

        void failed (const Job& j, const String& why)
        {
            notes.add ((j.label.isNotEmpty() ? j.label : String ("step")) + ": " + why);
            if (j.skipRestOnFail && j.group >= 0) failedGroups.insert (j.group);
        }

        void finish()
        {
            running = false; goB.setEnabled (true); cancelB.setButtonText ("Close");
            for (auto& h : rows) h->box->setEnabled (true);
            String s = stopAsked ? "stopped. " : String();
            s << String (liveTracks) << (liveTracks == 1 ? " live track made" : " live tracks made");
            if (! notes.isEmpty()) s << " - " << notes.joinIntoString ("; ");
            statusText = s;
            if (host.status) host.status ("Rebuild Song: " + s);
            if (host.refresh) host.refresh();
            repaint();
        }

    };
}
