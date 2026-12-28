#pragma once
#include <mutex>
// included from Arrange.h (after ChordTrack.h)

//==============================================================================
// Warp: reads a sample's tempo and key, and makes it follow the project:
//  - tempo  : auto-tempo (stretched to the project tempo, follows tempo changes)
//  - key    : transposed to the project key (relative major/minor understood)
//  - chords : cut at each chord of the chord track, each part transposed to the chord root
//  - grid   : warp markers on the transients, moved onto the grid (no cuts)
namespace Warp
{
    struct Info
    {
        double bpm = 0, length = 0, beats = 0;
        bool bpmFromName = false, saysBpm = false, oneShot = false;
        int root = -1;            // 0..11
        bool minor = false;
        float keyConfidence = 0;  // Pearson correlation of the best key profile
        float bpmSure = 0;        // (2026-12-26, ideas-B) how plainly the hits repeat at the tempo heard (1: exactly) ...
        double bpmHeard = 0;      // ... and that tempo measured over 16 and 32 beats (`bpm` is good to about half a BPM), only told, not used
    };

    inline const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    inline String keyName (int root, bool minor) { return root < 0 ? String ("?") : String (names[root % 12]) + (minor ? "m" : ""); }

    // "Cm", "F#", "Bb", "A#m" -> root / minor
    inline bool parseKey (const String& k, int& root, bool& minor)
    {
        root = -1; minor = false;
        if (k.isEmpty()) return false;
        auto rootLen = k.length() > 1 && (k[1] == '#' || k[1] == 'b') ? 2 : 1;
        auto r = k.substring (0, rootLen);
        const char* alt[] = { "C", "Db", "D", "D#", "E", "F", "Gb", "G", "G#", "A", "A#", "B" };
        for (int i = 0; i < 12; ++i) if (r == names[i] || r == alt[i]) root = i;
        auto q = k.substring (rootLen);
        minor = q.startsWith ("m") && ! q.startsWith ("maj");
        return root >= 0;
    }

    inline int wrap6 (int st) { st %= 12; if (st > 6) st -= 12; if (st < -5) st += 12; return st; }

    //==============================================================================
    inline bool readMono (te::Engine& engine, const File& f, std::vector<float>& out, double& rate, double maxSeconds = 90.0)
    {
        std::unique_ptr<AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
        if (reader == nullptr) return false;
        rate = reader->sampleRate;
        auto len = (int) std::min<int64> (reader->lengthInSamples, (int64) (rate * maxSeconds));
        if (len <= 0) return false;
        AudioBuffer<float> buf ((int) jmax (1u, reader->numChannels), len);
        reader->read (&buf, 0, len, 0, true, true);
        out.assign ((size_t) len, 0.0f);
        auto g = 1.0f / (float) buf.getNumChannels();
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
        {
            auto* d = buf.getReadPointer (ch);
            for (int i = 0; i < len; ++i) out[(size_t) i] += d[i] * g;
        }
        return true;
    }

    // onset strength (log-energy flux), hop = 512
    inline std::vector<float> onsetEnvelope (const std::vector<float>& a, int hop)
    {
        std::vector<float> env, flux;
        for (size_t s = 0; s + (size_t) hop <= a.size(); s += (size_t) hop)
        {
            double e = 0;
            for (int i = 0; i < hop; ++i) e += a[s + (size_t) i] * a[s + (size_t) i];
            env.push_back ((float) std::log10 (1.0e-9 + e / hop));
        }
        flux.assign (env.size(), 0.0f);
        for (size_t i = 1; i < env.size(); ++i) flux[i] = jmax (0.0f, env[i] - env[i - 1]);
        // remove the local mean so steady parts don't count
        std::vector<float> out (flux.size(), 0.0f);
        const int w = 8;
        for (size_t i = 0; i < flux.size(); ++i)
        {
            float m = 0; int n = 0;
            for (int k = -w; k <= w; ++k)
                if (auto j = (int) i + k; j >= 0 && j < (int) flux.size()) { m += flux[(size_t) j]; ++n; }
            out[i] = jmax (0.0f, flux[i] - m / (float) jmax (1, n));
        }
        return out;
    }

    inline double estimateBpm (const std::vector<float>& a, double rate, double length)
    {
        const int hop = 512;
        auto env = onsetEnvelope (a, hop);
        if (env.size() < 64) return 0;
        const double fps = rate / hop;
        auto ac = [&] (double lag)
        {
            auto l0 = (int) lag; auto fr = (float) (lag - l0);
            double s = 0;
            for (size_t i = 0; i + (size_t) l0 + 1 < env.size(); ++i)
                s += env[i] * (env[i + (size_t) l0] * (1.0f - fr) + env[i + (size_t) l0 + 1] * fr);
            return s / (double) (env.size() - (size_t) l0);
        };
        double best = 0, bestBpm = 0;
        for (double bpm = 60.0; bpm <= 200.0; bpm += 0.25)
        {
            auto lag = 60.0 * fps / bpm;
            // beat + its double and half (comb), weighted toward 80..160
            auto score = ac (lag) + 0.5 * ac (lag * 2.0) + 0.25 * ac (lag * 4.0);
            auto w = std::exp (-0.5 * std::pow (std::log2 (bpm / 118.0) / 0.9, 2.0));
            score *= w;
            if (score > best) { best = score; bestBpm = bpm; }
        }
        if (bestBpm <= 0) return 0;
        // a loop: its length is a whole number of bars -> exact tempo
        for (int beats : { 4, 8, 16, 32, 64 })
        {
            auto b = beats * 60.0 / length;
            for (auto cand : { bestBpm, bestBpm * 2.0, bestBpm * 0.5 })
                if (b >= 70.0 && b <= 185.0 && std::abs (b - cand) / cand < 0.05) return b;
        }
        return std::round (bestBpm * 2.0) / 2.0;
    }

