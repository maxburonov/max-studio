#pragma once
// included from Arrange.h (needs ArrangeView)

//==============================================================================
// Chords: stored in the edit as MAXCHORDS / CHORD { beat, length, name } and shown
// in a global "Chords" lane under the ruler. They can be typed by hand or read
// from audio (chroma per beat matched against major / minor triads).
namespace Chords
{
    inline const Identifier listID ("MAXCHORDS"), chordID ("CHORD"), beatID ("beat"), lenID ("length"), nameID ("name");

    inline ValueTree list (te::Edit& e, bool create)
    {
        auto v = e.state.getChildWithName (listID);
        if (! v.isValid() && create) { v = ValueTree (listID); e.state.addChild (v, -1, nullptr); }
        return v;
    }

    inline const char* noteNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    inline void add (te::Edit& e, double beat, double length, const String& name)
    {
        ValueTree c (chordID);
        c.setProperty (beatID, beat, nullptr).setProperty (lenID, length, nullptr).setProperty (nameID, name, nullptr);
        list (e, true).addChild (c, -1, &e.getUndoManager());
    }

    inline void clear (te::Edit& e)
    {
        if (auto l = list (e, false); l.isValid()) l.removeAllChildren (&e.getUndoManager());
    }

    // per-beat 12-bin chroma from one clip, added into `bins` (index = beat number)
    inline void accumulateChroma (te::WaveAudioClip& c, std::vector<std::array<float, 12>>& bins)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (c.getOriginalFile()));
        if (reader == nullptr) return;
        const auto rate = reader->sampleRate;
        const auto pos = c.getPosition();
        const auto speed = jmax (0.001, c.getSpeedRatio());
        const auto srcStart = (int64) (pos.getOffset().inSeconds() * speed * rate);
        const auto srcLen = std::min<int64> ((int64) (pos.getLength().inSeconds() * speed * rate), reader->lengthInSamples - srcStart);
        if (srcLen <= 0) return;

        constexpr int order = 13, N = 1 << order;
        const int hop = N / 2;
        dsp::FFT fft (order);
        std::vector<float> window ((size_t) N), data ((size_t) N * 2);
        for (int i = 0; i < N; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (N - 1));

        // bin -> pitch class (55 Hz .. 2 kHz)
        std::vector<int> pc ((size_t) N / 2, -1);
        for (int k = 1; k < N / 2; ++k)
        {
            auto f = k * rate / N;
            if (f < 55.0 || f > 2000.0) continue;
            auto midi = 69.0 + 12.0 * std::log2 (f / 440.0);
            pc[(size_t) k] = ((int) std::round (midi) % 12 + 12) % 12;
        }

        auto& ts = c.edit.tempoSequence;
        AudioBuffer<float> buf ((int) jmax (1u, reader->numChannels), N);
        for (int64 s = 0; s + N <= srcLen; s += hop)
        {
            reader->read (&buf, 0, N, srcStart + s, true, true);
            std::fill (data.begin(), data.end(), 0.0f);
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                auto* d = buf.getReadPointer (ch);
                for (int i = 0; i < N; ++i) data[(size_t) i] += d[i] * window[(size_t) i];
            }
            fft.performFrequencyOnlyForwardTransform (data.data());
            std::array<float, 12> chroma {};
            for (int k = 1; k < N / 2; ++k)
                if (pc[(size_t) k] >= 0) chroma[(size_t) pc[(size_t) k]] += std::sqrt (data[(size_t) k]);

            auto t = pos.getStart().inSeconds() + (s + N / 2) / rate / speed;
            auto beat = (int) std::floor (ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats());
            if (beat < 0) continue;
            if ((int) bins.size() <= beat) bins.resize ((size_t) beat + 1, std::array<float, 12> {});
            for (int i = 0; i < 12; ++i) bins[(size_t) beat][(size_t) i] += chroma[(size_t) i];
        }
    }

    // best triad for a chroma vector; -1 = no chord. 0..11 major, 12..23 minor
    inline int matchChord (const std::array<float, 12>& ch, float& score)
    {
        float total = 0;
        for (auto v : ch) total += v;
        score = 0;
        if (total <= 1.0e-6f) return -1;
        int best = -1; float bestScore = -1.0f;
        for (int q = 0; q < 2; ++q)
            for (int root = 0; root < 12; ++root)
            {
                auto third = (root + (q == 0 ? 4 : 3)) % 12, fifth = (root + 7) % 12;
                auto in = ch[(size_t) root] * 1.1f + ch[(size_t) third] + ch[(size_t) fifth] * 0.9f;
                auto sc = in / total;
                if (sc > bestScore) { bestScore = sc; best = root + q * 12; }
            }
        score = bestScore;
        return bestScore > 0.38f ? best : -1;
    }

    // pitch classes of a chord name: root first ("Am", "F#", "G7", "Cmaj7", "Dm7", "Bb")
    inline Array<int> notesOf (const String& name)
    {
        Array<int> out;
        if (name.isEmpty()) return out;
        auto rootLen = name.length() > 1 && (name[1] == '#' || name[1] == 'b') ? 2 : 1;
        auto root = name.substring (0, rootLen);
        const char* alt[] = { "C", "Db", "D", "D#", "E", "F", "Gb", "G", "G#", "A", "A#", "B" };
        int r = -1;
        for (int i = 0; i < 12; ++i) if (root == noteNames[i] || root == alt[i]) r = i;
        if (r < 0) return out;
        auto q = name.substring (rootLen);
        bool minor = q.startsWith ("m") && ! q.startsWith ("maj");
        out.add (r); out.add (r + (minor ? 3 : 4)); out.add (r + 7);
        if (q.contains ("maj7")) out.add (r + 11);
        else if (q.contains ("7")) out.add (r + 10);
        return out;
    }

    // MIDI clip on the track from the chord track: pads (3–4 note chords) or a bass line (roots)
    inline int toMidi (te::AudioTrack& t, bool bass)
    {
        auto& edit = t.edit;
        auto l = list (edit, false);
        if (! l.isValid() || l.getNumChildren() == 0) return 0;
        double first = 1.0e9, last = 0;
        for (auto ch : l) { first = jmin (first, (double) ch[beatID]); last = jmax (last, (double) ch[beatID] + (double) ch[lenID]); }
        auto& ts = edit.tempoSequence;
        edit.getUndoManager().beginNewTransaction ("Chords to MIDI");
        auto clip = t.insertMIDIClip ({ ts.toTime (te::BeatPosition::fromBeats (first)), ts.toTime (te::BeatPosition::fromBeats (last)) }, nullptr);
        if (clip == nullptr) return 0;
        clip->setName (bass ? "Bass from chords" : "Chords");
        auto& seq = clip->getSequence();
        int n = 0;
        for (auto ch : l)
        {
            auto notes = notesOf (ch[nameID].toString());
            if (notes.isEmpty()) continue;
            auto start = te::BeatPosition::fromBeats ((double) ch[beatID] - first);
            auto len = te::BeatDuration::fromBeats ((double) ch[lenID]);
            if (bass) { seq.addNote (36 + notes[0], start, len, 100, 0, nullptr); ++n; continue; }
            for (auto pcN : notes)
            {
                auto pitch = 60 + ((pcN % 12) + 12) % 12;          // close voicing around middle C
                if (pitch > 67) pitch -= 12;
                seq.addNote (pitch, start, len, 90, 0, nullptr); ++n;
            }
        }
        return n;
    }

    inline String nameOf (int chord)
    {
        if (chord < 0) return "N";
        return String (noteNames[chord % 12]) + (chord >= 12 ? "m" : "");
    }

    // Reads chords from the given clips into the chord track (replacing what was there).
    inline int detect (te::Edit& edit, const Array<te::WaveAudioClip*>& clips)
    {
        std::vector<std::array<float, 12>> bins;
        for (auto* c : clips) accumulateChroma (*c, bins);
        if (bins.empty()) return 0;

        // loudness gate per beat
        std::vector<float> energy (bins.size(), 0.0f);
        float maxE = 0;
        for (size_t b = 0; b < bins.size(); ++b)
        {
            for (auto v : bins[b]) energy[b] += v;
            maxE = jmax (maxE, energy[b]);
        }
        // chord per 2 beats (smooths passing notes), then merge repeats
        std::vector<int> perBeat (bins.size(), -1);
        for (size_t b = 0; b < bins.size(); b += 2)
        {
            std::array<float, 12> sum {};
            float e = 0;
            for (size_t k = b; k < jmin (bins.size(), b + 2); ++k)
            {
                for (int i = 0; i < 12; ++i) sum[(size_t) i] += bins[k][(size_t) i];
                e += energy[k];
            }
            float score = 0;
            auto chord = e > maxE * 0.08f ? matchChord (sum, score) : -1;
            for (size_t k = b; k < jmin (bins.size(), b + 2); ++k) perBeat[k] = chord;
        }
        // a 2-beat chord sandwiched between the same chord is treated as a passing chord
        for (size_t b = 2; b + 2 < perBeat.size(); b += 2)
            if (perBeat[b - 2] == perBeat[b + 2] && perBeat[b] != perBeat[b - 2] && perBeat[b - 2] >= 0)
                perBeat[b] = perBeat[b + 1] = perBeat[b - 2];

        auto& um = edit.getUndoManager();
        um.beginNewTransaction ("Detect chords");
        clear (edit);
        int count = 0;
        size_t start = 0;
        for (size_t b = 1; b <= perBeat.size(); ++b)
            if (b == perBeat.size() || perBeat[b] != perBeat[start])
            {
                if (perBeat[start] >= 0)
                {
                    add (edit, (double) start, (double) (b - start), nameOf (perBeat[start]));
                    ++count;
                }
                start = b;
            }
        return count;
    }
}

