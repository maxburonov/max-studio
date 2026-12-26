#pragma once
#include "Project.h"
#include "Tools.h"
#include <array>
#include <set>

//==============================================================================
// (2026-11-27, user: "Suno tracklarim va midini tashlasam ... mididan chalib bera oladimi") a standard MIDI file into a MIDI
// clip on an instrument track. Until now a MIDI file dropped on the arrangement was ignored (the Media browser's hint said
// "drag it onto an instrument track" but only audio was handled). The notes are placed musically (by beat), so a file with a
// different tempo still lines up with the bars; the file's own first tempo is reported so the project can be set to it.
namespace MidiImport
{
    struct Result
    {
        te::MidiClip* clip = nullptr;
        int notes = 0;
        double fileBpm = 0;          // the file's first tempo, 0 = none
        double bars = 0;             // the clip's length in bars
        int lowest = 127, highest = 0;
        String error;
    };

    // (2026-12-26, midi-24) the parts of a file: every track and channel that has notes, with its name
    struct Part { int track = 0, channel = 0, notes = 0; String name; };
    inline std::vector<Part> partsOf (const File& f)
    {
        std::vector<Part> out;
        MidiFile mf; FileInputStream in (f);
        if (! in.openedOk() || ! mf.readFrom (in)) return out;
        for (int tr = 0; tr < mf.getNumTracks(); ++tr)
        {
            String name; std::array<int, 17> count {};
            for (auto* ev : *mf.getTrack (tr))
            {
                if (ev->message.isTrackNameEvent() && name.isEmpty()) name = ev->message.getTextFromTextMetaEvent().trim();
                if (ev->message.isNoteOn()) ++count[(size_t) jlimit (1, 16, ev->message.getChannel())];
            }
            const auto channels = std::count_if (count.begin(), count.end(), [] (int n) { return n > 0; });
            for (int ch = 1; ch <= 16; ++ch)
                if (count[(size_t) ch] > 0)
                {
                    auto n = channels > 1 || name.isEmpty() ? (ch == 10 ? String ("Drums") : (name.isNotEmpty() ? name + " " : String ("Part ")) + String (channels > 1 ? ch : tr + 1)) : name;
                    out.push_back ({ tr, ch, count[(size_t) ch], n });
                }
        }
        return out;
    }

    // channel: 0 = every channel, else only that MIDI channel (1..16). transpose in semitones. startBeat: where the file's beat 0 goes.
    // onlyTrack: >= 0 = only that track of the file
    inline Result intoTrack (te::AudioTrack& t, const File& f, double startBeat, int transpose = 0, int channel = 0, const String& name = {}, int onlyTrack = -1)
    {
        Result r;
        MidiFile mf;
        FileInputStream in (f);
        if (! in.openedOk() || ! mf.readFrom (in)) { r.error = f.getFileName() + " is not a MIDI file Max Studio can read"; return r; }
        const int ppq = mf.getTimeFormat();
        if (ppq <= 0) { r.error = "this MIDI file counts in SMPTE time, not beats"; return r; }
        auto& ts = t.edit.tempoSequence;
        // the engine counts beats in the time signature's note (an eighth in 6/8); a MIDI file counts quarter notes. (2026-12-26, app3-13) the
        // signature where each note lands, not the song's first one: at: the file's quarter notes -> beats from the clip's start
        const auto sigs = TempoEdit::sigsNow (t.edit);
        const double q0 = TempoEdit::BeatMap::quarterAt (sigs, startBeat);
        const auto at = [&] (double quarters) { return TempoEdit::BeatMap::beatAt (sigs, q0 + quarters) - startBeat; };

        MidiMessageSequence tempos; mf.findAllTempoEvents (tempos);
        if (tempos.getNumEvents() > 0) r.fileBpm = 60.0 / jmax (0.001, tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote());

        struct N { int note, vel; double s, len; };
        std::vector<N> ns;
        double lastEnd = 0;
        // (midi-24) pedal, mod wheel, pitch bend, pressure of the part that is read - not the program and bank: they would switch the
        // sound of the instrument on the track; not when several parts go onto one track either: one part's pedal would hold them all
        struct C { double s; int type, value; };
        std::vector<C> cs; std::set<int> partsRead;
        for (int tr = 0; tr < mf.getNumTracks(); ++tr)
        {
            if (onlyTrack >= 0 && tr != onlyTrack) continue;
            MidiMessageSequence seq (*mf.getTrack (tr));
            seq.updateMatchedPairs();
            for (auto* ev : seq)
            {
                if (channel > 0 && ev->message.getChannel() != channel) continue;
                if (! ev->message.isNoteOn())
                {
                    const auto& m = ev->message;
                    const double when = at (m.getTimeStamp() / (double) ppq);
                    if (m.isController() && m.getControllerNumber() < 120 && m.getControllerNumber() != 0 && m.getControllerNumber() != 32) cs.push_back ({ when, m.getControllerNumber(), m.getControllerValue() << 7 });
                    else if (m.isPitchWheel()) cs.push_back ({ when, te::MidiControllerEvent::pitchWheelType, m.getPitchWheelValue() });
                    else if (m.isChannelPressure()) cs.push_back ({ when, te::MidiControllerEvent::channelPressureType, m.getChannelPressureValue() << 7 });
                    continue;
                }
                partsRead.insert (tr * 32 + ev->message.getChannel());
                const double sq = ev->message.getTimeStamp() / (double) ppq, s = at (sq);
                double e = at (ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / (double) ppq : sq + 0.25);
                if (e <= s) e = s + 0.05;
                const int note = jlimit (0, 127, ev->message.getNoteNumber() + transpose);
                ns.push_back ({ note, jlimit (1, 127, (int) ev->message.getVelocity()), s, e - s });
                lastEnd = jmax (lastEnd, e);
                r.lowest = jmin (r.lowest, note); r.highest = jmax (r.highest, note);
            }
        }
        if (ns.empty()) { r.error = f.getFileName() + " has no notes" + (channel > 0 ? " on channel " + String (channel) : String()); return r; }

        // whole bars from where it begins, each as long as it is there
        double end = startBeat, bars = 0;
        while (bars < 1 || (startBeat + lastEnd > end + 0.0004 && bars < 20000))
        {
            const auto bar = Tools::barAtBeat (ts, end);
            end += jmax (0.25, bar.end - bar.start); ++bars;
        }
        const double length = end - startBeat;
        auto mc = t.insertMIDIClip (name.isNotEmpty() ? name : f.getFileNameWithoutExtension(),
                                    { ts.toTime (te::BeatPosition::fromBeats (startBeat)), ts.toTime (te::BeatPosition::fromBeats (end)) }, nullptr);
        if (mc == nullptr) { r.error = "could not make a MIDI clip"; return r; }
        for (auto& n : ns)
            mc->getSequence().addNote (n.note, te::BeatPosition::fromBeats (n.s), te::BeatDuration::fromBeats (n.len), n.vel, 0, nullptr);
        if (partsRead.size() == 1)
            for (auto& c : cs)
                if (c.s < length) mc->getSequence().addControllerEvent (te::BeatPosition::fromBeats (c.s), c.type, c.value, nullptr);
        r.clip = mc.get(); r.notes = (int) ns.size(); r.bars = bars;
        return r;
    }
}
