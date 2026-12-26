#pragma once
// included from Main.cpp
#include "maxdsp/NoteClean.h"

//==============================================================================
// Audio -> MIDI, done on the computer (no model download):
//  melody : a sung / played line (vocal, bass, lead) -> notes, by pitch tracking (YIN)
//  drums  : a drum loop -> kick (C1), snare (D1), hi-hat (F#1), by hits + their sound
// The notes go into a new MIDI track under the audio, lined up with the clip.
namespace AudioToMidi
{
    struct Note { double start, len; int pitch, vel; };

    // (2026-12-26, midi-29) from a ClipPart on any thread
    inline bool readUsed (const Tools::ClipPart& c, std::vector<float>& out, double& rate)
    {
        AudioBuffer<float> b;
        if (! Tools::readPlain (c, b, rate)) return false;      // (2026-12-26, c3-1: one reader; a time in it is at c.clipAt (c.readFrom() + t) of the clip)
        const int n = b.getNumSamples();
        out.assign ((size_t) n, 0.0f);
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < n; ++i) out[(size_t) i] += b.getSample (ch, i) / (float) b.getNumChannels();
        return true;
    }
    inline bool readUsed (te::WaveAudioClip& c, std::vector<float>& out, double& rate) { return readUsed (Tools::partOf (c), out, rate); }

    // (c3-1) notes in seconds of what readUsed gave -> seconds from the clip's start, where they are heard (speed, trim and stretch markers).
    // read: the part as it was read; now: the clip's part now
    inline void toClipTime (std::vector<Note>& notes, const Tools::ClipPart& read, const Tools::ClipPart& now)
    {
        const double from = read.readFrom();
        for (auto& n : notes)
        {
            const double a = now.clipAt (from + n.start), b = now.clipAt (from + n.start + n.len);
            n.start = a; n.len = b - a;
        }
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
        const auto part = Tools::partOf (c);
        // simple band energies with one-pole filters
        double lastHit = -1.0;
        for (auto h : hits)
        {
            if (lastHit >= 0 && h - lastHit < 0.12) continue;    // the ring of the same hit
            lastHit = h;
            auto s0 = (size_t) (jmax (0.0, part.fileAt (h) - part.readFrom()) * rate), n = (size_t) (0.05 * rate);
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

    //==========================================================================
    // (2026-11-09) Drums by bands: kick (30-120 Hz), snare (its body 150-400 Hz + its noise 1.5-5 kHz) and hi-hat
    // (above 7 kHz) are found each on their own, so a kick and a hi-hat at the same moment are both kept (the old
    // way gave one note per hit). A hit is a rise in any band; each band then says whether it is its instrument:
    // loud enough for that band (within thrDb of its loud hits) and rising right there (not a tail from before).
    // Velocity follows the band's level. Measured on test loops: see docs/audio_to_midi.md.
    inline std::vector<Note> drumsByBands (const std::vector<float>& a, double rate, float thrDb = -9.0f)
    {
        std::vector<Note> out;
        if (a.empty() || rate <= 0) return out;
        const int hop = jmax (1, (int) (rate * 0.005));
        auto envelope = [&] (std::initializer_list<juce::dsp::IIR::Coefficients<float>::Ptr> chain)
        {
            std::vector<juce::dsp::IIR::Filter<float>> f;
            for (auto& c : chain) { f.emplace_back(); f.back().coefficients = c; }
            const size_t nFrames = a.size() / (size_t) hop + 1;
            std::vector<float> e (nFrames, 0.0f);
            double acc = 0; int n = 0; size_t frame = 0;
            for (size_t i = 0; i < a.size(); ++i)
            {
                float v = a[i];
                for (auto& x : f) v = x.processSample (v);
                acc += (double) v * v;
                if (++n == hop) { e[frame++] = (float) std::sqrt (acc / n); acc = 0; n = 0; }
            }
            // a 10 ms window, centred
            std::vector<float> s (nFrames, 0.0f);
            for (size_t i = 0; i < nFrames; ++i) s[i] = std::sqrt (0.5f * (e[i] * e[i] + (i + 1 < nFrames ? e[i + 1] * e[i + 1] : 0.0f)));
            return s;
        };
        using C = juce::dsp::IIR::Coefficients<float>;
        const auto r = rate;
        auto low   = envelope ({ C::makeHighPass (r, 30.0f), C::makeHighPass (r, 30.0f), C::makeLowPass (r, 120.0f), C::makeLowPass (r, 120.0f) });
        auto body  = envelope ({ C::makeHighPass (r, 150.0f), C::makeHighPass (r, 150.0f), C::makeLowPass (r, 400.0f), C::makeLowPass (r, 400.0f) });
        auto noise = envelope ({ C::makeHighPass (r, 1500.0f), C::makeHighPass (r, 1500.0f), C::makeLowPass (r, 5000.0f), C::makeLowPass (r, 5000.0f) });
        auto high  = envelope ({ C::makeHighPass (r, 7000.0f), C::makeHighPass (r, 7000.0f) });
        const size_t T = low.size();
        auto dB = [] (float v) { return 20.0f * std::log10 (v + 1.0e-5f); };
        // candidates: the summed rise of every band over 10 ms
        std::vector<float> rise (T, 0.0f);
        for (auto* e : { &low, &body, &noise, &high })
            for (size_t i = 2; i < T; ++i) rise[i] += jmax (0.0f, dB ((*e)[i]) - dB ((*e)[i - 2]));
        std::vector<float> sorted (rise); std::nth_element (sorted.begin(), sorted.begin() + (long) T / 2, sorted.end());
        const float median = sorted[T / 2];
        double mean = 0, sq = 0; for (auto v : rise) { mean += v; sq += (double) v * v; }
        mean /= (double) T; const float sd = (float) std::sqrt (jmax (0.0, sq / (double) T - mean * mean));
        const float thr = median + 2.0f * sd;
        std::vector<size_t> cand;
        long last = -99;
        for (size_t i = 1; i + 1 < T; ++i)
            if (rise[i] > thr && rise[i] >= rise[i - 1] && rise[i] >= rise[i + 1] && (long) i - last >= 8) { cand.push_back (i); last = (long) i; }
        if (cand.empty()) return out;
        auto peakAfter = [&] (const std::vector<float>& e, size_t i) { float m = 0; for (size_t k = i; k < std::min (T, i + 10); ++k) m = jmax (m, e[k]); return m; };
        auto relTo95 = [&] (const std::vector<float>& e)
        {
            std::vector<float> pk; for (auto i : cand) pk.push_back (peakAfter (e, i));
            auto s = pk; std::sort (s.begin(), s.end());
            const float ref = jmax (1.0e-9f, s[(size_t) std::min ((double) s.size() - 1, std::floor (0.95 * (double) (s.size() - 1)))]);
            std::vector<float> rel; for (auto v : pk) rel.push_back (20.0f * std::log10 (jmax (1.0e-9f, v) / ref));
            return rel;
        };
        auto rLow = relTo95 (low), rBody = relTo95 (body), rNoise = relTo95 (noise), rHigh = relTo95 (high);
        auto bandRise = [&] (const std::vector<float>& e, size_t i) { return dB (e[std::min (T - 1, i + 3)]) - dB (e[i >= 2 ? i - 2 : 0]); };
        auto vel = [] (float rel) { return jlimit (30, 127, (int) std::lround (100.0f + 3.0f * rel)); };
        for (size_t n = 0; n < cand.size(); ++n)
        {
            const size_t i = cand[n];
            const double t = (double) i * hop / rate;
            if (rLow[n] > thrDb && bandRise (low, i) > 6.0f) out.push_back ({ t, 0.1, 36, vel (rLow[n]) });
            if (rNoise[n] > thrDb && rBody[n] > thrDb - 6.0f && bandRise (noise, i) > 6.0f) out.push_back ({ t, 0.1, 38, vel (rNoise[n]) });
            if (rHigh[n] > thrDb - 3.0f && bandRise (high, i) > 5.0f) out.push_back ({ t, 0.1, 42, vel (rHigh[n]) });
        }
        return out;
    }

    //==========================================================================
    // (2026-11-09) A pitched note's velocity from the audio: the level of its fundamental just after it starts (the
    // loudest of 12 windows of ~85 ms, 5 ms apart, Hann, Goertzel), scaled over the clip's notes (5th..95th percentile
    // -> 35..120). The model's own amplitude followed the real velocity poorly (measured: r = 0.17 piano, 0.16 bass;
    // this: r = 0.83, 0.95 on the test files).
    template <typename N> inline void velocitiesFromAudio (std::vector<N>& notes, const std::vector<float>& a, double rate)
    {
        if (notes.empty() || a.empty() || rate <= 0) return;
        int win = 1; while (win < (int) (rate * 0.085)) win <<= 1;
        const int step = jmax (1, (int) (rate * 0.005));
        std::vector<float> hann ((size_t) win);
        for (int i = 0; i < win; ++i) hann[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * (float) i / (float) (win - 1));
        std::vector<float> lev (notes.size(), -200.0f);
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const double f0 = 440.0 * std::pow (2.0, (notes[k].pitch - 69) / 12.0);
            if (f0 >= rate * 0.45) continue;
            const double w = MathConstants<double>::twoPi * f0 / rate, cw = 2.0 * std::cos (w);
            const auto s0 = (size_t) jmax (0.0, notes[k].start * rate - step);
            float best = 0;
            for (int j = 0; j < 12; ++j)
            {
                const size_t b = s0 + (size_t) (j * step);
                if (b + (size_t) win > a.size()) break;
                double q1 = 0, q2 = 0;
                for (int i = 0; i < win; ++i) { const double q0 = cw * q1 - q2 + hann[(size_t) i] * a[b + (size_t) i]; q2 = q1; q1 = q0; }
                best = jmax (best, (float) std::sqrt (jmax (0.0, q1 * q1 + q2 * q2 - cw * q1 * q2)));
            }
            lev[k] = 20.0f * std::log10 (best + 1.0e-9f);
        }
        std::vector<float> s; for (auto v : lev) if (v > -199.0f) s.push_back (v);
        if (s.size() < 2) return;
        std::sort (s.begin(), s.end());
        const float lo = s[(size_t) (0.05 * (double) (s.size() - 1))], hi = s[(size_t) (0.95 * (double) (s.size() - 1))];
        const float span = jmax (3.0f, hi - lo);
        for (size_t k = 0; k < notes.size(); ++k)
            if (lev[k] > -199.0f) notes[k].vel = jlimit (1, 127, (int) std::lround (35.0f + 85.0f * (lev[k] - lo) / span));
    }

    // puts the notes into a MIDI clip on a new track right under the audio track
    // (2026-11-27) the clean-up after a conversion (maxdsp/NoteClean.h), by the settings "Audio to MIDI"; `clipStartSec` is where the
    // clip starts in the project (the grid is the project's, not the clip's); keyRoot -1 = no key; mono: a melody
    inline std::vector<Note> cleanNotes (const std::vector<Note>& in, double clipStartSec, double bpm, int keyRoot, bool keyMinor, bool mono,
                                         maxdsp::notes::Report* rep = nullptr, te::TempoSequence* ts = nullptr)
    {
        if (! Prefs::S().getBool ("a2m.clean") || in.empty()) return in;
        maxdsp::notes::Options o;
        o.minLen = Prefs::S().getDouble ("a2m.minLenMs") / 1000.0;
        o.mono = mono;
        if (Prefs::S().getBool ("a2m.snapKey") && keyRoot >= 0) { o.keyRoot = keyRoot; o.keyMinor = keyMinor; }
        const int q = (int) Prefs::S().get ("a2m.quantize");
        if (q > 0 && bpm > 0)
        {
            o.useGrid = true; o.bpm = bpm; o.grid.gridBeats = q == 1 ? 1.0 : q == 2 ? 0.5 : q == 3 ? 0.25 : 0.125; o.grid.strength = 1.0;
            // (2026-12-26, c3-4) in the song's tempo map, from the bar lines: in 7/8 the notes went beside the grid
            if (ts != nullptr)
                o.lineAt = [ts, g = o.grid] (double sec)
                {
                    const double b = ts->toBeats (te::TimePosition::fromSeconds (sec)).inBeats();
                    return ts->toTime (te::BeatPosition::fromBeats (Tools::inBar (g, *ts, b, 1.0).lineFor (b))).inSeconds();
                };
        }
        std::vector<maxdsp::notes::Note> v;
        for (auto& n : in) v.push_back ({ n.start + clipStartSec, n.len, n.pitch, n.vel });
        auto out = maxdsp::notes::clean (std::move (v), o, rep);
        std::vector<Note> back;
        for (auto& n : out) back.push_back ({ jmax (0.0, n.start - clipStartSec), n.len, n.pitch, n.vel });
        return back;
    }

    // onto: a track that is there already (the next clip of the same stem); none: a new one
    inline te::MidiClip* toTrack (Project& project, te::WaveAudioClip& c, const std::vector<Note>& notes, bool isDrums, te::EditItemID onto = {})
    {
        auto& edit = project.getEdit();
        auto src = dynamic_cast<te::AudioTrack*> (c.getTrack());
        if (src == nullptr || notes.empty()) return nullptr;
        edit.getUndoManager().beginNewTransaction ("Audio to MIDI");
        te::AudioTrack::Ptr t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (edit, onto));
        if (t == nullptr)
        {
            t = edit.insertNewAudioTrack (te::TrackInsertPoint (*src, false), nullptr);
            if (t == nullptr) return nullptr;
            t->setName (c.getName() + (isDrums ? " (drums MIDI)" : " (MIDI)"));
            t->setColour (src->getColour());
            t->state.setProperty ("maxKind", "instrument", nullptr);
        }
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
