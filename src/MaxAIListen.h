#pragma once
// Max AI "listen" (user 2026-11-18 19:35, the next stage): a part of the song is rendered offline (the whole mix, or
// some tracks with their folders) and measured, and the numbers go back to the brain like an inspect:
//   loudness ITU-R BS.1770 (K-weighting, 400 ms blocks with 75 % overlap, -70 LUFS absolute and -10 LU relative
//   gates), the loudest 3 s (short-term max), sample peak, crest (peak - RMS), the spectrum in 7 bands (dB re the
//   whole, from 2nd-order band-passes on the mono sum), and the stereo picture (correlation, side re mid).
// Ours (standard formulas, no third-party code).
namespace MaxAI::Listen
{
    struct Bq
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    };

    // the BS.1770 K-weighting at any rate (the two stages' analogue prototypes, bilinear)
    inline void kWeight (double fs, Bq& shelf, Bq& hp)
    {
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan (MathConstants<double>::pi * f0 / fs), Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            shelf.b0 = (Vh + Vb * K / Q + K * K) / a0; shelf.b1 = 2.0 * (K * K - Vh) / a0; shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
            shelf.a1 = 2.0 * (K * K - 1.0) / a0; shelf.a2 = (1.0 - K / Q + K * K) / a0;
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan (MathConstants<double>::pi * f0 / fs), a0 = 1.0 + K / Q + K * K;
            hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0; hp.a1 = 2.0 * (K * K - 1.0) / a0; hp.a2 = (1.0 - K / Q + K * K) / a0;
        }
    }

    inline Bq bandPass (double fs, double lo, double hi)
    {
        const double f0 = std::sqrt (lo * hi), bw = hi / lo, Q = std::sqrt (bw) / (bw - 1.0);
        const double w = 2.0 * MathConstants<double>::pi * jmin (f0, 0.45 * fs) / fs, al = std::sin (w) / (2.0 * Q), a0 = 1.0 + al;
        Bq b; b.b0 = al / a0; b.b1 = 0; b.b2 = -al / a0; b.a1 = -2.0 * std::cos (w) / a0; b.a2 = (1.0 - al) / a0; return b;
    }

    // the numbers of one stereo (or mono) buffer
    // the numbers themselves (compare in Max AI / Rebuild uses them without the text)
    struct Numbers { bool ok = false; double integrated = -100, stMax = -100, peakDb = -100, rmsDb = -100, corr = 1, side = -100; double band[7] {}; int nc = 0; };
    inline Numbers numbers (const AudioBuffer<float>& a, double fs)
    {
        Numbers out;
        const int n = a.getNumSamples(), nc = jmin (2, a.getNumChannels());
        if (n < (int) (fs * 0.5) || nc == 0) return out;
        // loudness
        std::vector<double> k2 ((size_t) n, 0.0);
        for (int c = 0; c < nc; ++c)
        {
            Bq s, h; kWeight (fs, s, h);
            const float* x = a.getReadPointer (c);
            for (int i = 0; i < n; ++i) { const double y = h.run (s.run (x[i])); k2[(size_t) i] += y * y; }
        }
        const int blk = (int) (0.4 * fs), hopN = (int) (0.1 * fs);
        std::vector<double> z;
        double run = 0; for (int i = 0; i < jmin (blk, n); ++i) run += k2[(size_t) i];
        for (int s = 0; s + blk <= n; s += hopN)
        {
            if (s > 0) { for (int i = s - hopN; i < s; ++i) run -= k2[(size_t) i]; for (int i = s + blk - hopN; i < s + blk; ++i) run += k2[(size_t) i]; }
            z.push_back (run / blk);
        }
        auto lufsOf = [] (double ms) { return -0.691 + 10.0 * std::log10 (ms + 1e-20); };
        double sumA = 0; int nA = 0;
        for (auto v : z) if (lufsOf (v) > -70.0) { sumA += v; ++nA; }
        double integrated = -100;
        if (nA > 0)
        {
            const double gate = lufsOf (sumA / nA) - 10.0;
            double sumR = 0; int nR = 0;
            for (auto v : z) if (lufsOf (v) > -70.0 && lufsOf (v) > gate) { sumR += v; ++nR; }
            if (nR > 0) integrated = lufsOf (sumR / nR);
        }
        double stMax = -100;   // 3 s windows (30 blocks of 100 ms)
        {
            const int w3 = (int) (3.0 * fs);
            if (n >= w3)
            {
                double r3 = 0; for (int i = 0; i < w3; ++i) r3 += k2[(size_t) i];
                for (int s = 0; s + w3 <= n; s += hopN)
                {
                    if (s > 0) { for (int i = s - hopN; i < s; ++i) r3 -= k2[(size_t) i]; for (int i = s + w3 - hopN; i < s + w3; ++i) r3 += k2[(size_t) i]; }
                    stMax = jmax (stMax, lufsOf (r3 / w3));
                }
            }
        }
        // peak, RMS, stereo
        double peak = 0, sq = 0, mm = 0, ss = 0, lr = 0, ll = 0, rr = 0;
        for (int i = 0; i < n; ++i)
        {
            const double l = a.getSample (0, i), r = nc > 1 ? a.getSample (1, i) : l;
            peak = jmax (peak, std::abs (l), std::abs (r)); sq += 0.5 * (l * l + r * r);
            const double m = 0.5 * (l + r), d = 0.5 * (l - r); mm += m * m; ss += d * d; lr += l * r; ll += l * l; rr += r * r;
        }
        const double rmsDb = 10.0 * std::log10 (sq / n + 1e-20), peakDb = 20.0 * std::log10 (peak + 1e-12);
        // spectrum: 7 bands on the mono sum
        static const double edges[8] = { 20, 60, 250, 800, 2500, 6000, 12000, 20000 };
        static const char* names[7] = { "sub 20-60", "bass 60-250", "low-mid 250-800", "mid 0.8-2.5k", "presence 2.5-6k", "brilliance 6-12k", "air 12-20k" };
        double be[7] {}, tot = 0;
        for (int b = 0; b < 7; ++b)
        {
            if (edges[b] >= 0.45 * fs) continue;
            auto f1 = bandPass (fs, edges[b], jmin (edges[b + 1], 0.45 * fs)), f2 = f1;
            for (int i = 0; i < n; ++i)
            {
                const double m = nc > 1 ? 0.5 * (a.getSample (0, i) + a.getSample (1, i)) : a.getSample (0, i);
                const double y = f2.run (f1.run (m)); be[b] += y * y;
            }
            tot += be[b];
        }
        out.ok = true; out.nc = nc; out.integrated = integrated; out.stMax = stMax; out.peakDb = peakDb; out.rmsDb = rmsDb;
        for (int b = 0; b < 7; ++b) out.band[b] = be[b] > 0 ? 10.0 * std::log10 (be[b] / (tot + 1e-30)) : -100.0;
        if (nc > 1) { out.corr = lr / std::sqrt (ll * rr + 1e-30); out.side = 10.0 * std::log10 ((ss + 1e-20) / (mm + 1e-20)); }
        return out;
    }
    inline const char* bandName (int b) { static const char* names[7] = { "sub 20-60", "bass 60-250", "low-mid 250-800", "mid 0.8-2.5k", "presence 2.5-6k", "brilliance 6-12k", "air 12-20k" }; return names[b]; }

    inline String measure (const AudioBuffer<float>& a, double fs)
    {
        const auto m = numbers (a, fs);
        if (! m.ok) return "too short to measure (under 0.5 s)\n";
        String o;
        o << "loudness " << (m.integrated > -99 ? String (m.integrated, 1) + " LUFS integrated" : String ("silent"))
          << (m.stMax > -99 ? ", loudest 3 s " + String (m.stMax, 1) + " LUFS" : String())
          << ", sample peak " << String (m.peakDb, 1) << " dBFS, crest " << String (m.peakDb - m.rmsDb, 1) << " dB\n";
        o << "spectrum (dB re the whole):";
        for (int b = 0; b < 7; ++b) if (m.band[b] > -99) o << " " << bandName (b) << " " << String (m.band[b], 1) << ";";
        o << "\n";
        if (m.nc > 1)
            o << "stereo: correlation " << String (m.corr, 2) << ", side " << String (m.side, 1) << " dB re mid\n";
        return o;
    }

    // two renders side by side (the live track vs its stem): per band, loudness, crest - and one likeness number
    inline String compare (const Numbers& a, const Numbers& b, const String& nameA, const String& nameB)
    {
        if (! a.ok || ! b.ok) return "one of the two is too short to measure\n";
        String o; double bandErr = 0, nb = 0;
        o << "COMPARED " << nameA << " with " << nameB << ":\n";
        o << "loudness " << String (a.integrated, 1) << " vs " << String (b.integrated, 1) << " LUFS (" << String (a.integrated - b.integrated, 1) << " dB)"
          << ", crest " << String (a.peakDb - a.rmsDb, 1) << " vs " << String (b.peakDb - b.rmsDb, 1) << " dB\n";
        o << "spectrum, " << nameA << " minus " << nameB << " (dB):";
        for (int i = 0; i < 7; ++i)
            if (a.band[i] > -99 && b.band[i] > -99)
            {
                const double d = a.band[i] - b.band[i];
                o << " " << bandName (i) << " " << (d >= 0 ? "+" : "") << String (d, 1) << ";";
                // (2026-12-25) a band the stem hardly has does not make it another sound
                const double w = jlimit (0.0, 1.0, (jmax (a.band[i], b.band[i]) + 40.0) / 25.0);
                bandErr += w * d * d; nb += w;
            }
        o << "\n";
        const double rms = nb > 0 ? std::sqrt (bandErr / nb) : 20.0;
        const double like = jlimit (0.0, 100.0, 100.0 - 8.0 * rms - 2.0 * std::abs (a.integrated - b.integrated) - 1.5 * std::abs ((a.peakDb - a.rmsDb) - (b.peakDb - b.rmsDb)));
        o << "likeness " << roundToInt (like) << " % (100 = the same bands, loudness and crest; under 70 = clearly another sound)\n";
        return o;
    }

    // what to render: [from, to) of the given tracks with their folders (none = the whole mix with the master)
    inline te::Renderer::Parameters params (te::Edit& e, Array<te::Track*> tracks, double fromSec, double toSec, const File& f)
    {
        toSec = jmax (fromSec + 1.0, toSec);
        te::Renderer::Parameters p (e);
        p.destFile = f; p.audioFormat = e.engine.getAudioFileFormatManager().getWavFormat();
        p.bitDepth = 32; p.sampleRateForAudio = 44100; p.blockSizeForAudio = 512;
        p.time = { te::TimePosition::fromSeconds (fromSec), te::TimePosition::fromSeconds (toSec) };
        auto all = te::getAllTracks (e);
        BigInteger bits;
        auto add = [&] (te::Track* t) { const int i = all.indexOf (t); if (i >= 0) bits.setBit (i); };
        const bool mix = tracks.isEmpty();
        if (mix) { for (int i = 0; i < all.size(); ++i) bits.setBit (i); }
        else
            for (auto* t : tracks)
            {
                add (t);
                for (auto* pf = t->getParentFolderTrack(); pf != nullptr; pf = pf->getParentFolderTrack()) add (pf);
                if (auto ft = dynamic_cast<te::FolderTrack*> (t)) for (auto sub : ft->getAllSubTracks (true)) add (sub);
            }
        p.tracksToDo = bits; p.usePlugins = true; p.useMasterPlugins = mix;
        return p;
    }

    // (2026-12-26) starts the render of `params`. Chosen tracks sound as in a stem of the Render window: a side-chained effect gets its
    // key, a bus what is sent to it, and a track that plays into another track is written too. All of that only shapes the render's
    // graph, which is built before this returns: the project is as it was right after
    inline std::shared_ptr<te::EditRenderer::Handle> render (te::Edit& e, const Array<te::Track*>& tracks, double fromSec, double toSec, const File& f,
                                                             std::function<void (tl::expected<File, std::string>)> done)
    {
        auto p = params (e, tracks, fromSec, toSec, f);
        const auto chosen = tracks.isEmpty() ? BigInteger() : p.tracksToDo;
        const TrackHelpers::DirectOut direct (e, chosen);
        const RenderDialog::BusFeed feed (e, chosen);
        p.tracksToDo |= feed.extra;
        return te::EditRenderer::render (p, std::move (done));
    }

    // the rendered file's numbers (any thread); the file is removed
    inline Numbers numbersOfFile (const File& f)
    {
        AudioBuffer<float> buf;
        AudioFormatManager afm; afm.registerBasicFormats();
        if (auto r = std::unique_ptr<AudioFormatReader> (afm.createReaderFor (f)))
        { buf.setSize ((int) r->numChannels, (int) r->lengthInSamples); r->read (&buf, 0, buf.getNumSamples(), 0, true, true); }
        f.deleteFile();
        return numbers (buf, 44100.0);
    }

    inline String measureFile (const File& f, const String& what, double renderSec)
    {
        AudioBuffer<float> buf;
        {
            AudioFormatManager afm; afm.registerBasicFormats();
            if (auto r = std::unique_ptr<AudioFormatReader> (afm.createReaderFor (f)))
            { buf.setSize ((int) r->numChannels, (int) r->lengthInSamples); r->read (&buf, 0, buf.getNumSamples(), 0, true, true); }
        }
        f.deleteFile();
        if (buf.getNumSamples() == 0) return "LISTENED TO " + what + ": nothing came out (render failed)\n";
        return "LISTENED TO " + what + " (rendered in " + String (renderSec, 1) + " s):\n" + measure (buf, 44100.0);
    }
}
