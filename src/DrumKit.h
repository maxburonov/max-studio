#pragma once
// included from Main.cpp (after RebuildSong.h's needs: BrowserIndex.h, AudioToMidi.h, Session.h)

//==============================================================================
// Drum Kit (user 2026-12-12 08:29 / 08:32, design/drum_kit_v1.png): the live drum track's sounds, chosen BY EAR and swapped by ear.
//   Choosing: the kick / snare / hat hits are cut out of the stem (the hits Audio to MIDI found), their sound portrait
//   (maxdsp::SoundFeatures: timbre in 24 bands, shape in time, noisiness, attack) is compared with the library's one-shots whose
//   name says kick / snare / hat; the 10 closest are the candidates (a style word in the name or folder counts a little, so
//   "deep house kick" wins among equals). The first candidate goes on the key, the rest wait in the window.
//   Window (the editor of the Tracktion sampler that holds the kit): per sound - name, play, prev / next candidate, gain,
//   Browse, a drop from the Browser; "Pick all again".
//   The picks are kept on the sampler's state ("maxKit": JSON), so the window shows them after a reload.
namespace DrumKit
{
    using Features = maxdsp::SoundFeatures;

    struct Cand { File file; float dist = 0; };
    struct Sound { String drum; int key = 36; Features portrait; std::vector<Cand> cands; int pos = 0; };

    inline const char* keyName (int key) { return key == 36 ? "Kick" : key == 38 ? "Snare" : key == 42 ? "Hat" : key == 46 ? "Open hat" : key == 39 ? "Clap" : "Sound"; }
    inline String drumOf (int key) { return key == 36 ? "kick" : key == 38 ? "snare" : key == 42 ? "hat" : key == 46 ? "openhat" : key == 39 ? "clap" : "perc"; }

    // how far two drum sounds are apart: timbre, shape, noisiness, attack - not length or level (a hit cut out of a stem has neither)
    inline float distance (const Features& a, const Features& b)
    {
        auto lg = [] (float v) { return std::log2 (std::max (1.0e-3f, v)); };
        double t = 0, s = 0;
        for (int i = 0; i < Features::numBands; ++i) { const double d = a.timbre[(size_t) i] - b.timbre[(size_t) i]; t += d * d; }
        for (int i = 0; i < 4; ++i) { const double d = a.shape[(size_t) i] - b.shape[(size_t) i]; s += d * d; }   // the first half: the hit itself
        return (float) (std::sqrt (t / Features::numBands) / 6.0 + std::sqrt (s / 4) / 12.0 + 3.0 * std::abs (a.flatness - b.flatness)
                        + 0.4 * std::abs (lg (a.attack + 0.005f) - lg (b.attack + 0.005f)));
    }
    inline int matchPercent (float d) { return jlimit (0, 100, roundToInt (100.0f - d * 40.0f)); }

    // the portrait of one drum in the stem: the loudest hits that stand alone (no other hit within 60 ms), 0.3 s each, averaged
    inline Features portrait (const std::vector<float>& audio, double rate, const std::vector<AudioToMidi::Note>& notes, int key)
    {
        std::vector<const AudioToMidi::Note*> mine;
        for (auto& n : notes)
        {
            if (n.pitch != key) continue;
            bool alone = true;
            for (auto& o : notes) if (&o != &n && o.pitch != key && std::abs (o.start - n.start) < 0.06) { alone = false; break; }
            if (alone) mine.push_back (&n);
        }
        if (mine.size() < 3) { mine.clear(); for (auto& n : notes) if (n.pitch == key) mine.push_back (&n); }
        std::sort (mine.begin(), mine.end(), [] (auto* a, auto* b) { return a->vel > b->vel; });
        Features sum; int count = 0;
        const int len = (int) (rate * (key == 36 ? 0.35 : 0.25));
        for (size_t i = 0; i < mine.size() && i < 8; ++i)
        {
            const int a = (int) (mine[i]->start * rate);
            if (a < 0 || a + len > (int) audio.size()) continue;
            auto f = maxdsp::soundFeatures (audio.data() + a, len, rate, len / rate);
            if (! f.ok) continue;
            if (count == 0) sum = f;
            else
            {
                for (int k = 0; k < Features::numBands; ++k) sum.timbre[(size_t) k] += f.timbre[(size_t) k];
                for (int k = 0; k < Features::numSlots; ++k) sum.shape[(size_t) k] += f.shape[(size_t) k];
                sum.flatness += f.flatness; sum.attack += f.attack; sum.rmsDb += f.rmsDb;
            }
            ++count;
        }
        if (count == 0) return {};
        for (auto& v : sum.timbre) v /= (float) count;
        for (auto& v : sum.shape) v /= (float) count;
        sum.flatness /= (float) count; sum.attack /= (float) count; sum.rmsDb /= (float) count; sum.ok = true;
        return sum;
    }