    // (2026-12-26, ideas-B) the hits compared with themselves one, two and four beats later: near 1 for drums and loops, near 0 for a pad, a voice, noise
    constexpr float plainTempo = 0.35f;
    inline float tempoStrength (const std::vector<float>& a, double rate, double bpm, double& heard)
    {
        heard = bpm;
        const auto env = onsetEnvelope (a, 512);
        if (env.size() < 64 || bpm <= 0) return 0;
        // (a chord held long beats evenly too: without real hits - 3 dB louder within 40 ms, at a loud place - one in two seconds at least, there is
        // no tempo to tell)
        std::vector<float> level (env.size() / 4, 0.0f);
        for (size_t i = 0; i < level.size(); ++i) { for (size_t k = i * 2048; k < (i + 1) * 2048 && k < a.size(); ++k) level[i] += a[k] * a[k]; level[i] = std::sqrt (level[i]); }
        const float loud = 0.25f * *std::max_element (level.begin(), level.end());
        int hits = 0;
        for (size_t i = 1; i < level.size(); ++i) if (level[i] >= loud && level[i] > 1.41f * level[i - 1]) ++hits;
        if (hits * 2.0 < (double) a.size() / rate) return 0;
        auto at = [&] (double lag)
        {
            double best = 0;
            for (int l = jmax (1, (int) lag - 1); l <= (int) lag + 2; ++l)
            {
                double s = 0, p = 0, q = 0;
                for (size_t i = 0; i + (size_t) l < env.size(); ++i) { s += env[i] * env[i + (size_t) l]; p += env[i] * env[i]; q += env[i + (size_t) l] * env[i + (size_t) l]; }
                if (p > 0 && q > 0) best = jmax (best, s / std::sqrt (p * q));
            }
            return best;
        };
        const double lag = 60.0 * rate / 512.0 / bpm;
        double best = -1;
        for (int k = -10; k <= 10; ++k)
        {
            const double b = bpm + k * 0.1;
            double s = 0;
            for (double beats : { 16.0, 32.0 })
            {
                const double l = beats * 60.0 * rate / 512.0 / b; const size_t l0 = (size_t) l; const float fr = (float) (l - (double) l0);
                if (l0 + 1 >= env.size() / 2) continue;
                double x = 0; for (size_t i = 0; i + l0 + 1 < env.size(); ++i) x += env[i] * (env[i + l0] * (1.0f - fr) + env[i + l0 + 1] * fr);
                s += x / (double) (env.size() - l0);
            }
            if (s > best + 1.0e-12 && s > 0) { best = s; heard = b; }
        }
        if (std::abs (heard - std::round (heard)) < 0.25) heard = std::round (heard);
        return (float) ((at (lag) + at (lag * 2.0) + at (lag * 4.0)) / 3.0);
    }

