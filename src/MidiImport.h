#pragma once
#include "Project.h"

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

    // channel: 0 = every channel, else only that MIDI channel (1..16). transpose in semitones. startBeat: where the file's beat 0 goes.
    inline Result intoTrack (te::AudioTrack& t, const File& f, double startBeat, int transpose = 0, int channel = 0, const String& name = {})
    {
        Result r;
        MidiFile mf;
        FileInputStream in (f);
        if (! in.openedOk() || ! mf.readFrom (in)) { r.error = f.getFileName() + " is not a MIDI file Max Studio can read"; return r; }
        const int ppq = mf.getTimeFormat();
        if (ppq <= 0) { r.error = "this MIDI file counts in SMPTE time, not beats"; return r; }
        auto& ts = t.edit.tempoSequence;
        // the engine counts beats in the time signature's note (an eighth in 6/8); a MIDI file counts quarter notes
        const double qPerBeat = 4.0 / jmax (1, ts.getTimeSig (0) != nullptr ? ts.getTimeSig (0)->denominator.get() : 4);
        const double bpb = ts.getTimeSig (0) != nullptr ? (double) ts.getTimeSig (0)->numerator.get() : 4.0;

        MidiMessageSequence tempos; mf.findAllTempoEvents (tempos);
        if (tempos.getNumEvents() > 0) r.fileBpm = 60.0 / jmax (0.001, tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote());

        struct N { int note, vel; double s, len; };
        std::vector<N> ns;
        double lastEnd = 0;
        for (int tr = 0; tr < mf.getNumTracks(); ++tr)
        {
            MidiMessageSequence seq (*mf.getTrack (tr));
            seq.updateMatchedPairs();
            for (auto* ev : seq)
            {
                if (! ev->message.isNoteOn()) continue;
                if (channel > 0 && ev->message.getChannel() != channel) continue;
                const double s = ev->message.getTimeStamp() / (double) ppq / qPerBeat;
                double e = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / (double) ppq / qPerBeat : s + 0.25 / qPerBeat;
                if (e <= s) e = s + 0.05;
                const int note = jlimit (0, 127, ev->message.getNoteNumber() + transpose);
                ns.push_back ({ note, jlimit (1, 127, (int) ev->message.getVelocity()), s, e - s });
                lastEnd = jmax (lastEnd, e);
                r.lowest = jmin (r.lowest, note); r.highest = jmax (r.highest, note);
            }
        }
        if (ns.empty()) { r.error = f.getFileName() + " has no notes" + (channel > 0 ? " on channel " + String (channel) : String()); return r; }

        const double bars = jmax (1.0, std::ceil (lastEnd / bpb - 0.0001));
        auto mc = t.insertMIDIClip (name.isNotEmpty() ? name : f.getFileNameWithoutExtension(),
                                    { ts.toTime (te::BeatPosition::fromBeats (startBeat)), ts.toTime (te::BeatPosition::fromBeats (startBeat + bars * bpb)) }, nullptr);
        if (mc == nullptr) { r.error = "could not make a MIDI clip"; return r; }
        for (auto& n : ns)
            mc->getSequence().addNote (n.note, te::BeatPosition::fromBeats (n.s), te::BeatDuration::fromBeats (n.len), n.vel, 0, nullptr);
        r.clip = mc.get(); r.notes = (int) ns.size(); r.bars = bars;
        return r;
    }
}