    // the library's one-shots that say they are this drum, nearest to the portrait first (no portrait: by name); style words count
    inline std::vector<Cand> candidates (const String& drum, const String& style, const Features& portrait, AudioFormatManager& fm, int want = 10,
                                         std::function<bool()> go = {})
    {
        const auto words = BrowserIndex::queryWords (drum == "hat" ? "hat closed" : drum == "openhat" ? "hat open" : drum);
        const auto styleWords = BrowserIndex::queryWords (style);
        std::vector<std::pair<int, BrowserIndex::Entry>> named;
        for (auto& en : BrowserIndex::Index::get().snapshot())
        {
            if (en.midi) continue;
            int sc = BrowserIndex::score (en, words);
            if (sc <= 0 || en.hay.contains ("loop") || en.hay.contains ("fill")) continue;
            if (drum == "hat" && en.hay.contains ("open")) continue;
            if (drum != "kick" && en.hay.contains ("kick")) continue;          // ("Kick_Clap": a kick, not a clap)
            if (drum == "snare" && (en.hay.contains ("clap") || en.hay.contains ("rim"))) sc -= 10;
            for (auto& w : styleWords) if (w.isNotEmpty() && en.hay.contains (w.toLowerCase())) sc += 15;
            named.push_back ({ sc, en });
        }
        std::sort (named.begin(), named.end(), [] (auto& x, auto& y) { return x.first > y.first; });
        if (named.size() > 600) named.resize (600);        // the best-named 600 are listened to (first time: a while; cached after)
        auto& cache = BrowserIndex::FeatureCache::get();
        std::vector<Cand> out;
        int looked = 0;
        for (auto& [sc, en] : named)
        {
            if (go && ! go()) break;
            Features ft;
            if (! cache.find (en.file, ft)) { ft = BrowserIndex::featuresOf (en.file, fm); cache.put (en.file, ft); }
            if (! ft.ok || ft.seconds > 2.5f) continue;
            float d = portrait.ok ? distance (portrait, ft) : (float) (looked) * 0.01f;
            bool styled = false; for (auto& w : styleWords) styled = styled || (w.isNotEmpty() && en.hay.contains (w.toLowerCase()));
            if (styled) d -= 0.15f;
            out.push_back ({ en.file, d });
            ++looked;
        }
        cache.save();
        std::sort (out.begin(), out.end(), [] (auto& x, auto& y) { return x.dist < y.dist; });
        if ((int) out.size() > want) out.resize ((size_t) want);
        return out;
    }