//==============================================================================
class ChordLane : public Component, private Timer
{
public:
    ChordLane (Project& p, ArrangeView& v) : project (p), view (v) {}

    void visibilityChanged() override { if (isVisible()) startTimerHz (15); else stopTimer(); }
    void timerCallback() override
    {
        // follows zoom / scroll and undo
        auto key = String (view.startSec) + "|" + String (view.pxPerSec) + "|" + String (Chords::list (project.getEdit(), false).toXmlString().hashCode64());
        if (key != lastKey) { lastKey = key; repaint(); }
    }

    std::function<void()> onDetect;   // asks the main window to read chords from the selection

    void paint (Graphics& g) override
    {
        auto& c = P();
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        g.fillAll (c.ruler.darker (0.08f));
        g.setColour (c.line); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        auto l = Chords::list (edit, false);
        if (! l.isValid() || l.getNumChildren() == 0)
        {
            g.setColour (c.text3); g.setFont (FontOptions (10.5f));
            g.drawText ("Right-click: detect chords from the selected audio, or double-click to type one",
                        getLocalBounds().reduced (8, 0), Justification::centredLeft);
            return;
        }
        int i = 0;
        for (auto ch : l)
        {
            auto b = (double) ch[Chords::beatID], len = (double) ch[Chords::lenID];
            auto x1 = (float) view.secToX (ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds());
            auto x2 = (float) view.secToX (ts.toTime (te::BeatPosition::fromBeats (b + len)).inSeconds());
            if (x2 < 0 || x1 > getWidth()) { ++i; continue; }
            auto r = Rectangle<float> (x1 + 1.0f, 3.0f, jmax (2.0f, x2 - x1 - 2.0f), (float) getHeight() - 6.0f);
            auto name = ch[Chords::nameID].toString();
            auto col = name.endsWith ("m") ? Colour (0xff7a8cff) : Colour (0xff6fd3a8);   // minor / major
            g.setColour (col.withAlpha (i == selected ? 0.55f : 0.32f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (col);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
            g.setColour (c.text); g.setFont (FontOptions (11.5f, Font::bold));
            g.drawText (name, r.reduced (5.0f, 0.0f), Justification::centredLeft, true);
            ++i;
        }
    }

    void mouseDown (const MouseEvent& e) override
    {
        auto& edit = project.getEdit();
        auto idx = chordAt (e.x);
        selected = idx;
        if (e.mods.isPopupMenu()) { showMenu (idx); return; }
        if (idx >= 0 && e.mods.isAltDown())
        {
            Chords::list (edit, false).removeChild (idx, &edit.getUndoManager());
            selected = -1;
        }
        else
            edit.getTransport().setPosition (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x))));
        repaint();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        auto idx = chordAt (e.x);
        auto& edit = project.getEdit();
        auto& ts = edit.tempoSequence;
        auto beat = std::floor (ts.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (e.x)))).inBeats());
        auto current = idx >= 0 ? Chords::list (edit, false).getChild (idx)[Chords::nameID].toString() : String();
        auto* w = new AlertWindow ("Chord", "Type a chord name (e.g. Am, F, G7, Cmaj7)", MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", current);
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w, idx, beat] (int r)
        {
            auto& ed = project.getEdit();
            auto name = w->getTextEditorContents ("name").trim();
            if (r == 1 && name.isNotEmpty())
            {
                if (idx >= 0) Chords::list (ed, false).getChild (idx).setProperty (Chords::nameID, name, &ed.getUndoManager());
                else Chords::add (ed, beat, 4.0 - std::fmod (beat, 4.0), name);   // to the end of the bar
                repaint();
            }
        }), true);
    }