    // Krumhansl-Kessler key profiles
    inline void estimateKey (const std::vector<float>& a, double rate, Info& info)
    {
        constexpr int order = 13, N = 1 << order;
        dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), data ((size_t) N * 2);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (N - 1));
        std::array<double, 12> chroma {};
        for (size_t s = 0; s + (size_t) N <= a.size(); s += (size_t) N / 2)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < N; ++i) data[(size_t) i] = a[s + (size_t) i] * win[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (data.data());
            for (int k = 1; k < N / 2; ++k)
            {
                auto f = k * rate / N;
                if (f < 55.0 || f > 2000.0) continue;
                auto pc = ((int) std::round (69.0 + 12.0 * std::log2 (f / 440.0)) % 12 + 12) % 12;
                chroma[(size_t) pc] += std::sqrt (data[(size_t) k]);
            }
        }
        const double maj[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        const double mnr[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        auto corr = [&] (const double* prof, int root)
        {
            double mx = 0, my = 0;
            for (int i = 0; i < 12; ++i) { mx += chroma[(size_t) ((i + root) % 12)]; my += prof[i]; }
            mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                auto x = chroma[(size_t) ((i + root) % 12)] - mx, y = prof[i] - my;
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            return sxx > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
        };
        double best = -2;
        for (int r = 0; r < 12; ++r)
            for (int q = 0; q < 2; ++q)
                if (auto c = corr (q == 0 ? maj : mnr, r); c > best) { best = c; info.root = r; info.minor = q == 1; }
        info.keyConfidence = (float) best;
    }

    // key / tempo written in the file name win ("Loop_92bpm_Am.wav")
    inline void fromName (const String& name, Info& info)
    {
        // (2026-12-26, dsp-24: a bare number is a tempo only for a loop - "Lead Vox 102" was stretched; `info.length` is known here)
        if (const double b = Tools::tempoInName (name, info.length, info.saysBpm); b > 0) { info.bpm = b; info.bpmFromName = true; }
        auto tokens = StringArray::fromTokens (name.replace ("bpm", " bpm ", true).replace ("BPM", " bpm "), " _-.()[]", {});
        for (int i = 0; i < tokens.size(); ++i)
        {
            auto t = tokens[i];
            int r; bool m;
            auto next = tokens[i + 1].toLowerCase();
            bool spelledOut = next == "maj" || next == "major" || next == "min" || next == "minor";
            auto tt = spelledOut ? t + (next.startsWith ("min") ? "m" : "") : t;
            bool looksLikeKey = t.length() >= 1 && t.length() <= 3 && CharacterFunctions::isUpperCase (t[0])
                                && (spelledOut || (t.length() >= 2 && (t[1] == '#' || t[1] == 'b' || t.substring (1) == "m" || t.substring (2) == "m")));
            if (looksLikeKey && parseKey (tt, r, m))
            { info.root = r; info.minor = m; info.keyConfidence = 1.0f; }
        }
    }

    struct Analysed { std::map<String, Info> cache; std::mutex lock; };
    inline Analysed& analysed() { static Analysed a; return a; }
    // (2026-12-24) what is known already, without reading the file (for menus and panels on the window's thread)
    inline bool known (const File& f, Info& out)
    {
        auto& [cache, lock] = analysed();
        std::lock_guard<std::mutex> g (lock);
        auto it = cache.find (f.getFullPathName() + String (f.getLastModificationTime().toMilliseconds()));
        if (it == cache.end()) return false;
        out = it->second; return true;
    }

    inline Info analyse (te::Engine& engine, const File& f)
    {
        auto& [cache, lock] = analysed();       // (2026-12-22) a dropped file is analysed on a background thread now
        auto key = f.getFullPathName() + String (f.getLastModificationTime().toMilliseconds());
        { std::lock_guard<std::mutex> g (lock); if (auto it = cache.find (key); it != cache.end()) return it->second; }

        Info info;
        std::vector<float> a; double rate = 0;
        if (readMono (engine, f, a, rate))
        {
            info.length = te::AudioFile (engine, f).getLength();
            info.oneShot = info.length < 1.2;
            fromName (f.getFileNameWithoutExtension(), info);
            if (! info.bpmFromName && ! info.oneShot) { info.bpm = estimateBpm (a, rate, info.length); info.bpmSure = tempoStrength (a, rate, info.bpm, info.bpmHeard); }
            if (info.keyConfidence < 1.0f) estimateKey (a, rate, info);
            if (info.bpm > 0) info.beats = std::round (info.length * info.bpm / 60.0 * 4.0) / 4.0;
        }
        { std::lock_guard<std::mutex> g (lock); cache[key] = info; }
        return info;
    }

    // (2026-12-26, ui-10) `fn` for each clip with what its file is. All known: now, inside the caller's undo step. Else the files are read
    // on a background thread first, and it is one step of its own then (ids, not pointers: the clips may be gone by then)
    inline void withInfo (te::Edit& edit, const Array<te::WaveAudioClip*>& clips, const String& undoName, std::function<void (te::WaveAudioClip&, const Info&)> fn)
    {
        bool all = true;
        Info x;
        std::vector<te::EditItemID> ids; std::vector<File> files;
        for (auto* c : clips) { ids.push_back (c->itemID); files.push_back (c->getOriginalFile()); all = all && known (files.back(), x); }
        auto& engine = edit.engine;
        auto apply = [ids, fn, weak = te::makeSafeRef (edit)]
        {
            te::Edit* e = weak.get();
            if (e == nullptr) return;
            for (auto& id : ids)
                if (auto* c = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (*e, id))) fn (*c, analyse (e->engine, c->getOriginalFile()));
        };
        if (all || ! Tools::background()) { apply(); return; }
        Tools::background() ("Listening to " + (files.size() == 1 ? files[0].getFileName() : String ((int) files.size()) + " files"),
                             [files, &engine] { for (auto& f : files) analyse (engine, f); },
                             [apply, undoName, weak = te::makeSafeRef (edit)] { if (te::Edit* e = weak.get()) { e->getUndoManager().beginNewTransaction (undoName); apply(); } });
    }

    // the clip does not follow the key and the chords any more
    inline void dropKey (te::WaveAudioClip& c)
    {
        auto* um = &c.edit.getUndoManager();
        if (c.state.hasProperty ("maxSampleKey")) { c.setPitchChange (0.0f); c.state.removeProperty ("maxSampleKey", um); }
        c.state.removeProperty ("maxFollowChords", um);
    }

    //==============================================================================
    inline bool followTempo (te::WaveAudioClip& c, const Info& info)
    {
        if (! (info.bpm > 0) || ! std::isfinite (info.bpm) || info.oneShot) return false;      // (never a NaN tempo into a clip)
        auto& edit = c.edit;
        auto& ts = edit.tempoSequence;
        te::AudioFile af (edit.engine, c.getOriginalFile());
        const double rateBefore = Tools::fileRate (c);
        auto li = c.getLoopInfo();
        li.setBpm (info.bpm, af.getInfo());
        // (2026-12-26, c2-1) the file is read in the song's note: a loop marked 4/4, or put in before the signature was changed, ran twice as fast in 6/8
        li.setDenominator (jmax (1, ts.getTimeSigAt (c.getPosition().getStart()).denominator.get()));
        c.setLoopInfo (li);
        if (c.getTimeStretchMode() == te::TimeStretcher::disabled)
            c.setTimeStretchMode (StretchModes::preferredFor (c));
        const double fileAt = c.getPosition().getOffset().inSeconds() * rateBefore;       // where in the file the clip starts
        auto start = c.getPosition().getStart();
        auto startBeat = ts.toBeats (start);
        auto visibleSourceSec = c.getPosition().getLength().inSeconds() * rateBefore;
        // (2026-12-24) the engine's beat follows the time signature (in 6/8 an eighth), the bpm counts quarters
        auto beats = jmax (0.25, visibleSourceSec * info.bpm / 60.0 * ts.getTimeSigAt (start).denominator.get() / 4.0);
        c.setAutoTempo (true);
        auto end = ts.toTime (startBeat + te::BeatDuration::fromBeats (beats));
        c.setPosition ({ { start, end }, te::TimeDuration::fromSeconds (fileAt / Tools::fileRate (c)) });      // (a clip trimmed at its start keeps its place in the file)
        c.state.setProperty ("maxSampleBpm", info.bpm, &c.edit.getUndoManager());
        return true;
    }

    inline int projectKeyShift (te::Edit& edit, const Info& info)
    {
        int pr; bool pm;
        if (info.root < 0 || ! parseKey (edit.state.getProperty ("maxKey", {}).toString(), pr, pm)) return 0;
        // compare as relative majors (Am == C)
        auto sMaj = info.minor ? (info.root + 3) % 12 : info.root;
        auto pMaj = pm ? (pr + 3) % 12 : pr;
        return wrap6 (pMaj - sMaj);
    }

    inline bool followKey (te::WaveAudioClip& c, const Info& info)
    {
        if (info.root < 0) return false;
        int pr; bool pm;
        if (! parseKey (c.edit.state.getProperty ("maxKey", {}).toString(), pr, pm)) return false;
        if (c.getTimeStretchMode() == te::TimeStretcher::disabled)
            c.setTimeStretchMode (StretchModes::preferredFor (c));
        c.setAutoPitch (false);
        c.setPitchChange ((float) projectKeyShift (c.edit, info));
        c.state.setProperty ("maxSampleKey", keyName (info.root, info.minor), &c.edit.getUndoManager());
        return true;
    }

    // What a stretch of the sample itself plays: the root of the triad (major or minor) its notes make, the low
    // notes counted three times (a bass line names its chord by its lowest notes). conf = how much better the best
    // triad fits than the average one (0..1). Used when a loop has chord changes of its own (a bass playing
    // Am - F - C - G): each part is moved from what it plays to what the song plays there.
    struct Harmony { int root = -1; bool minor = false; float conf = 0; };
    inline Harmony harmonyOf (const std::vector<float>& a, double rate, double t0, double t1)
    {
        Harmony h;
        if (rate <= 0) return h;
        // a long window: semitones down at 40-100 Hz are only 2-6 Hz apart
        const int order = rate > 60000 ? 15 : 14, N = 1 << order;
        const auto s0 = (size_t) jmax (0.0, t0 * rate), s1 = (size_t) jmin ((double) a.size(), t1 * rate);
        if (s1 <= s0 + 256) return h;
        dsp::FFT fft (order);
        std::vector<float> data ((size_t) N * 2);
        std::array<double, 12> chroma {};
        std::array<double, 128> lowest {};   // the lowest clear note of each frame, by MIDI note
        double lowestTotal = 0, lowEnergy = 0, allEnergy = 0;
        const int hop = jmax (256, (int) ((s1 - s0) / 16));
        for (size_t s = s0; s < s1; s += (size_t) jmin (hop, N / 4))
        {
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < N && s + (size_t) i < s1; ++i)
                data[(size_t) i] = a[s + (size_t) i] * (0.5f - 0.5f * std::cos (MathConstants<float>::twoPi * i / (N - 1)));
            fft.performFrequencyOnlyForwardTransform (data.data());
            const auto binOf = [&] (double f) { return (int) (f * N / rate); };
            float peakMax = 0;
            for (int k = binOf (35.0); k < binOf (400.0); ++k) peakMax = jmax (peakMax, data[(size_t) k]);
            for (int k = 1; k < N / 2; ++k)
            {
                const auto f = k * rate / N;
                if (f < 35.0 || f > 2000.0) continue;
                const auto pc = ((int) std::round (69.0 + 12.0 * std::log2 (f / 440.0)) % 12 + 12) % 12;
                const auto m = std::sqrt (data[(size_t) k]);
                chroma[(size_t) pc] += m; allEnergy += m;
                if (f < 160.0) lowEnergy += m;
            }
            // the lowest clear note of this frame (a local peak at least a quarter of the frame's strongest low one):
            // a bass names its chord by its lowest note, not by the fifths and octaves it plays more often
            if (peakMax > 1.0e-6f)
                for (int k = jmax (2, binOf (35.0)); k < binOf (400.0); ++k)
                {
                    const auto v = data[(size_t) k];
                    if (v >= 0.25f * peakMax && v >= data[(size_t) k - 1] && v > data[(size_t) k + 1])
                    {
                        // parabolic interpolation for the true frequency
                        const double l = data[(size_t) k - 1], c0 = v, r = data[(size_t) k + 1];
                        const double d = 0.5 * (l - r) / (l - 2 * c0 + r + 1.0e-12);
                        const double f = (k + jlimit (-0.5, 0.5, d)) * rate / N;
                        const auto note = jlimit (0, 127, (int) std::round (69.0 + 12.0 * std::log2 (f / 440.0)));
                        lowest[(size_t) note] += 1.0; lowestTotal += 1.0;
                        break;
                    }
                }
        }
        if (allEnergy <= 1.0e-9) return h;
        // the bass note: the lowest one heard in at least a fifth of the frames (root - fifth - octave patterns
        // play the fifth as often as the root; the root is the one underneath)
        int bassPc = -1;
        if (lowestTotal > 0 && lowEnergy > 0.15 * allEnergy)
            for (int n = 0; n < 128; ++n)
                if (lowest[(size_t) n] >= 0.2 * lowestTotal) { bassPc = n % 12; break; }
        const bool bass = bassPc >= 0;
        double best = -1, sum = 0;
        for (int r = 0; r < 12; ++r)
            for (int q = 0; q < 2; ++q)
            {
                // root (twice), third, fifth; with a bass register its lowest notes decide the root
                double v = 2.0 * chroma[(size_t) r] + chroma[(size_t) ((r + (q == 1 ? 3 : 4)) % 12)] + chroma[(size_t) ((r + 7) % 12)];
                if (bass) v = v / allEnergy + (r == bassPc ? 4.0 : 0.0);
                sum += v;
                if (v > best) { best = v; h.root = r; h.minor = q == 1; }
            }
        const double mean = sum / 24.0;
        h.conf = (float) jlimit (0.0, 1.0, (best - mean) / (best + 1.0e-12));
        return h;
    }

    // Cuts the clip at every chord change and transposes each part so what it plays sits on the chord the song
    // plays there: from the part's own harmony when it has a clear one (a loop with chord changes of its own),
    // else from the sample's key. Returns the number of parts.
    inline int followChords (te::WaveAudioClip& c, const Info& info)
    {
        auto& edit = c.edit;
        auto l = Chords::list (edit, false);
        auto* ct = dynamic_cast<te::ClipTrack*> (c.getTrack());
        if (ct == nullptr || info.root < 0 || ! l.isValid() || l.getNumChildren() == 0) return 0;
        auto& ts = edit.tempoSequence;
        if (c.getTimeStretchMode() == te::TimeStretcher::disabled)
            c.setTimeStretchMode (StretchModes::preferredFor (c));

        struct Ch { double start, end; int root; };
        std::vector<Ch> chords;
        for (auto ch : l)
        {
            auto notes = Chords::notesOf (ch[Chords::nameID].toString());
            if (notes.isEmpty()) continue;
            auto b = (double) ch[Chords::beatID];
            chords.push_back ({ ts.toTime (te::BeatPosition::fromBeats (b)).inSeconds(),
                                ts.toTime (te::BeatPosition::fromBeats (b + (double) ch[Chords::lenID])).inSeconds(), notes[0] % 12 });
        }
        auto s = c.getPosition().getStart().inSeconds(), e = c.getPosition().getEnd().inSeconds();
        std::vector<double> cuts;
        for (auto& ch : chords)
            if (ch.start > s + 0.02 && ch.start < e - 0.02) cuts.push_back (ch.start);
        std::sort (cuts.begin(), cuts.end());

        std::vector<te::Clip::Ptr> parts;
        te::Clip::Ptr current = &c;
        for (auto it = cuts.rbegin(); it != cuts.rend(); ++it)
            if (auto tail = ct->splitClip (*current, te::TimePosition::fromSeconds (*it)))
                parts.insert (parts.begin(), tail);
        parts.insert (parts.begin(), current);

        // what each part itself plays (in the source file: the part's place in the clip, in the source's own tempo
        // when the clip follows the project tempo, wrapped round the loop)
        std::vector<float> mono; double rate = 0;
        const bool haveAudio = readMono (edit.engine, c.getOriginalFile(), mono, rate);
        const double fileLen = haveAudio && rate > 0 ? (double) mono.size() / rate : 0.0;
        const double clipStartBeat = ts.toBeats (c.getPosition().getStart()).inBeats();
        const double rateOf = Tools::fileRate (c);
        auto sourceSeconds = [&] (double songSec)
        {
            double t;
            if (c.getAutoTempo() && info.bpm > 0)
                t = (ts.toBeats (te::TimePosition::fromSeconds (songSec)).inBeats() - clipStartBeat) * 4.0 / ts.getTimeSigAt (c.getPosition().getStart()).denominator.get() * 60.0 / info.bpm;
            else
                t = (songSec - s) * rateOf;
            t += c.getPosition().getOffset().inSeconds() * rateOf;
            return fileLen > 0 ? std::fmod (std::fmod (t, fileLen) + fileLen, fileLen) : t;
        };

        for (auto& p : parts)
            if (auto w = dynamic_cast<te::WaveAudioClip*> (p.get()))
            {
                auto mid = w->getPosition().getStart().inSeconds() + 0.01;
                int root = -1;
                for (auto& ch : chords) if (mid >= ch.start && mid < ch.end) root = ch.root;
                int from = info.root;
                if (haveAudio)
                {
                    const double a0 = sourceSeconds (w->getPosition().getStart().inSeconds());
                    const double a1 = a0 + (sourceSeconds (w->getPosition().getEnd().inSeconds() - 0.001) >= a0
                                                ? sourceSeconds (w->getPosition().getEnd().inSeconds() - 0.001) - a0 : fileLen - a0);
                    const auto hm = harmonyOf (mono, rate, a0, a1);
                    if (hm.root >= 0 && hm.conf > 0.25f) from = hm.root;
                    w->state.setProperty ("maxPartHarmony", hm.root >= 0 ? keyName (hm.root, hm.minor) + " " + String (hm.conf, 2) : String(), nullptr);
                }
                auto shift = root < 0 ? projectKeyShift (edit, info) : wrap6 (root - from);
                w->setAutoPitch (false);   // an explicit shift per part (auto pitch would follow the key instead)
                w->setPitchChange ((float) shift);
                w->state.setProperty ("maxSampleKey", keyName (info.root, info.minor), &w->edit.getUndoManager());
                w->state.setProperty ("maxFollowChords", true, &w->edit.getUndoManager());
                w->setFadeIn (te::TimeDuration::fromSeconds (0.004));
                w->setFadeOut (te::TimeDuration::fromSeconds (0.004));
            }
        return (int) parts.size();
    }

    //==============================================================================
    // Ableton-style "warp to grid": a warp marker on each transient, moved to the nearest
    // grid line by `strength`. The audio is stretched between markers; nothing is cut.
    inline int warpToGrid (te::WaveAudioClip& c, const maxdsp::QuantizeGrid& q, float sensitivity = 0.5f, Tools::QuantizeRange range = {});
    inline int warpToGrid (te::WaveAudioClip& c, double gridBeats, float strength)
    {
        // (2026-12-26, midi-7: the value is a note value, 4 = a bar)
        maxdsp::QuantizeGrid q; q.gridBeats = Tools::quantizeStep (c.edit.tempoSequence, c.getPosition().getStart(), gridBeats); q.strength = strength;
        return warpToGrid (c, q);
    }
    // (308) with the full grid settings and an optional time range (markers outside it are kept)
    inline int warpToGrid (te::WaveAudioClip& c, const maxdsp::QuantizeGrid& q, float sensitivity, Tools::QuantizeRange range)
    {
        auto part = Tools::partOf (c);
        part.warp.clear();                              // (2026-12-26, c3-1) the hits of the file as it is: the markers are made anew from them
        auto hits = Tools::clipTransients (part, sensitivity);
        if (hits.empty()) return 0;
        auto& ts = c.edit.tempoSequence;
        c.setWarpTime (true);
        if (c.getTimeStretchMode() == te::TimeStretcher::disabled)
            c.setTimeStretchMode (StretchModes::preferredFor (c));
        auto& wtm = c.getWarpTimeManager();
        auto start = c.getPosition().getStart().inSeconds();
        auto offset = c.getPosition().getOffset().inSeconds();
        const double rate = Tools::fileRate (c);       // (2026-12-24) markers are in the file's seconds, hits and lines in the song's
        // keep the two end markers (and, with a range, the markers outside it), rebuild the rest
        for (int i = wtm.getMarkers().size() - 2; i >= 1; --i)
            if (range.contains (start + wtm.getMarkers()[i]->warpTime.inSeconds() / rate - offset)) wtm.removeMarker (i);
        const double per = Tools::beatsPerQuarter (ts, c.getPosition().getStart());
        double prev = -1.0;
        int n = 0;
        for (auto h : hits)
        {
            if (h < 0.03) continue;
            auto t = start + h;
            if (! range.contains (t)) continue;
            auto b = ts.toBeats (te::TimePosition::fromSeconds (t)).inBeats();
            const auto qb = Tools::inBar (q, ts, b, per);      // (2026-12-26, c3-4: from its bar line)
            if (qb.leftAlone (b)) continue;
            auto target = ts.toTime (te::BeatPosition::fromBeats (qb.target (b))).inSeconds();
            if (target <= prev + 0.03) continue;
            auto src = te::TimePosition::fromSeconds ((h + offset) * rate);
            auto idx = wtm.insertMarker (te::WarpMarker (src, src));
            wtm.moveMarker (idx, te::TimePosition::fromSeconds ((target - start + offset) * rate));
            prev = target;
            ++n;
        }
        return n;
    }

    inline String describe (const Info& i)
    {
        String s;
        if (i.oneShot) s << "one-shot";
        else if (i.bpm > 0) s << String (i.bpm, i.bpm == std::round (i.bpm) ? 0 : 1) << " BPM" << (i.bpmFromName ? " (name)" : "");
        if (i.root >= 0) s << (s.isEmpty() ? "" : ", ") << keyName (i.root, i.minor);
        return s;
    }

    //==============================================================================
    // Called for every audio file that lands in the project (drag & drop, browser).
    // Loops and played samples follow the project tempo, key and chord track
    // (Options in Settings: followOnDrop / followChordsOnDrop). Long files are left alone.
    // is there anything for autoFollowOnInsert to find in this file? (over 45 s it changes nothing, but the whole file -
    // a full song - used to be read and analysed before its length was looked at)
    inline bool wouldAnalyseOnInsert (te::Engine& engine, const File& f)
    {
        if (! Settings::get().getBoolValue ("followOnDrop", true)) return false;
        const double len = te::AudioFile (engine, f).getLength();
        return len > 0.0 && len <= 45.0;
    }
    inline String autoFollowOnInsert (te::WaveAudioClip& c)
    {
        if (! wouldAnalyseOnInsert (c.edit.engine, c.getOriginalFile())) return {};
        if (! Settings::get().getBoolValue ("followOnDrop", true)) return {};
        auto info = analyse (c.edit.engine, c.getOriginalFile());
        if (info.length > 45.0 || info.length <= 0.0) return {};
        StringArray did;
        // the tempo is followed only when it is known (in the name / file) or the file is plainly a loop at it: a whole
        // 1, 2, 4, 8 or 16 bars long (a guessed tempo stretched ordinary recordings - a steady tone came out 10 % shorter)
        const double bars = info.bpm > 0 ? info.length * info.bpm / 240.0 : 0.0;
        const double whole = std::round (bars);
        const bool loopLike = whole >= 1 && (whole == 1 || whole == 2 || whole == 4 || whole == 8 || whole == 16) && std::abs (bars - whole) < 0.03 * whole;
        // (dsp-24) a voice is followed only when its name says "bpm": a take of about whole bars is no loop
        const bool voice = c.getTrack() != nullptr && StretchModes::isVoiceTrack (c.getTrack()), sung = voice || Tools::voiceName (c.getOriginalFile().getFileNameWithoutExtension());
        if (! info.oneShot && info.bpm > 0 && (info.saysBpm || (! sung && (info.bpmFromName || (info.length > 1.5 && loopLike)))))
            if (followTempo (c, info)) did.add ("tempo " + String (info.bpm, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."));
        // (2026-11-14, review Q6) key / chords only for loops and samples: a vocal take (or any recording) dropped in was
        // silently transposed or split before. Never on a voice track.
        const bool looksLikeLoop = info.oneShot || info.bpmFromName || loopLike;
        bool tonal = info.root >= 0 && info.keyConfidence > 0.6f && looksLikeLoop && ! voice;
        // (user 2026-12-14 05:52: a kick dropped in came back "+4 st" - a drum hit has one pitch, so the key profile "fits" it)
        // a one-shot follows the key only when its name says it is a pitched sound; drum names never
        if (tonal && info.oneShot)
        {
            const auto n = c.getOriginalFile().getFileNameWithoutExtension().toLowerCase();
            static const char* drums[] = { "kick", "bd", "snare", "sd", "snr", "hat", "hh", "clap", "perc", "crash", "ride", "tom", "rim", "drum", "cymbal", "shaker", "tamb", "cowbell", "conga", "bongo", "fill" };
            static const char* pitched[] = { "bass", "808", "key", "piano", "pad", "synth", "pluck", "lead", "chord", "stab", "vocal", "vox", "guitar", "string", "brass", "bell", "organ", "note", "tone" };
            bool drum = false, pitch = false;
            for (auto* w : drums) if (n.contains (w)) drum = true;
            for (auto* w : pitched) if (n.contains (w)) pitch = true;
            if (drum || ! pitch) tonal = false;
        }
        if (tonal)
        {
            auto hasChords = Chords::list (c.edit, false).getNumChildren() > 0;
            if (hasChords && Settings::get().getBoolValue ("followChordsOnDrop", true) && ! info.oneShot)
            {
                if (auto n = followChords (c, info); n > 0) did.add ("chords (" + String (n) + " parts)");
            }
            else if (followKey (c, info)) did.add ("key " + keyName (info.root, info.minor) + " -> " + c.edit.state.getProperty ("maxKey").toString());
        }
        if (did.isEmpty()) return {};
        return c.getName() + " follows " + did.joinIntoString (", ") + "  (" + describe (info) + ")";
    }
}

//==============================================================================
// A stretch marker placed at clip time `atSec` (seconds from the clip start, as it plays now): the audio
// there is pulled to `targetSec` (e.g. the nearest grid line), the parts around it stretch to fit.
// The target is kept between the neighbouring markers so they never cross. Returns the marker index.
namespace StretchMarkers
{
    // turns stretch markers on for a clip (a voice gets the Soloist algorithm: a polyphonic stretcher makes a voice phasy)
    inline void enable (te::WaveAudioClip& clip)
    {
        if (clip.getTimeStretchMode() == te::TimeStretcher::disabled
             || (clip.getTimeStretchMode() == te::TimeStretcher::defaultMode && StretchModes::isVoiceTrack (clip.getTrack())))
            clip.setTimeStretchMode (StretchModes::preferredFor (clip));
        if (! clip.getWarpTime()) clip.setWarpTime (true);
    }

    // a marker that changes nothing yet (source = where it plays now); returns its index
    inline int insertAt (te::WaveAudioClip& clip, double warpSec)
    {
        auto& wtm = clip.getWarpTimeManager();
        auto& ms = wtm.getMarkers();
        for (int i = 0; i < ms.size(); ++i)
            if (std::abs (ms[i]->warpTime.inSeconds() - warpSec) < 0.004) return i;      // already one there
        auto w = te::TimePosition::fromSeconds (warpSec);
        return wtm.insertMarker (te::WarpMarker (wtm.warpTimeToSourceTime (w), w));
    }

    // Word Stretch click at `click` (content time): a marker there plus anchors at the transients before and after
    // (only between the markers already there), so moving it stretches just that word. Returns its index.
    // minGap: the anchors hold the words at least this far away (one grid step), so a consonant or a breath right
    // after the click is not taken as "the next word" - the whole next word stays where it is
    inline int flexInsert (te::WaveAudioClip& w, double click, const std::vector<double>& hits, double minGap = 0.03)
    {
        minGap = jmax (0.03, minGap);
        enable (w);
        auto& wtm = w.getWarpTimeManager();
        double prevM = 0.0, nextM = 1.0e9;
        for (auto* m : wtm.getMarkers())
        {
            auto t = m->warpTime.inSeconds();
            if (t < click - 0.004) prevM = jmax (prevM, t);
            if (t > click + 0.004) nextM = jmin (nextM, t);
        }
        double prevHit = -1.0, nextHit = -1.0;
        for (auto h : hits)
        {
            if (h < click - minGap && h > prevM + 0.01) prevHit = h;
            if (h > click + minGap && h < nextM - 0.01 && nextHit < 0) nextHit = h;
        }
        // no word there: hold the audio one gap away instead
        if (prevHit < 0 && click - minGap > prevM + 0.01) prevHit = click - minGap;
        if (nextHit < 0 && click + minGap < nextM - 0.01) nextHit = click + minGap;
        // (anchor markers at the neighbouring words only when asked for: Settings > Editing > Flex anchors)
        if (Settings::get().getBoolValue ("flex.anchors", false))
        {
            if (prevHit >= 0) insertAt (w, prevHit);
            if (nextHit >= 0) insertAt (w, nextHit);
        }
        return insertAt (w, click);
    }

    // a marker that does not stretch anything (its place = its sound) and has no moved neighbour is not needed:
    // Word Stretch's helper anchors go away again unless they hold a moved word in place
    inline bool isMoved (const te::WarpMarker& m) { return std::abs (m.warpTime.inSeconds() - m.sourceTime.inSeconds()) > 0.001; }

    // (user 2026-11-13 02:14) markers the user put down on purpose (Shift + click in Word Stretch) stay even when they
    // stretch nothing yet: their places in the file (source seconds) are kept on the clip ("maxPinnedWarp")
    inline Array<double> pins (te::WaveAudioClip& w)
    {
        Array<double> v;
        for (auto& t : StringArray::fromTokens (w.state.getProperty ("maxPinnedWarp").toString(), ";", {})) if (t.isNotEmpty()) v.add (t.getDoubleValue());
        return v;
    }
    inline void setPins (te::WaveAudioClip& w, const Array<double>& v)
    {
        StringArray s; for (auto x : v) s.add (String (x, 6));
        if (s.isEmpty()) w.state.removeProperty ("maxPinnedWarp", &w.edit.getUndoManager());
        else w.state.setProperty ("maxPinnedWarp", s.joinIntoString (";"), &w.edit.getUndoManager());
    }
    inline bool isPinned (te::WaveAudioClip& w, double src) { for (auto x : pins (w)) if (std::abs (x - src) < 0.0005) return true; return false; }
    inline void pin (te::WaveAudioClip& w, double src) { auto v = pins (w); if (! isPinned (w, src)) { v.add (src); setPins (w, v); } }
    inline void unpin (te::WaveAudioClip& w, double src) { auto v = pins (w); for (int i = v.size(); --i >= 0;) if (std::abs (v[i] - src) < 0.0005) v.remove (i); setPins (w, v); }

    inline int removeUnneeded (te::WaveAudioClip& w)
    {
        auto& wtm = w.getWarpTimeManager();
        int removed = 0;
        const auto pinned = pins (w);
        auto pinnedAt = [&] (const te::WarpMarker& m) { for (auto x : pinned) if (std::abs (x - m.sourceTime.inSeconds()) < 0.0005) return true; return false; };
        for (int i = wtm.getMarkers().size() - 2; i >= 1; --i)
        {
            auto& ms = wtm.getMarkers();
            if (i >= ms.size() - 1) continue;
            if (pinnedAt (*ms[i])) continue;
            if (! isMoved (*ms[i]) && ! isMoved (*ms[i - 1]) && ! isMoved (*ms[i + 1])) { wtm.removeMarker (i); ++removed; }
        }
        return removed;
    }

    // (2026-12-26, ui-16) a marker taken away by hand, with its pin and its helper anchors (inside the caller's undo step)
    inline void remove (te::WaveAudioClip& w, int idx)
    {
        auto& wtm = w.getWarpTimeManager();
        if (! isPositiveAndBelow (idx, wtm.getMarkers().size())) return;
        unpin (w, wtm.getMarkers()[idx]->sourceTime.inSeconds());
        wtm.removeMarker (idx);
        removeUnneeded (w);
    }

    inline int placeAndPull (te::WaveAudioClip& clip, double atSec, double targetSec)
    {
        enable (clip);
        auto& wtm = clip.getWarpTimeManager();
        auto off = clip.getPosition().getOffset().inSeconds();
        const double rate = Tools::fileRate (clip);
        auto warpPos = te::TimePosition::fromSeconds ((atSec + off) * rate);
        auto src = wtm.warpTimeToSourceTime (warpPos);
        auto idx = wtm.insertMarker (te::WarpMarker (src, warpPos));
        auto& ms = wtm.getMarkers();
        if (! isPositiveAndBelow (idx, ms.size())) return idx;
        double lo = idx > 0 ? ms[idx - 1]->warpTime.inSeconds() + 0.01 : 0.0;
        double hi = idx + 1 < ms.size() ? ms[idx + 1]->warpTime.inSeconds() - 0.01 : 1.0e9;
        auto to = jlimit (lo, jmax (lo, hi), (targetSec + off) * rate);
        wtm.moveMarker (idx, te::TimePosition::fromSeconds (to));
        return idx;
    }
}

// (309) after StretchMarkers (it places the markers)
namespace Warp
{
    //==============================================================================
    // (309) a straight 4/4 part into 6/8 (12/8) feel, by the beat: in every beat the second eighth moves to two
    // thirds of the beat (long-short) and everything between follows (a 16th at .25 -> .33, .75 -> .83). The markers
    // sit on the grid, not on the hits, so it works on any material - a dense fill or a sung line. Measured
    // (maxdsp/tools/sixeight.py, a 2-bar drum groove + 16th fill): hits within 10-12 ms (median) of where they were
    // meant to go, the 8ths at 0 / 0.67 of the beat; pulling each hit onto 1/8 triplets instead put them 30-48 ms
    // off and broke the groove (too many short pieces between markers). strength 0..1 (1 = full 6/8).
    inline int toSixEightFeel (te::WaveAudioClip& c, double strength = 1.0, Tools::QuantizeRange range = {})
    {
        // (user 2026-11-12 21:13 "not like the variant you sent") the beat here is the loop's own QUARTER note, worked
        // out in the warp markers' own time (the source file's seconds - the warp reader sits on the file, under the
        // tempo sync). Before: the project's beats were used - in a 6/8 project a beat is an EIGHTH (the engine's beat
        // follows the time signature), so the long-short went inside every eighth; and with Follow tempo on, markers
        // set in song seconds drifted off the hits whenever the loop's tempo is not the project's.
        auto& ts = c.edit.tempoSequence;
        StretchMarkers::enable (c);
        auto& wtm = c.getWarpTimeManager();
        const double cs = c.getPosition().getStart().inSeconds(), ce = c.getPosition().getEnd().inSeconds();
        const double off = c.getPosition().getOffset().inSeconds();
        const double songQuarter = 60.0 / jmax (1.0, ts.getTempoAt (c.getPosition().getStart()).getBpm());   // bpm counts quarters
        const double fileBpm = c.getLoopInfo().getBpm (c.getWaveInfo());
        const bool follows = c.getAutoTempo() && fileBpm > 0;
        double q, fileAtStart;                                   // a quarter in file seconds; the file time at the clip's start
        std::function<double (double)> songOf;                   // file seconds -> song seconds
        if (follows)
        {
            q = 60.0 / fileBpm;
            auto& sig = ts.getTimeSigAt (c.getPosition().getStart());
            fileAtStart = c.getOffsetInBeats().inBeats() * 4.0 / jmax (1, (int) sig.denominator.get()) * q;
            songOf = [=] (double f) { return cs + (f - fileAtStart) / q * songQuarter; };
        }
        else
        {
            const double sp = jmax (1.0e-6, c.getSpeedRatio());
            q = songQuarter * sp; fileAtStart = off * sp;
            songOf = [=] (double f) { return cs + (f - fileAtStart) / sp; };
        }
        auto& ms = wtm.getMarkers();
        if (ms.size() < 2) return 0;
        const double lo = jmax (ms.getFirst()->warpTime.inSeconds(), fileAtStart - 1.0e-6);
        const double hi = jmin (ms.getLast()->warpTime.inSeconds(), fileAtStart + (ce - cs) / songQuarter * q);
        // the markers inside the range go (the two ends stay)
        for (int i = ms.size() - 2; i >= 1; --i)
            if (range.contains (songOf (ms[i]->warpTime.inSeconds()))) wtm.removeMarker (i);
        // the quarters: on the loop's own grid (a loop starts on a beat) or, not following, on the song's quarters
        double first;
        if (follows) first = std::ceil (lo / q - 1.0e-6) * q;
        else
        {
            auto& sig = ts.getTimeSigAt (c.getPosition().getStart());
            const double quarterAtStart = ts.toBeats (c.getPosition().getStart()).inBeats() * 4.0 / jmax (1, (int) sig.denominator.get());
            first = fileAtStart + (std::ceil (quarterAtStart - 1.0e-6) - quarterAtStart) * q;
        }
        std::vector<std::pair<double, double>> moves;       // (warp time now, warp time wanted)
        for (double f = first; f < hi - 0.01; f += q)
        {
            const double fh = f + q * 0.5, ft = f + q * (0.5 + (2.0 / 3.0 - 0.5) * jlimit (0.0, 1.0, strength));
            if (fh >= hi - 0.005 || fh <= lo || ! range.contains (songOf (fh))) continue;
            if (f > lo + 0.005) StretchMarkers::insertAt (c, f);              // the beat stays
            moves.push_back ({ fh, ft });
        }
        int n = 0;
        for (auto& [now, want] : moves)
        {
            const int idx = StretchMarkers::insertAt (c, now);
            if (! isPositiveAndBelow (idx, wtm.getMarkers().size())) continue;
            wtm.moveMarker (idx, te::TimePosition::fromSeconds (want));
            ++n;
        }
        return n;
    }

}