    //==========================================================================
    // the picks on the sampler's state
    inline var toVar (const std::vector<Sound>& sounds, const String& style)
    {
        auto* o = new DynamicObject();
        o->setProperty ("style", style);
        var arr;
        for (auto& s : sounds)
        {
            auto* so = new DynamicObject();
            so->setProperty ("drum", s.drum); so->setProperty ("key", s.key); so->setProperty ("pos", s.pos);
            var files, dists;
            for (auto& c : s.cands) { files.append (c.file.getFullPathName()); dists.append ((double) c.dist); }
            so->setProperty ("files", files); so->setProperty ("dists", dists);
            if (s.portrait.ok)
            {
                var pf; pf.append ((double) s.portrait.flatness); pf.append ((double) s.portrait.attack); pf.append ((double) s.portrait.rmsDb);
                for (auto v : s.portrait.timbre) pf.append ((double) v);
                for (auto v : s.portrait.shape) pf.append ((double) v);
                so->setProperty ("portrait", pf);
            }
            arr.append (var (so));
        }
        o->setProperty ("sounds", arr);
        return var (o);
    }
    inline void save (te::SamplerPlugin& s, const std::vector<Sound>& sounds, const String& style)
    {
        // (2026-12-26, midi-30) in the undo step of the sound itself: Undo gave the sound back, the window kept the other name
        s.state.setProperty ("maxKit", JSON::toString (toVar (sounds, style), true), s.getUndoManager());
    }
    inline std::vector<Sound> load (te::SamplerPlugin& s, String* style = nullptr)
    {
        std::vector<Sound> out;
        auto v = JSON::parse (s.state.getProperty ("maxKit").toString());
        if (! v.isObject()) return out;
        if (style != nullptr) *style = v.getProperty ("style", var()).toString();
        if (auto* arr = v.getProperty ("sounds", var()).getArray())
            for (auto& sv : *arr)
            {
                Sound so; so.drum = sv.getProperty ("drum", var()).toString(); so.key = (int) sv.getProperty ("key", var()); so.pos = (int) sv.getProperty ("pos", var());
                auto* files = sv.getProperty ("files", var()).getArray(); auto* dists = sv.getProperty ("dists", var()).getArray();
                if (files != nullptr) for (int i = 0; i < files->size(); ++i) so.cands.push_back ({ File ((*files)[i].toString()), dists != nullptr && i < dists->size() ? (float) (double) (*dists)[i] : 0.0f });
                if (auto* pf = sv.getProperty ("portrait", var()).getArray(); pf != nullptr && pf->size() == 3 + Features::numBands + Features::numSlots)
                {
                    int k = 0;
                    so.portrait.flatness = (float) (double) (*pf)[k++]; so.portrait.attack = (float) (double) (*pf)[k++]; so.portrait.rmsDb = (float) (double) (*pf)[k++];
                    for (auto& v : so.portrait.timbre) v = (float) (double) (*pf)[k++];
                    for (auto& v : so.portrait.shape) v = (float) (double) (*pf)[k++];
                    so.portrait.seconds = 0.3f; so.portrait.ok = true;
                }
                out.push_back (so);
            }
        return out;
    }

    // the sampler's sound for a key (the index), -1 when it has none
    inline int soundOnKey (te::SamplerPlugin& s, int key) { for (int i = 0; i < s.getNumSounds(); ++i) if (s.getKeyNote (i) == key) return i; return -1; }

    // a file on a key: the sound there is replaced (its gain kept), a new one is made when the key has none
    inline void put (te::SamplerPlugin& s, int key, const File& f, float gainDb = 0.0f)
    {
        int i = soundOnKey (s, key);
        if (i < 0)
        {
            s.addSound (f.getFullPathName(), f.getFileNameWithoutExtension(), 0.0, 0.0, gainDb);
            i = s.getNumSounds() - 1;
            s.setSoundParams (i, key, key, key);
            s.setSoundOpenEnded (i, true);
        }
        else
        {
            s.setSoundMedia (i, f.getFullPathName());
            s.setSoundName (i, f.getFileNameWithoutExtension());
            s.setSoundGains (i, gainDb, s.getSoundPan (i));
        }
    }

    // each sound at its usual level, whatever the file was cut at (user 2026-12-14 05:45: a "blown out" kick drowned the snare and hat):
    // kick -12, snare -14, hat -20 dB RMS over its first 4 s (the FeatureCache has the number)
    inline float levelGain (int key, const File& f)
    {
        Features ft;
        if (! BrowserIndex::FeatureCache::get().find (f, ft)) { AudioFormatManager fm; fm.registerBasicFormats(); ft = BrowserIndex::featuresOf (f, fm); if (ft.ok) BrowserIndex::FeatureCache::get().put (f, ft); }
        if (! ft.ok || ft.rmsDb < -80) return 0.0f;
        const float target = key == 36 ? -12.0f : key == 38 ? -14.0f : key == 39 ? -15.0f : -20.0f;
        return jlimit (-18.0f, 12.0f, target - ft.rmsDb);
    }

