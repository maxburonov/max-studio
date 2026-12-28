#pragma once
// included from MediaBrowser.h (after Session.h, Warp.h)

//==============================================================================
// (2026-12-26, tools-64) what the browser's preview plays when a sound is heard "in the song": a loop at the project's tempo
// and in its key, as one seamless turn that can start anywhere; and a MIDI file as plain notes (its drums with the built-in
// kit). Made in memory on a background thread; nothing is written to disk.
namespace BrowserPreview
{
    struct Result
    {
        std::shared_ptr<AudioBuffer<float>> audio;      // stereo
        double rate = 44100.0, beats = 0;               // beats: its length in quarter notes when it is a loop (0: it is not one)
        String note;                                    // what was done, for the info line
    };
    // the song as the preview needs it (read on the message thread)
    struct Song { double quarterSec = 0.5; int root = -1; bool minor = false; bool inTempo = false; };

    inline Song songNow (te::Edit& e, bool inTempo)
    {
        Song s; s.inTempo = inTempo;
        auto& ts = e.tempoSequence;
        const auto at = e.getTransport().getPosition();
        const auto b = ts.toBeats (at);
        const double perBeat = (ts.toTime (b + te::BeatDuration::fromBeats (1.0)) - ts.toTime (b)).inSeconds();
        s.quarterSec = jlimit (0.1, 4.0, perBeat * jmax (1, ts.getTimeSigAt (at).denominator.get()) / 4.0);       // (a beat is an eighth in 6/8)
        Warp::parseKey (e.state.getProperty ("maxKey").toString(), s.root, s.minor);
        return s;
    }
    // where the song is heard now, in quarter notes; < 0 when it does not play
    inline double songQuarter (te::Edit& e)
    {
        auto* ctx = e.getTransport().isPlaying() ? e.getTransport().getCurrentPlaybackContext() : nullptr;
        if (ctx == nullptr || ! ctx->isPlaybackGraphAllocated()) return -1.0;
        const auto t = ctx->getAudibleTimelineTime();
        // (2026-12-26, main-29) signature by signature: a beat before a change counts in the signature it was in
        auto& ts = e.tempoSequence;
        const double beat = ts.toBeats (t).inBeats();
        double quarters = 0;
        for (int i = 0; i < ts.getNumTimeSigs(); ++i)
        {
            const double a = i == 0 ? 0.0 : ts.getTimeSig (i)->getStartBeat().inBeats();
            const double z = i + 1 < ts.getNumTimeSigs() ? jmin (beat, ts.getTimeSig (i + 1)->getStartBeat().inBeats()) : beat;
            if (z > a) quarters += (z - a) * 4.0 / jmax (1, ts.getTimeSig (i)->denominator.get());
        }
        return quarters;
    }

