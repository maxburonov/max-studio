#pragma once
// included from Main.cpp

//==============================================================================
// Audio -> MIDI, done on the computer (no model download):
//  melody : a sung / played line (vocal, bass, lead) -> notes, by pitch tracking (YIN)
//  drums  : a drum loop -> kick (C1), snare (D1), hi-hat (F#1), by hits + their sound
// The notes go into a new MIDI track under the audio, lined up with the clip.
namespace AudioToMidi
{
    struct Note { double start, len; int pitch, vel; };

    inline bool readUsed (te::WaveAudioClip& c, std::vector<float>& out, double& rate)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (c.getOriginalFile()));
        if (r == nullptr) return false;
        rate = r->sampleRate;
        auto speed = jmax (0.001, c.getSpeedRatio());
        auto s0 = (int64) (c.getPosition().getOffset().inSeconds() * speed * rate);
        auto n = jmin ((int64) (c.getPosition().getLength().inSeconds() * speed * rate), r->lengthInSamples - s0);
        if (n <= 0) return false;
        AudioBuffer<float> b ((int) r->numChannels, (int) n);
        r->read (&b, 0, (int) n, s0, true, true);
        out.assign ((size_t) n, 0.0f);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < (int) n; ++i) out[(size_t) i] += b.getSample (ch, i) / (float) b.getNumChannels();
        return true;
    }

    // YIN pitch for one frame; returns Hz (0 = unvoiced) and a confidence 0..1
    inline float yin (const float* x, int N, double rate, float& conf)
    {
        const int tauMax = N / 2;
        std::vector<float> d ((size_t) tauMax, 0.0f);
        for (int tau = 1; tau < tauMax; ++tau)
        {
            float s = 0;
            for (int i = 0; i < tauMax; ++i) { auto v = x[i] - x[i + tau]; s += v * v; }
            d[(size_t) tau] = s;
        }
        float run = 0; d[0] = 1;
        for (int tau = 1; tau < tauMax; ++tau) { run += d[(size_t) tau]; d[(size_t) tau] = d[(size_t) tau] * (float) tau / jmax (1.0e-9f, run); }
        const int minTau = (int) (rate / 1200.0), maxTau = jmin (tauMax - 1, (int) (rate / 50.0));
        for (int tau = jmax (2, minTau); tau < maxTau; ++tau)
            if (d[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < maxTau && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau;
                // parabolic refinement
                auto a = d[(size_t) tau - 1], b = d[(size_t) tau], c = d[(size_t) tau + 1];
                auto den = (a + c - 2 * b);
                auto t = (float) tau + (std::abs (den) > 1.0e-9f ? 0.5f * (a - c) / den : 0.0f);
                conf = 1.0f - b;
                return (float) (rate / t);
            }
        conf = 0; return 0;
    }

    inline std::vector<Note> melody (const std::vector<float>& a, double rate)
    {
        const int N = 2048, hop = 256;
        const double hopSec = hop / rate;
        struct F { int midi; float rms; };
        std::vector<F> frames;
        float peak = 1.0e-6f;
        for (size_t s = 0; s + N < a.size(); s += hop)
        {
            float rms = 0; for (int i = 0; i < N; ++i) rms += a[s + (size_t) i] * a[s + (size_t) i];
            rms = std::sqrt (rms / N); peak = jmax (peak, rms);
            float conf = 0; auto hz = yin (a.data() + s, N, rate, conf);
            frames.push_back ({ hz > 0 && conf > 0.8f ? (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0)) : -1, rms });
        }
        // quiet frames are silence
        for (auto& f : frames) if (f.rms < peak * 0.03f) f.midi = -1;
        // median-ish smoothing: a lone different frame takes its neighbours' pitch
        for (size_t i = 1; i + 1 < frames.size(); ++i)
            if (frames[i - 1].midi == frames[i + 1].midi && frames[i].midi != frames[i - 1].midi) frames[i].midi = frames[i - 1].midi;
        std::vector<Note> out;
        size_t i = 0;
        while (i < frames.size())
        {
            if (frames[i].midi < 0) { ++i; continue; }
            auto j = i; float mx = 0;
            while (j < frames.size() && frames[j].midi == frames[i].midi) { mx = jmax (mx, frames[j].rms); ++j; }
            auto len = (double) (j - i) * hopSec;
            if (len >= 0.06 && frames[i].midi > 20 && frames[i].midi < 110)
                out.push_back ({ (double) i * hopSec, len, frames[i].midi, jlimit (30, 127, (int) (40 + 87 * mx / peak)) });
            i = j;
        }
        return out;
    }

    inline std::vector<Note> drums (te::WaveAudioClip& c, const std::vector<float>& a, double rate)
    {
        std::vector<Note> out;
        auto hits = Tools::clipTransients (c, 0.55f);
        auto speed = jmax (0.001, c.getSpeedRatio());
        // simple band energies with one-pole filters
        double lastHit = -1.0;
        for (auto h : hits)
        {
            if (lastHit >= 0 && h - lastHit < 0.12) continue;    // the ring of the same hit
            lastHit = h;
            auto s0 = (size_t) (h * speed * rate), n = (size_t) (0.05 * rate);
            if (s0 + n >= a.size()) continue;
            double low = 0, high = 0, all = 0, lp = 0, hp = 0, prev = 0;
            auto aL = (float) std::exp (-2.0 * MathConstants<double>::pi * 150.0 / rate);
            auto aH = (float) std::exp (-2.0 * MathConstants<double>::pi * 5000.0 / rate);
            for (size_t i = 0; i < n; ++i)
            {
                auto x = a[s0 + i];
                lp = aL * lp + (1 - aL) * x;
                hp = aH * (hp + x - prev); prev = x;
                low += lp * lp; high += hp * hp; all += (double) x * x;
            }
            if (all <= 1.0e-9) continue;
            auto lowR = low / all, highR = high / all;
            int pitch = lowR > 0.45 ? 36 : (highR > 0.35 ? 42 : 38);       // kick / hat / snare
            auto vel = jlimit (40, 127, (int) (60 + 400 * std::sqrt (all / (double) n)));
            out.push_back ({ h, 0.1, pitch, vel });
        }
        return out;
    }

    // puts the notes into a MIDI clip on a new track right under the audio track
    inline te::MidiClip* toTrack (Project& project, te::WaveAudioClip& c, const std::vector<Note>& notes, bool isDrums)
    {
        auto& edit = project.getEdit();
        auto src = dynamic_cast<te::AudioTrack*> (c.getTrack());
        if (src == nullptr || notes.empty()) return nullptr;
        edit.getUndoManager().beginNewTransaction ("Audio to MIDI");
        auto t = edit.insertNewAudioTrack (te::TrackInsertPoint (*src, false), nullptr);
        t->setName (c.getName() + (isDrums ? " (drums MIDI)" : " (MIDI)"));
        t->setColour (src->getColour());
        t->state.setProperty ("maxKind", "instrument", nullptr);
        auto& ts = edit.tempoSequence;
        auto start = c.getPosition().getStart(), end = c.getPosition().getEnd();
        auto mc = t->insertMIDIClip (c.getName() + " MIDI", { start, end }, nullptr);
        if (mc == nullptr) return nullptr;
        auto startBeat = ts.toBeats (start).inBeats();
        auto& seq = mc->getSequence();
        for (auto& n : notes)
        {
            auto b0 = ts.toBeats (start + te::TimeDuration::fromSeconds (n.start)).inBeats() - startBeat;
            auto b1 = ts.toBeats (start + te::TimeDuration::fromSeconds (n.start + n.len)).inBeats() - startBeat;
            seq.addNote (n.pitch, te::BeatPosition::fromBeats (b0), te::BeatDuration::fromBeats (jmax (0.05, b1 - b0)), n.vel, 0, nullptr);
        }
        project.selectTrack (t.get());
        project.routeMidiTo (t.get());
        return mc.get();
    }
}