    // (2026-12-26, app3-26) another sound on a key that has one: how much louder or softer than usual he has set it stays
    inline float keptGain (te::SamplerPlugin& s, int key, const File& f)
    {
        const int i = soundOnKey (s, key);
        const auto was = i < 0 ? File() : te::SourceFileReference::findFileFromString (s.edit, s.state.getChildWithProperty (te::IDs::keyNote, key)[te::IDs::source].toString());
        return levelGain (key, f) + (was.existsAsFile() ? s.getSoundGainDb (i) - levelGain (key, was) : 0.0f);
    }

    // the kit from the picks: the first candidate of each sound (a sound with no candidate keeps the built-in one), each at its level
    inline bool build (te::Edit& e, te::Track& t, std::vector<Sound>& sounds, const String& style)
    {
        auto* at = dynamic_cast<te::AudioTrack*> (&t);
        if (at == nullptr) return false;
        auto s = dynamic_cast<te::SamplerPlugin*> (e.getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}).get());
        if (s == nullptr) return false;
        at->pluginList.insertPlugin (*s, 0, nullptr);
        for (auto& so : sounds)
        {
            File f = so.cands.empty() ? File() : so.cands[(size_t) jlimit (0, (int) so.cands.size() - 1, so.pos)].file;
            if (! f.existsAsFile())
                f = so.key == 36 ? Factory::writeSample ("Kick_wav", "Kick.wav") : so.key == 38 ? Factory::writeSample ("Snare_wav", "Snare.wav")
                  : so.key == 42 ? Factory::writeSample ("HatClosed_wav", "HatClosed.wav") : so.key == 46 ? Factory::writeSample ("HatOpen_wav", "HatOpen.wav")
                  : so.key == 39 ? Factory::writeSample ("Clap_wav", "Clap.wav") : Factory::writeSample ("Rim_wav", "Rim.wav");
            put (*s, so.key, f, levelGain (so.key, f));
        }
        save (*s, sounds, style);
        s->state.setProperty ("maxHatChoke", true, nullptr);         // (2026-12-26, app3-26) the closed hat stops the open one; kits made before stay as they were
        return s->getNumSounds() > 0;
    }

    //==========================================================================
    class Editor : public te::Plugin::EditorComponent, public FileDragAndDropTarget, public DragAndDropTarget, private Timer, private ValueTree::Listener, private AsyncUpdater
    {
    public:
        explicit Editor (te::SamplerPlugin& p) : plugin (p)
        {
            sounds = load (plugin, &style);
            if (sounds.empty())
                for (int i = 0; i < plugin.getNumSounds(); ++i) { Sound s; s.key = plugin.getKeyNote (i); s.drum = drumOf (s.key); sounds.push_back (s); }
            addAndMakeVisible (again); again.onClick = [this] { pickAgain(); };
            rebuildRows();
            setSize (760, 128 + 72 * jmax (1, (int) sounds.size()) + 62);
            kitState = plugin.state; kitState.addListener (this);
        }
        ~Editor() override { ++*generation; cancelPendingUpdate(); kitState.removeListener (this); plugin.allNotesOff(); }      // (midi-37: the worker stops too)

        bool allowWindowResizing() override { return false; }
        ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

        void paint (Graphics& g) override
        {
            g.fillAll (P().bg1);
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (10.0f), Font::bold));
            g.drawText ("CHOSEN BY EAR", 28, 14, 120, 20, Justification::centredLeft);
            g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (busy ? String (CharPointer_UTF8 ("listening to the library\xe2\x80\xa6")) : "each sound is the library sample closest to the hit in the stem" + (style.isNotEmpty() ? "  -  style: " + style : String()),
                        150, 14, getWidth() - 180, 20, Justification::centredLeft, true);
            g.setColour (P().line); g.fillRect (28, 40, getWidth() - 56, 1);
            if (dropHover) { g.setColour (P().accent.withAlpha (0.25f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (6.0f), 10.0f); }
            auto foot = getLocalBounds().removeFromBottom (62);
            g.setColour (P().bg2); g.fillRect (foot);
            g.setColour (P().line); g.fillRect (foot.removeFromTop (1));
            g.setColour (P().text3); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText (status.isNotEmpty() ? status : "Drop a sample from the Browser on a row to use it.  < >  walk the closest matches, each plays at once.", 28, foot.getY(), getWidth() - 200, foot.getHeight(), Justification::centredLeft, true);
        }

        void resized() override
        {
            int y = 52;
            for (auto& r : rows) { r->setBounds (28, y, getWidth() - 56, 64); y += 72; }
            auto foot = getLocalBounds().removeFromBottom (62).reduced (28, 15);
            again.setBounds (foot.removeFromRight (120));
        }

        // drops: a file (Finder) or a Browser sound onto a row
        bool isInterestedInFileDrag (const StringArray& files) override { for (auto& f : files) if (BrowserIndex::isAudio (File (f))) return true; return false; }
        void fileDragEnter (const StringArray&, int, int) override { dropHover = true; repaint(); }
        void fileDragExit (const StringArray&) override { dropHover = false; repaint(); }
        void filesDropped (const StringArray& files, int, int y) override { dropHover = false; repaint(); for (auto& f : files) if (BrowserIndex::isAudio (File (f))) { dropOn (y, File (f)); break; } }
        bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("mediafile:"); }
        void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
        void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
        void itemDropped (const SourceDetails& d) override
        {
            dropHover = false; repaint();
            auto paths = StringArray::fromLines (d.description.toString().fromFirstOccurrenceOf ("mediafile:", false, false));
            if (! paths.isEmpty()) dropOn (d.localPosition.y, File (paths[0]));
        }

    private:
        struct Row : public Component
        {
            Editor& ed; int index;
            Label name, file, match, posL; Slider gain;
            UI::FlatButton play { String (CharPointer_UTF8 ("\xe2\x96\xb6")) }, prev { "<" }, next { ">" }, browse { "Browse" };
            Row (Editor& e, int i) : ed (e), index (i)
            {
                for (auto* c : std::initializer_list<Component*> { &name, &file, &match, &posL, &gain, &play, &prev, &next, &browse }) addAndMakeVisible (c);
                name.setFont (FontOptions (UI::fs (13.0f), Font::bold)); name.setColour (Label::textColourId, P().text);
                file.setFont (FontOptions (UI::fs (11.0f))); file.setColour (Label::textColourId, P().text3);
                match.setFont (FontOptions (UI::fs (10.0f))); match.setColour (Label::textColourId, P().text3); match.setJustificationType (Justification::centredRight);
                posL.setFont (FontOptions (UI::fs (11.0f), Font::bold)); posL.setColour (Label::textColourId, P().text3); posL.setJustificationType (Justification::centred);
                gain.setSliderStyle (Slider::LinearHorizontal); gain.setRange (-24.0, 12.0, 0.5); gain.setTextBoxStyle (Slider::TextBoxRight, false, 46, 18); gain.setTextValueSuffix (" dB");
                gain.onValueChange = [this] { ed.setGain (index, (float) gain.getValue()); };
                play.onClick = [this] { ed.audition (index); };
                prev.onClick = [this] { ed.step (index, -1); };
                next.onClick = [this] { ed.step (index, +1); };
                browse.onClick = [this] { ed.browse (index); };
            }
            void paint (Graphics& g) override
            {
                g.setColour (P().bg2); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
                const auto& s = ed.sounds[(size_t) index];
                const Colour col = s.key == 36 ? Colour (0xff2f7de1) : s.key == 38 ? Colour (0xffff3d7f) : s.key == 42 ? Colour (0xff00c2a8) : Colour (0xffff7a1a);
                g.setColour (col); g.fillRoundedRectangle (14.0f, 19.0f, 26.0f, 26.0f, 7.0f);
                g.setColour (Colours::white); g.setFont (FontOptions (UI::fs (9.0f), Font::bold));
                g.drawText (MidiMessage::getMidiNoteName (s.key, true, true, Prefs::middleC()), 14, 19, 26, 26, Justification::centred);
            }
            void resized() override
            {
                name.setBounds (48, 8, 250, 22); file.setBounds (48, 30, 280, 18);
                play.setBounds (336, 19, 30, 26); prev.setBounds (374, 19, 30, 26); posL.setBounds (404, 19, 48, 26); next.setBounds (452, 19, 30, 26);
                gain.setBounds (492, 17, 150, 30);
                match.setBounds (560, 44, 82, 16);
                browse.setBounds (648, 19, 60, 26);
            }
        };

        te::SamplerPlugin& plugin;
        std::vector<Sound> sounds; String style, status;
        OwnedArray<Row> rows;
        UI::FlatButton again { "Pick all again" };
        bool dropHover = false, busy = false;
        std::shared_ptr<std::atomic<int>> generation = std::make_shared<std::atomic<int>> (0);      // (shared with the worker: the window may be closed before it ends)

        // (2026-12-26, midi-30) Undo / Redo, or a change made elsewhere: the rows are read again
        ValueTree kitState;
        void valueTreePropertyChanged (ValueTree&, const Identifier&) override { triggerAsyncUpdate(); }
        void valueTreeChildAdded (ValueTree&, ValueTree&) override { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (ValueTree&, ValueTree&, int) override { triggerAsyncUpdate(); }
        void handleAsyncUpdate() override
        {
            plugin.flushPendingUpdates();             // (the sampler takes its new files first)
            auto now = load (plugin, &style);
            if (now.empty() || now.size() != sounds.size()) { refreshRows(); return; }
            sounds = std::move (now);
            refreshRows();
        }

        File fileOf (int i) const { const int idx = soundOnKey (plugin, sounds[(size_t) i].key); return idx < 0 ? File() : te::SourceFileReference::findFileFromString (plugin.edit, plugin.getSoundMedia (idx)); }

        void rebuildRows()
        {
            rows.clear();
            for (int i = 0; i < (int) sounds.size(); ++i) { auto* r = rows.add (new Row (*this, i)); addAndMakeVisible (r); }
            refreshRows();
        }
        void refreshRows()
        {
            for (int i = 0; i < rows.size(); ++i)
            {
                auto& s = sounds[(size_t) i]; auto& r = *rows[i];
                const int idx = soundOnKey (plugin, s.key);
                r.name.setText (keyName (s.key), dontSendNotification);
                const auto f = fileOf (i);
                r.file.setText (f.existsAsFile() ? f.getFileNameWithoutExtension() + "  [" + f.getParentDirectory().getFileName() + "]" : String ("- no sound"), dontSendNotification);
                r.posL.setText (s.cands.empty() ? String ("-") : String (s.pos + 1) + " / " + String ((int) s.cands.size()), dontSendNotification);
                r.match.setText (s.cands.empty() || s.pos >= (int) s.cands.size() || ! s.portrait.ok || s.cands[(size_t) s.pos].dist > 90.0f ? String() : "match " + String (matchPercent (s.cands[(size_t) s.pos].dist)) + " %", dontSendNotification);
                r.prev.setEnabled (! s.cands.empty()); r.next.setEnabled (! s.cands.empty());
                r.gain.setValue (idx < 0 ? 0.0 : plugin.getSoundGainDb (idx), dontSendNotification);
            }
            repaint();
        }

        void audition (int i)
        {
            plugin.flushPendingUpdates();           // (app3-26: a sound put there just now is the one that is heard; it was silenced as it was loaded)
            plugin.allNotesOff();
            BigInteger keys; keys.setBit (sounds[(size_t) i].key);
            plugin.playNotes (keys);
            startTimer (900);
        }
        void timerCallback() override { stopTimer(); plugin.allNotesOff(); }

        void setGain (int i, float db)
        {
            const int idx = soundOnKey (plugin, sounds[(size_t) i].key);
            if (idx >= 0) plugin.setSoundGains (idx, db, plugin.getSoundPan (idx));
        }

        // (midi-37) a sound he brings himself: how close it is, heard like the others (99 = not known: no number is shown; it said 100 %)
        float distanceOf (int i, const File& f)
        {
            const auto& por = sounds[(size_t) i].portrait;
            if (! por.ok) return 99.0f;
            Features ft;
            if (! BrowserIndex::FeatureCache::get().find (f, ft))
            {
                AudioFormatManager fm; fm.registerBasicFormats();
                ft = BrowserIndex::featuresOf (f, fm);
                if (ft.ok) BrowserIndex::FeatureCache::get().put (f, ft);
            }
            return ft.ok ? distance (por, ft) : 99.0f;
        }

        void use (int i, const File& f)
        {
            auto& s = sounds[(size_t) i];
            plugin.edit.getUndoManager().beginNewTransaction ("Drum Kit: " + String (keyName (s.key)));
            put (plugin, s.key, f, keptGain (plugin, s.key, f));
            save (plugin, sounds, style);
            refreshRows();
            audition (i);
        }
        void step (int i, int by)
        {
            auto& s = sounds[(size_t) i];
            if (s.cands.empty()) return;
            s.pos = ((s.pos + by) % (int) s.cands.size() + (int) s.cands.size()) % (int) s.cands.size();
            use (i, s.cands[(size_t) s.pos].file);
        }
        void browse (int i)
        {
            auto fc = std::make_shared<FileChooser> ("A sound for the " + String (keyName (sounds[(size_t) i].key)), fileOf (i).getParentDirectory(), "*.wav;*.aif;*.aiff;*.flac;*.mp3");
            fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, i, fc, sp = Component::SafePointer<Editor> (this)] (const FileChooser& c)
            {
                if (sp == nullptr || c.getResult() == File()) return;
                auto& s = sounds[(size_t) i];
                s.cands.insert (s.cands.begin(), { c.getResult(), distanceOf (i, c.getResult()) }); s.pos = 0;
                use (i, c.getResult());
            });
        }
        void dropOn (int y, const File& f)
        {
            for (int i = 0; i < rows.size(); ++i)
                if (rows[i]->getBounds().expanded (0, 4).contains (rows[i]->getX() + 1, y))
                {
                    auto& s = sounds[(size_t) i];
                    s.cands.insert (s.cands.begin(), { f, distanceOf (i, f) }); s.pos = 0;
                    use (i, f);
                    return;
                }
            status = "drop it on a row (Kick / Snare / Hat)"; repaint();
        }

        // the candidates again (the style may have been changed by hand: the first word in the window's title bar is not editable here,
        // so the style is the one the kit was made with)
        void pickAgain()
        {
            if (busy) return;
            busy = true; status = {}; repaint();
            const int gen = ++*generation;
            auto snapshot = std::make_shared<std::vector<Sound>> (sounds);
            const auto st = style;
            Thread::launch ([snapshot, st, gen, sp = Component::SafePointer<Editor> (this), now = generation]
            {
                AudioFormatManager fm; fm.registerBasicFormats();
                for (auto& s : *snapshot) { s.cands = candidates (s.drum, st, s.portrait, fm, 10, [&] { return now->load() == gen; }); s.pos = 0; }
                MessageManager::callAsync ([snapshot, gen, sp]
                {
                    if (sp == nullptr || sp->generation->load() != gen) return;
                    sp->sounds = *snapshot; sp->busy = false;
                    // (2026-12-26, midi-37) one undo step for all of them, and none is played by itself
                    sp->plugin.edit.getUndoManager().beginNewTransaction ("Drum Kit: pick all again");
                    for (auto& s : sp->sounds) if (! s.cands.empty()) put (sp->plugin, s.key, s.cands[0].file, keptGain (sp->plugin, s.key, s.cands[0].file));
                    save (sp->plugin, sp->sounds, sp->style);
                    sp->refreshRows();
                });
            });
        }
    };

    inline std::unique_ptr<te::Plugin::EditorComponent> makeEditor (te::Plugin& p)
    {
        if (auto* s = dynamic_cast<te::SamplerPlugin*> (&p))
            if (s->state.hasProperty ("maxKit")) return std::make_unique<Editor> (*s);
        return nullptr;
    }
}