    // a loop: `info` says what it is (Warp::analyse). Nothing when it has no tempo of its own
    inline Result loop (const File& f, const Warp::Info& info, const Song& song, const std::atomic<int>& latest, int mine)
    {
        Result r;
        if (info.oneShot || info.bpm <= 0 || info.length <= 0 || info.length > 60.0) return r;
        const double exact = info.length * info.bpm / 60.0, whole = jmax (1.0, std::round (exact));
        const bool isLoop = std::abs (exact - whole) < 0.03 * whole;
        if (! isLoop && ! info.bpmFromName) return r;
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr || rd->sampleRate <= 0) return r;
        const double sr = rd->sampleRate;
        // (2026-12-26, c10-4) a loop goes round over its whole beats: a file a little shorter has silence to the end of the turn
        const int64 full = std::llround ((isLoop ? whole * 60.0 / info.bpm : info.length) * sr);
        const int n = (int) jmin (rd->lengthInSamples, full);
        if (n < 2048) return r;
        AudioBuffer<float> in (2, n); in.clear();
        rd->read (&in, 0, n, 0, true, true);
        if (rd->numChannels < 2) in.copyFrom (1, 0, in, 0, 0, n);
        // the key: as Follow Key counts it (relative majors), only for a sound whose key is clear
        int semis = 0;
        if (info.root >= 0 && info.keyConfidence > 0.6f && song.root >= 0)
        {
            const int a = info.minor ? (info.root + 3) % 12 : info.root, b = song.minor ? (song.root + 3) % 12 : song.root;
            semis = ((b - a) % 12 + 12) % 12; if (semis > 6) semis -= 12;
        }
        const double ratio = song.quarterSec * info.bpm / 60.0;                     // out / in
        if (ratio < 0.25 || ratio > 4.0) return r;
        const int outN = isLoop ? (int) std::llround (whole * song.quarterSec * sr) : (int) std::llround (n * ratio);
        constexpr int block = 512, lead = 8192;
        te::TimeStretcher st;
        st.initialise (sr, block, 2, te::TimeStretcher::signalsmithDefault, {}, false);
        if (! st.isInitialised() || ! st.setSpeedAndPitch ((float) ratio, (float) semis)) return r;
        auto out = std::make_shared<AudioBuffer<float>> (2, outN); out->clear();
        // the loop goes round before its start too, so the end runs into the beginning; a sound that is no loop has silence there
        int64 at = -lead; int skip = st.getPrimeDiscard (lead), done = 0;
        AudioBuffer<float> feed (2, block * 8), got (2, block);
        while (done < outN)
        {
            if (latest != mine) return {};
            const int need = st.getFramesNeeded();
            if (need > feed.getNumSamples()) feed.setSize (2, need);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < need; ++i)
                {
                    const int64 k = isLoop ? (((at + i) % full) + full) % full : at + i;
                    feed.setSample (c, i, k >= 0 && k < n ? in.getSample (c, (int) k) : 0.0f);
                }
            at += need;
            const int made = st.processData (feed.getArrayOfReadPointers(), need, got.getArrayOfWritePointers());
            if (made <= 0) return {};
            const int from = jmin (skip, made); skip -= from;
            const int take = jmin (made - from, outN - done);
            for (int c = 0; c < 2 && take > 0; ++c) out->copyFrom (c, done, got, c, from, take);
            done += jmax (0, take);
        }
        r.audio = out; r.rate = sr; r.beats = isLoop ? whole : 0;
        r.note = "in the song: " + String (60.0 / song.quarterSec, 1) + " BPM" + (semis != 0 ? ", " + String (semis > 0 ? "+" : "") + String (semis) + " st" : String());
        return r;
    }

    // a MIDI file: a plain plucked tone for the notes, the built-in kit for the drums (channel 10); at most a minute.
    // kit: the drums' files (kick, snare, clap, closed hat, open hat), found on the message thread
    inline Result midi (const File& f, const Song& song, const std::array<File, 5>& kit, const std::atomic<int>& latest, int mine)
    {
        Result r;
        MidiFile mf; FileInputStream is (f);
        if (! is.openedOk() || ! mf.readFrom (is) || mf.getTimeFormat() <= 0) return r;
        const double tpq = mf.getTimeFormat();
        MidiMessageSequence tempos; mf.findAllTempoEvents (tempos);
        const double own = tempos.getNumEvents() > 0 ? jlimit (0.1, 4.0, tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote()) : 0.5;
        const double q = song.inTempo ? song.quarterSec : own;
        struct N { double at, len; int pitch; float vel; bool drum; };
        std::vector<N> ns; double end = 0;
        const bool allDrums = f.getFileName().containsIgnoreCase ("drum") || f.getFileName().containsIgnoreCase ("beat");
        for (int t = 0; t < mf.getNumTracks(); ++t)
        {
            MidiMessageSequence s (*mf.getTrack (t)); s.updateMatchedPairs();
            for (auto* ev : s)
            {
                if (! ev->message.isNoteOn()) continue;
                const double a = ev->message.getTimeStamp() / tpq, z = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / tpq : a + 0.25;
                ns.push_back ({ a, jmax (0.05, z - a), ev->message.getNoteNumber(), ev->message.getFloatVelocity(), allDrums || ev->message.getChannel() == 10 });
                end = jmax (end, z);
            }
        }
        if (ns.empty()) return r;
        const double beats = jmax (1.0, std::ceil (end - 0.01));
        const double sr = 44100.0; const int total = (int) (jmin (60.0, beats * q) * sr);
        const bool whole = beats * q <= 60.0;
        auto out = std::make_shared<AudioBuffer<float>> (2, total); out->clear();
        AudioFormatManager fm; fm.registerBasicFormats();
        std::array<AudioBuffer<float>, 5> hits; std::array<double, 5> hitRate {};
        for (size_t i = 0; i < kit.size(); ++i)
            if (std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (kit[i])); rd != nullptr)
            {
                hits[i].setSize (2, (int) jmin (rd->lengthInSamples, (int64) (rd->sampleRate * 2.0))); hits[i].clear();
                rd->read (&hits[i], 0, hits[i].getNumSamples(), 0, true, true); if (rd->numChannels < 2) hits[i].copyFrom (1, 0, hits[i], 0, 0, hits[i].getNumSamples());
                hitRate[i] = rd->sampleRate;
            }
        for (auto& n : ns)
        {
            if (latest != mine) return {};
            const int a = (int) (n.at * q * sr); if (a >= total) continue;
            if (n.drum)
            {
                const size_t h = n.pitch <= 36 ? 0 : n.pitch == 39 ? 2 : n.pitch == 37 || n.pitch == 38 || n.pitch == 40 ? 1 : n.pitch == 46 || n.pitch >= 49 ? 4 : 3;
                if (hitRate[h] <= 0) continue;
                const double step = hitRate[h] / sr; const int len = hits[h].getNumSamples();
                for (int i = a; i < total; ++i)
                {
                    const double p = (i - a) * step; const int j = (int) p; if (j + 1 >= len) break; const float k = (float) (p - j);
                    for (int c = 0; c < 2; ++c) out->addSample (c, i, 0.6f * n.vel * (hits[h].getSample (c, j) * (1.0f - k) + hits[h].getSample (c, j + 1) * k));
                }
                continue;
            }
            const double hz = MidiMessage::getMidiNoteInHertz (n.pitch), w = MathConstants<double>::twoPi * hz / sr, decay = 1.2 + hz / 500.0, held = n.len * q;
            const int z = jmin (total, a + (int) ((held + 0.12) * sr));
            for (int i = a; i < z; ++i)
            {
                const double t = (i - a) / sr;
                double v = 0; for (int h = 1; h <= 5 && hz * h < 16000.0; ++h) v += std::sin (w * h * (i - a)) / (h * h) * std::exp (-t * decay * (0.6 + 0.4 * h));
                const double env = jmin (1.0, t / 0.003) * (t > held ? jmax (0.0, 1.0 - (t - held) / 0.12) : 1.0);
                const float x = (float) (0.22 * n.vel * v * env);
                out->addSample (0, i, x); out->addSample (1, i, x);
            }
        }
        if (const float pk = out->getMagnitude (0, total); pk > 0.8f) out->applyGain (0.8f / pk);
        r.audio = out; r.rate = sr; r.beats = whole ? beats : 0;
        r.note = String (60.0 / q, 1) + " BPM" + (song.inTempo ? " (the song's)" : "") + ", plain sound";
        return r;
    }
}