private:
    Project& project;
    ArrangeView& view;
    int selected = -1;
    String lastKey;

    int chordAt (int x) const
    {
        auto& edit = project.getEdit();
        auto beat = edit.tempoSequence.toBeats (te::TimePosition::fromSeconds (jmax (0.0, view.xToSec (x)))).inBeats();
        auto l = Chords::list (edit, false);
        for (int i = 0; i < l.getNumChildren(); ++i)
        {
            auto ch = l.getChild (i);
            auto b = (double) ch[Chords::beatID];
            if (beat >= b && beat < b + (double) ch[Chords::lenID]) return i;
        }
        return -1;
    }

    void showMenu (int idx)
    {
        PopupMenu m;
        m.addItem ("Detect chords from the selected audio clips (or the selected track)", [this] { if (onDetect) onDetect(); });
        auto hasChords = Chords::list (project.getEdit(), false).getNumChildren() > 0;
        auto target = project.selectedAudioTrack();
        m.addItem ("Chords to MIDI clip on the selected track", hasChords && target != nullptr, false, [this] { if (auto t = project.selectedAudioTrack()) Chords::toMidi (*t, false); });
        m.addItem ("Bass line to MIDI clip on the selected track", hasChords && target != nullptr, false, [this] { if (auto t = project.selectedAudioTrack()) Chords::toMidi (*t, true); });
        m.addSeparator();
        if (idx >= 0)
        {
            m.addItem ("Delete this chord", [this, idx]
            {
                auto& ed = project.getEdit();
                Chords::list (ed, false).removeChild (idx, &ed.getUndoManager());
                selected = -1; repaint();
            });
            PopupMenu tr;
            for (int st : { -2, -1, 1, 2 })
                tr.addItem ((st > 0 ? "+" : "") + String (st) + " semitone" + (std::abs (st) > 1 ? "s" : ""), [this, st] { transposeAll (st); });
            m.addSubMenu ("Transpose all chords", tr);
        }
        m.addItem ("Clear chord track", [this] { Chords::clear (project.getEdit()); selected = -1; repaint(); });
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    void transposeAll (int st)
    {
        auto& ed = project.getEdit();
        auto& um = ed.getUndoManager();
        um.beginNewTransaction ("Transpose chords");
        for (auto ch : Chords::list (ed, false))
        {
            auto name = ch[Chords::nameID].toString();
            auto rootLen = name.length() > 1 && (name[1] == '#' || name[1] == 'b') ? 2 : 1;
            auto root = name.substring (0, rootLen);
            int pcIdx = -1;
            const char* alt[] = { "C", "Db", "D", "D#", "E", "F", "Gb", "G", "G#", "A", "A#", "B" };
            for (int i = 0; i < 12; ++i)
                if (root == Chords::noteNames[i] || root == alt[i]) pcIdx = i;
            if (pcIdx < 0) continue;
            ch.setProperty (Chords::nameID, String (Chords::noteNames[((pcIdx + st) % 12 + 12) % 12]) + name.substring (rootLen), &um);
        }
        repaint();
    }
};
